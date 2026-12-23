#include "common/widgets/spacing.h"
#include "lang/en.h"
#include "model/model-info.h"
#include "window/animation-picker.h"

/* A list that shows every animation at once needs no search */
#define ROWS_WITHOUT_SEARCH 10
#define LIST_HEIGHT 380
#define LEAST_SEARCH_CHARACTERS 24
/* The button and the rows are as wide as the longest name within these limits, whichever name they show, so nothing
 * moves when the animation changes */
#define SHORTEST_NAME 8
#define LONGEST_BUTTON_NAME 22
#define LONGEST_ROW_NAME 40
#define NARROW_BUTTON_NAME 10

struct AnimationPicker {
	GListStore *animations;
	GtkWidget *button, *name, *popover, *search, *scroller, *no_match, *list;
	/* The animation in view, and the row under the pointer or the keyboard among the rows the search leaves */
	GtkSingleSelection *current, *row;
	GtkFilterListModel *found;
	GtkStringFilter *filter;
	guint longest_name;
	gboolean is_narrow;
	/* The open list has been laid out with all its rows */
	gboolean is_laid_out;
	AnimationPicked picked;
	gpointer data;
};


static void fix_label_width(GtkWidget *label, guint characters) {
	gtk_label_set_width_chars(GTK_LABEL(label), (int)characters);
	gtk_label_set_max_width_chars(GTK_LABEL(label), (int)characters);
}


/* The mark follows the animation in view, also on rows that are already made */
static void mark_current(GtkListItem *item, GParamSpec *spec, GtkSingleSelection *current) {
	GtkWidget *mark = gtk_widget_get_last_child(gtk_list_item_get_child(item));
	gboolean is_current = gtk_list_item_get_item(item) == gtk_single_selection_get_selected_item(current);
	gtk_widget_set_opacity(mark, is_current ? 1 : 0);
}


static void set_up_row(GtkSignalListItemFactory *factory, GtkListItem *item, AnimationPicker *picker) {
	GtkWidget *name = gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(name), 0);
	gtk_label_set_ellipsize(GTK_LABEL(name), PANGO_ELLIPSIZE_MIDDLE);
	gtk_widget_set_hexpand(name, TRUE);
	GtkWidget *duration = gtk_label_new(NULL);
	gtk_widget_add_css_class(duration, "numeric");
	gtk_widget_add_css_class(duration, "dimmed");
	GtkWidget *mark = gtk_image_new_from_icon_name("object-select-symbolic");
	GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_NORMAL);
	gtk_box_append(GTK_BOX(row), name);
	gtk_box_append(GTK_BOX(row), duration);
	gtk_box_append(GTK_BOX(row), mark);
	gtk_list_item_set_child(item, row);
}


static void bind_row(GtkSignalListItemFactory *factory, GtkListItem *item, AnimationPicker *picker) {
	GtkWidget *name = gtk_widget_get_first_child(gtk_list_item_get_child(item));
	const CrimsonInfoRow *animation = gtk_list_item_get_item(item);
	gtk_label_set_text(GTK_LABEL(name), animation->name);
	gtk_label_set_text(GTK_LABEL(gtk_widget_get_next_sibling(name)), animation->value);
	fix_label_width(name, MIN(picker->longest_name, LONGEST_ROW_NAME));
	g_signal_connect_swapped(picker->current, "notify::selected-item", G_CALLBACK(mark_current), item);
	mark_current(item, NULL, picker->current);
}


static void unbind_row(GtkSignalListItemFactory *factory, GtkListItem *item, AnimationPicker *picker) {
	g_signal_handlers_disconnect_by_data(picker->current, item);
}


static void pick_row(GtkListView *list, guint position, AnimationPicker *picker) {
	g_autoptr(CrimsonInfoRow) animation = g_list_model_get_item(G_LIST_MODEL(picker->row), position);
	guint index = 0;
	g_list_store_find(picker->animations, animation, &index);
	gtk_popover_popdown(GTK_POPOVER(picker->popover));
	picker->picked(index, picker->data);
}


static void pick_found(GtkSearchEntry *search, AnimationPicker *picker) {
	guint position = gtk_single_selection_get_selected(picker->row);
	if (position != GTK_INVALID_LIST_POSITION)
		pick_row(GTK_LIST_VIEW(picker->list), position, picker);
}


static void stop_search(GtkSearchEntry *search, AnimationPicker *picker) {
	gtk_popover_popdown(GTK_POPOVER(picker->popover));
}


/* The rows are all of one height, so the row's place in the list is its share of the list's height, which is known from
 * the open list's first frame on */
static gboolean centre_row(GtkWidget *widget, GdkFrameClock *clock, gpointer data) {
	AnimationPicker *picker = data;
	if (!picker->is_laid_out) {
		picker->is_laid_out = TRUE;
		return G_SOURCE_CONTINUE;
	}
	GtkAdjustment *scroll = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(picker->scroller));
	guint count = g_list_model_get_n_items(G_LIST_MODEL(picker->row));
	double row_height = gtk_adjustment_get_upper(scroll) / MAX(count, 1);
	double middle = (gtk_single_selection_get_selected(picker->row) + 0.5) * row_height;
	gtk_adjustment_set_value(scroll, middle - gtk_adjustment_get_page_size(scroll) / 2);
	return G_SOURCE_REMOVE;
}


/* The place of the animation in view among the rows the search leaves, or the first row when the search hides it */
static guint find_current_row(AnimationPicker *picker) {
	const gpointer current = gtk_single_selection_get_selected_item(picker->current);
	guint count = g_list_model_get_n_items(G_LIST_MODEL(picker->row));
	for (guint position = 0; position < count; position++) {
		g_autoptr(CrimsonInfoRow) animation = g_list_model_get_item(G_LIST_MODEL(picker->row), position);
		if (animation == current)
			return position;
	}
	return 0;
}


static void show_row(AnimationPicker *picker, guint position) {
	gboolean has_rows = g_list_model_get_n_items(G_LIST_MODEL(picker->row)) > 0;
	gtk_widget_set_visible(picker->no_match, !has_rows);
	if (!has_rows)
		return;
	gtk_list_view_scroll_to(GTK_LIST_VIEW(picker->list), position, GTK_LIST_SCROLL_SELECT, NULL);
	picker->is_laid_out = FALSE;
	gtk_widget_add_tick_callback(picker->list, centre_row, picker, NULL);
}


/* The search stays as it was when the list closed */
static void open_at_current(GtkWidget *popover, AnimationPicker *picker) {
	show_row(picker, find_current_row(picker));
}


/* Enter picks the first animation found, and an emptied search shows the animation in view again */
static void change_search(GtkEditable *search, AnimationPicker *picker) {
	const char *text = gtk_editable_get_text(search);
	gtk_string_filter_set_search(picker->filter, text);
	show_row(picker, *text == '\0' ? find_current_row(picker) : 0);
}


static void show_current_name(GtkSingleSelection *current, GParamSpec *spec, AnimationPicker *picker) {
	const CrimsonInfoRow *animation = gtk_single_selection_get_selected_item(current);
	const char *name = animation ? animation->name : "";
	gtk_label_set_text(GTK_LABEL(picker->name), name);
	gtk_widget_set_tooltip_text(picker->button, name);
}


static GtkWidget *create_list(AnimationPicker *picker) {
	GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
	g_signal_connect(factory, "setup", G_CALLBACK(set_up_row), picker);
	g_signal_connect(factory, "bind", G_CALLBACK(bind_row), picker);
	g_signal_connect(factory, "unbind", G_CALLBACK(unbind_row), picker);
	GtkWidget *list = gtk_list_view_new(GTK_SELECTION_MODEL(g_object_ref(picker->row)), factory);
	gtk_list_view_set_single_click_activate(GTK_LIST_VIEW(list), TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(list), GTK_ACCESSIBLE_PROPERTY_LABEL, TEXT_ANIMATIONS, -1);
	g_signal_connect(list, "activate", G_CALLBACK(pick_row), picker);
	return list;
}


static GtkWidget *create_popover(AnimationPicker *picker) {
	picker->search = gtk_search_entry_new();
	gtk_editable_set_width_chars(GTK_EDITABLE(picker->search), LEAST_SEARCH_CHARACTERS);
	gtk_widget_add_css_class(picker->search, "animation-search");
	/* The rows follow each letter at once, since "search-changed" waits and Enter could then pick an old row */
	g_signal_connect(picker->search, "changed", G_CALLBACK(change_search), picker);
	g_signal_connect(picker->search, "activate", G_CALLBACK(pick_found), picker);
	g_signal_connect(picker->search, "stop-search", G_CALLBACK(stop_search), picker);
	picker->list = create_list(picker);
	picker->scroller = gtk_scrolled_window_new();
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(picker->scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(picker->scroller), TRUE);
	gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(picker->scroller), LIST_HEIGHT);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(picker->scroller), picker->list);
	/* A shade at the edges shows that the list goes on */
	gtk_widget_add_css_class(picker->scroller, "undershoot-top");
	gtk_widget_add_css_class(picker->scroller, "undershoot-bottom");
	picker->no_match = gtk_label_new(TEXT_NO_ANIMATION_FOUND);
	gtk_widget_add_css_class(picker->no_match, "dimmed");
	gtk_widget_set_visible(picker->no_match, FALSE);
	GtkWidget *results = gtk_overlay_new();
	gtk_overlay_set_child(GTK_OVERLAY(results), picker->scroller);
	gtk_overlay_add_overlay(GTK_OVERLAY(results), picker->no_match);
	GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
	gtk_box_append(GTK_BOX(content), picker->search);
	gtk_box_append(GTK_BOX(content), results);
	GtkWidget *popover = gtk_popover_new();
	gtk_widget_add_css_class(popover, "menu");
	gtk_widget_add_css_class(popover, "animation-list");
	gtk_popover_set_has_arrow(GTK_POPOVER(popover), FALSE);
	gtk_popover_set_offset(GTK_POPOVER(popover), 0, -SPACING_NORMAL);
	gtk_popover_set_child(GTK_POPOVER(popover), content);
	g_signal_connect(popover, "map", G_CALLBACK(open_at_current), picker);
	return popover;
}


static void size_button(AnimationPicker *picker) {
	guint most = picker->is_narrow ? NARROW_BUTTON_NAME : LONGEST_BUTTON_NAME;
	fix_label_width(picker->name, MIN(picker->longest_name, most));
}


static char *get_row_name(const CrimsonInfoRow *animation, gpointer data) {
	return g_strdup(animation->name);
}


AnimationPicker *create_animation_picker(AnimationPicked picked, gpointer data) {
	AnimationPicker *picker = g_new0(AnimationPicker, 1);
	picker->picked = picked;
	picker->data = data;
	picker->current = gtk_single_selection_new(NULL);
	g_signal_connect(picker->current, "notify::selected-item", G_CALLBACK(show_current_name), picker);
	picker->filter = gtk_string_filter_new(gtk_cclosure_expression_new(G_TYPE_STRING, NULL, 0, NULL,
		G_CALLBACK(get_row_name), NULL, NULL));
	picker->found = gtk_filter_list_model_new(NULL, GTK_FILTER(g_object_ref(picker->filter)));
	picker->row = gtk_single_selection_new(G_LIST_MODEL(g_object_ref(picker->found)));
	picker->name = gtk_label_new(NULL);
	gtk_label_set_ellipsize(GTK_LABEL(picker->name), PANGO_ELLIPSIZE_MIDDLE);
	gtk_label_set_xalign(GTK_LABEL(picker->name), 0);
	GtkWidget *content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_SMALL);
	gtk_box_append(GTK_BOX(content), picker->name);
	gtk_box_append(GTK_BOX(content), gtk_image_new_from_icon_name("pan-up-symbolic"));
	picker->popover = create_popover(picker);
	picker->button = gtk_menu_button_new();
	gtk_menu_button_set_child(GTK_MENU_BUTTON(picker->button), content);
	gtk_menu_button_set_direction(GTK_MENU_BUTTON(picker->button), GTK_ARROW_UP);
	gtk_menu_button_set_popover(GTK_MENU_BUTTON(picker->button), picker->popover);
	gtk_widget_add_css_class(picker->button, "flat");
	gtk_widget_set_focus_on_click(picker->button, FALSE);
	return picker;
}


GtkWidget *get_picker_widget(AnimationPicker *picker) {
	return picker->button;
}


void set_picker_animations(AnimationPicker *picker, const Model *model) {
	/* Another model has other animations, so an old search would hide them */
	gtk_editable_set_text(GTK_EDITABLE(picker->search), "");
	g_clear_object(&picker->animations);
	picker->animations = describe_animations(model);
	guint count = g_list_model_get_n_items(G_LIST_MODEL(picker->animations));
	picker->longest_name = SHORTEST_NAME;
	for (guint index = 0; index < count; index++) {
		g_autoptr(CrimsonInfoRow) animation = g_list_model_get_item(G_LIST_MODEL(picker->animations), index);
		picker->longest_name = MAX(picker->longest_name, (guint)g_utf8_strlen(animation->name, -1));
	}
	size_button(picker);
	gtk_single_selection_set_model(picker->current, G_LIST_MODEL(picker->animations));
	gtk_filter_list_model_set_model(picker->found, G_LIST_MODEL(picker->animations));
	g_autofree char *hint = g_strdup_printf(TEXT_FIND_ANIMATION, count);
	gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(picker->search), hint);
	gboolean has_search = count > ROWS_WITHOUT_SEARCH;
	gtk_widget_set_visible(picker->search, has_search);
	gtk_search_entry_set_key_capture_widget(GTK_SEARCH_ENTRY(picker->search), has_search ? picker->popover : NULL);
	/* A searched list keeps its height, so the search field stays where it is */
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(picker->scroller), has_search ? LIST_HEIGHT : -1);
}


guint get_picker_index(AnimationPicker *picker) {
	return gtk_single_selection_get_selected(picker->current);
}


void set_picker_index(AnimationPicker *picker, guint index) {
	gtk_single_selection_set_selected(picker->current, index);
}


GtkSingleSelection *get_picker_selection(AnimationPicker *picker) {
	return picker->current;
}


void set_picker_narrow(AnimationPicker *picker, gboolean is_narrow) {
	picker->is_narrow = is_narrow;
	size_button(picker);
}


/* The rows go with the window first, and only then what they watch */
void free_animation_picker(AnimationPicker *picker) {
	g_signal_handlers_disconnect_by_data(picker->current, picker);
	g_object_unref(picker->current);
	g_object_unref(picker->row);
	g_object_unref(picker->filter);
	g_object_unref(picker->found);
	g_clear_object(&picker->animations);
	g_free(picker);
}
