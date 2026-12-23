#include <string.h>

#include "app/state.h"
#include "app/view-options.h"
#include "common/app/log.h"
#include "common/app/startup.h"
#include "common/text/numbers.h"
#include "common/text/paths.h"
#include "common/widgets/loading.h"
#include "common/window/file-drop.h"
#include "lang/en.h"
#include "model/model.h"
#include "render/viewer.h"
#include "window/animation-bar.h"
#include "window/header.h"
#include "window/info-panel.h"
#include "window/window.h"

/* A narrow window folds the view switches into one menu and lays the info panel over the view, and a small one leaves
 * the camera and the looks to the main menu too */
#define NARROW_WINDOW "max-width: 860sp"
#define SMALL_WINDOW "max-width: 640sp"
/* A narrow view, also one beside the info panel, shortens the animation's name */
#define NARROW_VIEW "max-width: 720sp"
#define MINIMUM_WIDTH 480
#define MINIMUM_HEIGHT 360
#define MINIMUM_VIEW_HEIGHT 300
#define INFO_LEAST_WIDTH 280
#define INFO_MOST_WIDTH 340
#define SUFFIX_PATTERN_START "*."
/* A deep folder shows the folder's start and last few folders, with the ones between left out */
#define SHOWN_LAST_FOLDERS 2
#define LEFT_OUT_FOLDERS_MARK "..."
#define VIEW_PAGE "view"

struct Window {
	GtkWidget *window, *stack, *spinner, *error_page;
	/* The view beside the info panel, and the panel */
	GtkWidget *split;
	InfoPanel *info_panel;
	Header header;
	AnimationBar *animation_bar;
	Viewer *viewer;
	GFile *file;
	GCancellable *loading;
	gboolean is_started;
};

/* A model on its way, which the window only takes while it still wants it, so a closed window cancels it */
typedef struct {
	Window *window;
	GFile *file;
	GCancellable *cancellable;
	/* Handed to the worker, which frees it once it is done */
	gboolean is_started;
} LoadRequest;

static gboolean has_noted_model;

/* Such as ~/.../tmp/models, which keeps the subtitle short enough to sit centred under the title */
static char *shorten_folder(const char *folder) {
	g_auto(GStrv) parts = g_strsplit(folder, G_DIR_SEPARATOR_S, -1);
	guint count = g_strv_length(parts);
	/* The start, the mark and the last folders only save room when they replace two folders or more */
	const guint least_left_out = 2;
	if (count < 1 + SHOWN_LAST_FOLDERS + least_left_out)
		return g_strdup(folder);
	g_autofree char *last = g_strjoinv(G_DIR_SEPARATOR_S, parts + count - SHOWN_LAST_FOLDERS);
	return g_strjoin(G_DIR_SEPARATOR_S, parts[0], LEFT_OUT_FOLDERS_MARK, last, NULL);
}


/* The subtitle always names the model's folder, first so a narrow window does not cut it off, and the title's tooltip
 * names the whole folder */
static void show_model_place(Window *window, const Model *model) {
	g_autoptr(GFile) parent = g_file_get_parent(window->file);
	g_autofree char *path = parent ? g_file_get_parse_name(parent) : g_strdup("");
	g_autofree char *whole_folder = shorten_home_path(path);
	gtk_widget_set_tooltip_text(window->header.title, whole_folder);
	g_autofree char *folder = shorten_folder(whole_folder);
	g_autofree char *triangles = model ? format_count(model->triangle_count) : NULL;
	g_autofree char *place = model ? g_strdup_printf(TEXT_MODEL_SUMMARY, folder, triangles)
		: window->loading ? g_strdup_printf(TEXT_LOADING, folder) : g_strdup(folder);
	adw_window_title_set_subtitle(ADW_WINDOW_TITLE(window->header.title), place);
}


/* The view controls only show with the view, and fade with the page unless the page switches at once */
static void show_page(Window *window, const char *name, GtkStackTransitionType transition) {
	show_view_controls(&window->header, g_strcmp0(name, VIEW_PAGE) == 0,
		transition != GTK_STACK_TRANSITION_TYPE_NONE);
	gtk_stack_set_visible_child_full(GTK_STACK(window->stack), name, transition);
}


static void free_load_request(gpointer data) {
	LoadRequest *request = data;
	g_object_unref(request->cancellable);
	g_object_unref(request->file);
	g_free(request);
}


static void finish_loading(GObject *source, GAsyncResult *result, gpointer data) {
	LoadRequest *request = data;
	g_autoptr(GError) error = NULL;
	Model *model = finish_loading_model(result, &error);
	gboolean is_wanted = !g_cancellable_is_cancelled(request->cancellable);
	Window *window = request->window;
	free_load_request(request);
	if (!is_wanted) {
		g_clear_pointer(&model, free_model);
		return;
	}
	g_clear_object(&window->loading);
	gtk_widget_set_visible(window->spinner, FALSE);
	if (!model) {
		/* The reader's own words name the path and its internals, which belong in the log */
		g_message("Model could not be opened: %s", error->message);
		adw_status_page_set_description(ADW_STATUS_PAGE(window->error_page), TEXT_ERROR_DESCRIPTION);
		show_model_place(window, NULL);
		/* The load's result is a change of data, which switches without a fade */
		show_page(window, "error", GTK_STACK_TRANSITION_TYPE_NONE);
		return;
	}
	if (!has_noted_model)
		note_startup_moment("Model read");
	has_noted_model = TRUE;
	gtk_widget_set_sensitive(window->header.skeleton_button, model->has_skeleton);
	show_model_place(window, model);
	show_viewer_model(window->viewer, model);
	show_animations(window->animation_bar, model);
	show_model_info(window->info_panel, model);
	gtk_widget_grab_focus(get_viewer_widget(window->viewer));
}


gboolean has_window_file(Window *window) {
	return window->file != NULL;
}


/* The worker starts after the window's next frame, so the window and its spinner are on screen first, and a load
 * replaced meanwhile never starts */
static gboolean start_loading(gpointer data) {
	LoadRequest *request = data;
	if (g_cancellable_is_cancelled(request->cancellable))
		return G_SOURCE_REMOVE;
	request->is_started = TRUE;
	load_model(request->file, request->cancellable, finish_loading, request);
	return G_SOURCE_REMOVE;
}


/* Runs after the frame, or when the window closed first, and frees a request the worker never took */
static void forget_load_request(gpointer data) {
	LoadRequest *request = data;
	if (!request->is_started)
		free_load_request(request);
}


/* The view shows at once with a spinner, and the model joins it once the worker has read it */
void open_window_file(Window *window, GFile *file) {
	if (window->loading)
		g_cancellable_cancel(window->loading);
	g_clear_object(&window->loading);
	g_set_object(&window->file, file);
	window->is_started = TRUE;
	g_autofree char *name = g_file_get_basename(file);
	adw_window_title_set_title(ADW_WINDOW_TITLE(window->header.title), name);
	gtk_window_set_title(GTK_WINDOW(window->window), name);
	show_viewer_model(window->viewer, NULL);
	show_animations(window->animation_bar, NULL);
	show_model_info(window->info_panel, NULL);
	gtk_widget_set_visible(window->spinner, TRUE);
	show_page(window, VIEW_PAGE, gtk_stack_get_transition_type(GTK_STACK(window->stack)));
	window->loading = g_cancellable_new();
	show_model_place(window, NULL);
	LoadRequest *request = g_new0(LoadRequest, 1);
	request->window = window;
	request->cancellable = g_object_ref(window->loading);
	request->file = g_object_ref(file);
	run_after_frame(window->window, start_loading, request, forget_load_request);
}


/* Files chosen or dropped in a window show there, the first in that window and each further one in a new window */
static void open_files_here(Window *window, GFile **files, guint count) {
	for (guint index = 0; index < count; index++) {
		if (index == 0 && window)
			open_window_file(window, files[index]);
		else
			g_application_open(g_application_get_default(), &files[index], 1, "");
	}
}


/* The dialog holds its window, which may have closed while the dialog was open */
static void open_chosen_files(GObject *dialog, GAsyncResult *result, gpointer data) {
	g_autoptr(GtkWidget) widget = data;
	g_autoptr(GListModel) files = gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(dialog), result, NULL);
	g_autoptr(GPtrArray) chosen = g_ptr_array_new_with_free_func(g_object_unref);
	for (guint index = 0; files && index < g_list_model_get_n_items(files); index++)
		g_ptr_array_add(chosen, g_list_model_get_item(files, index));
	Window *window = gtk_window_get_application(GTK_WINDOW(widget)) ? g_object_get_data(G_OBJECT(widget), "window")
		: NULL;
	open_files_here(window, (GFile **)chosen->pdata, chosen->len);
}


static void choose_files(GSimpleAction *action, GVariant *parameter, gpointer data) {
	Window *window = data;
	g_autoptr(GtkFileDialog) dialog = gtk_file_dialog_new();
	gtk_file_dialog_set_title(dialog, TEXT_OPEN_TITLE);
	g_autoptr(GListStore) filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
	g_autoptr(GtkFileFilter) models = gtk_file_filter_new();
	gtk_file_filter_set_name(models, TEXT_MODELS_FILTER);
	g_auto(GStrv) patterns = get_model_patterns();
	for (char **pattern = patterns; *pattern; pattern++)
		if (g_str_has_prefix(*pattern, SUFFIX_PATTERN_START))
			gtk_file_filter_add_suffix(models, *pattern + strlen(SUFFIX_PATTERN_START));
	g_autoptr(GtkFileFilter) everything = gtk_file_filter_new();
	gtk_file_filter_set_name(everything, TEXT_ALL_FILTER);
	gtk_file_filter_add_pattern(everything, "*");
	g_list_store_append(filters, models);
	g_list_store_append(filters, everything);
	gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
	g_autoptr(GFile) folder = window->file ? g_file_get_parent(window->file) : NULL;
	gtk_file_dialog_set_initial_folder(dialog, folder);
	gtk_file_dialog_open_multiple(dialog, GTK_WINDOW(window->window), NULL, open_chosen_files,
		g_object_ref(window->window));
}


static void frame_model(GSimpleAction *action, GVariant *parameter, gpointer data) {
	Window *window = data;
	frame_viewer(window->viewer);
}


static void add_actions(Window *window) {
	static const GActionEntry ENTRIES[] = {
		{"open", choose_files, NULL, NULL, NULL, {0}},
		{"frame", frame_model, NULL, NULL, NULL, {0}},
	};
	g_action_map_add_action_entries(G_ACTION_MAP(window->window), ENTRIES, G_N_ELEMENTS(ENTRIES), window);
}


static void follow_time(float time, gpointer data) {
	Window *window = data;
	follow_animation_time(window->animation_bar, time);
}


/* A click beside a panel that lies over the view closes the panel, which turns its switch off too */
static void notice_panel(AdwOverlaySplitView *split, GParamSpec *spec, gpointer data) {
	set_view_switch(&get_view_options()->shows_info, adw_overlay_split_view_get_show_sidebar(split));
}


static void show_panel_state(Window *window) {
	adw_overlay_split_view_set_show_sidebar(ADW_OVERLAY_SPLIT_VIEW(window->split), get_view_options()->shows_info);
	show_open_sections(window->info_panel);
}


static GtkWidget *create_view(Window *window) {
	window->viewer = create_viewer(follow_time, window);
	GtkWidget *overlay = gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(overlay), get_viewer_widget(window->viewer));
	window->spinner = create_loading_spinner();
	gtk_widget_set_visible(window->spinner, FALSE);
	gtk_widget_set_halign(window->spinner, GTK_ALIGN_CENTER);
	gtk_widget_set_valign(window->spinner, GTK_ALIGN_CENTER);
	gtk_overlay_add_overlay(GTK_OVERLAY(overlay), window->spinner);
	window->animation_bar = create_animation_bar(window->viewer, G_ACTION_MAP(window->window));
	place_animation_bar(window->animation_bar, GTK_OVERLAY(overlay));
	GtkWidget *view = adw_breakpoint_bin_new();
	gtk_widget_set_size_request(view, MINIMUM_WIDTH, MINIMUM_VIEW_HEIGHT);
	adw_breakpoint_bin_set_child(ADW_BREAKPOINT_BIN(view), overlay);
	AdwBreakpoint *narrow = adw_breakpoint_new(adw_breakpoint_condition_parse(NARROW_VIEW));
	add_narrow_bar_layout(window->animation_bar, narrow);
	adw_breakpoint_bin_add_breakpoint(ADW_BREAKPOINT_BIN(view), narrow);
	return view;
}


static void play_clicked_animation(guint index, gpointer data) {
	Window *window = data;
	play_animation(window->animation_bar, index);
	gtk_widget_grab_focus(get_viewer_widget(window->viewer));
}


static GtkWidget *create_split(Window *window) {
	window->split = adw_overlay_split_view_new();
	AdwOverlaySplitView *split = ADW_OVERLAY_SPLIT_VIEW(window->split);
	adw_overlay_split_view_set_content(split, create_view(window));
	window->info_panel = create_info_panel(get_current_animation(window->animation_bar), play_clicked_animation,
		window);
	adw_overlay_split_view_set_sidebar(split, get_info_panel_widget(window->info_panel));
	adw_overlay_split_view_set_sidebar_position(split, GTK_PACK_END);
	adw_overlay_split_view_set_min_sidebar_width(split, INFO_LEAST_WIDTH);
	adw_overlay_split_view_set_max_sidebar_width(split, INFO_MOST_WIDTH);
	/* The panel's own switch opens and closes it, and folding the window does not */
	adw_overlay_split_view_set_pin_sidebar(split, TRUE);
	show_panel_state(window);
	add_view_keys(window->split);
	g_signal_connect(split, "notify::show-sidebar", G_CALLBACK(notice_panel), NULL);
	return window->split;
}


/* The empty and error pages both lead on with Open */
static GtkWidget *create_status_page(const char *icon, const char *title) {
	GtkWidget *button = gtk_button_new_with_label(TEXT_OPEN);
	gtk_actionable_set_action_name(GTK_ACTIONABLE(button), "win.open");
	gtk_widget_set_halign(button, GTK_ALIGN_CENTER);
	gtk_widget_add_css_class(button, "pill");
	gtk_widget_add_css_class(button, "suggested-action");
	GtkWidget *page = adw_status_page_new();
	adw_status_page_set_icon_name(ADW_STATUS_PAGE(page), icon);
	adw_status_page_set_title(ADW_STATUS_PAGE(page), title);
	adw_status_page_set_child(ADW_STATUS_PAGE(page), button);
	return page;
}


static GtkWidget *create_empty_page(void) {
	GtkWidget *page = create_status_page(get_application_identity()->id, TEXT_EMPTY_TITLE);
	adw_status_page_set_description(ADW_STATUS_PAGE(page), TEXT_EMPTY_DESCRIPTION);
	return page;
}


static GtkWidget *create_content(Window *window) {
	window->error_page = create_status_page("crimson-model-broken-symbolic", TEXT_ERROR_TITLE);
	window->stack = gtk_stack_new();
	gtk_stack_set_transition_type(GTK_STACK(window->stack), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
	/* The window opens blank, so a model opened with it skips the empty page */
	gtk_stack_add_named(GTK_STACK(window->stack), gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), "blank");
	gtk_stack_add_named(GTK_STACK(window->stack), create_empty_page(), "empty");
	gtk_stack_add_named(GTK_STACK(window->stack), window->error_page, "error");
	gtk_stack_add_named(GTK_STACK(window->stack), create_split(window), VIEW_PAGE);
	gtk_stack_set_visible_child_name(GTK_STACK(window->stack), "blank");
	create_header(&window->header, get_viewer_widget(window->viewer),
		gtk_stack_get_transition_duration(GTK_STACK(window->stack)));
	GtkWidget *toolbar = adw_toolbar_view_new();
	adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar), window->header.bar);
	adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar), window->stack);
	return toolbar;
}


static void open_dropped_files(GFile **files, guint count, gpointer window) {
	open_files_here(window, files, count);
}


static gboolean close_window(GtkWindow *gtk_window, Window *window) {
	WindowGeometry geometry;
	read_window_geometry(gtk_window, &geometry);
	save_window_state(&geometry);
	hide_closing_window(gtk_window);
	return GDK_EVENT_PROPAGATE;
}


/* A file dialog can keep a closed window's data for a while, and its widgets are gone by then */
static void stop_loading(Window *window) {
	if (window->loading)
		g_cancellable_cancel(window->loading);
}


static void free_window(gpointer data) {
	Window *window = data;
	g_clear_object(&window->loading);
	g_clear_object(&window->file);
	free_animation_bar(window->animation_bar);
	free_info_panel(window->info_panel);
	free_viewer(window->viewer);
	g_free(window);
}


/* Only the last breakpoint that fits applies, so the small one repeats what the narrow one does */
static void add_narrow_layouts(Window *window) {
	const char *const conditions[] = {NARROW_WINDOW, SMALL_WINDOW};
	for (guint index = 0; index < G_N_ELEMENTS(conditions); index++) {
		AdwBreakpoint *breakpoint = adw_breakpoint_new(adw_breakpoint_condition_parse(conditions[index]));
		add_narrow_header_layout(&window->header, breakpoint, g_strcmp0(conditions[index], SMALL_WINDOW) == 0);
		adw_breakpoint_add_setters(breakpoint, G_OBJECT(window->split), "collapsed", TRUE, NULL);
		adw_application_window_add_breakpoint(ADW_APPLICATION_WINDOW(window->window), breakpoint);
	}
	gtk_widget_set_size_request(window->window, MINIMUM_WIDTH, MINIMUM_HEIGHT);
}


Window *create_window(GtkApplication *application) {
	Window *window = g_new0(Window, 1);
	WindowGeometry geometry;
	load_window_state(&geometry);
	window->window = adw_application_window_new(application);
	g_object_set_data_full(G_OBJECT(window->window), "window", window, free_window);
	gtk_window_set_title(GTK_WINDOW(window->window), TEXT_APPLICATION_NAME);
	watch_window_frames(window->window);
	apply_window_geometry(GTK_WINDOW(window->window), &geometry);
	add_actions(window);
	adw_application_window_set_content(ADW_APPLICATION_WINDOW(window->window), create_content(window));
	add_narrow_layouts(window);
	add_viewer_keys(window->viewer, window->window);
	add_file_drop(window->window, open_dropped_files, window);
	g_signal_connect(window->window, "close-request", G_CALLBACK(close_window), window);
	g_signal_connect_swapped(window->window, "destroy", G_CALLBACK(stop_loading), window);
	return window;
}


GtkWindow *get_gtk_window(Window *window) {
	return GTK_WINDOW(window->window);
}


static gboolean fade_in_empty_page(gpointer data) {
	Window *window = data;
	if (!window->is_started)
		show_page(window, "empty", gtk_stack_get_transition_type(GTK_STACK(window->stack)));
	return G_SOURCE_REMOVE;
}


void show_window_start(Window *window) {
	if (!window->is_started)
		run_after_frame(window->window, fade_in_empty_page, window, NULL);
}


void refresh_window(Window *window) {
	redraw_viewer(window->viewer);
	show_panel_state(window);
}
