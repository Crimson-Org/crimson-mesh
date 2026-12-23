#include <adwaita.h>

#include "app/view-options.h"
#include "common/widgets/spacing.h"
#include "lang/en.h"
#include "model/model-info.h"
#include "window/info-panel.h"

#define COPIED_INDENT 2

struct InfoPanel {
	GtkWidget *widget, *list, *toasts, *copy_button;
	/* The rows on show, those of closed sections left out, or NULL without a model */
	GtkTreeListModel *rows;
	char *model_name;
	/* One message for every copy, so quick clicks do not line up a row of them */
	AdwToast *copied;
	GtkSingleSelection *current_animation;
	InfoAnimationClicked clicked;
	gpointer data;
};


/* Only a text too long for its row needs a tooltip to be read */
static gboolean show_whole_text(GtkWidget *label, int x, int y, gboolean is_keyboard, GtkTooltip *tooltip,
	gpointer data) {
	if (!pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(label))))
		return FALSE;
	gtk_tooltip_set_text(tooltip, gtk_label_get_text(GTK_LABEL(label)));
	return TRUE;
}


/* The animation the row is for, by its place under the title of its section, or GTK_INVALID_LIST_POSITION for others */
static guint get_row_animation(GtkTreeListRow *place) {
	g_autoptr(GtkTreeListRow) parent = gtk_tree_list_row_get_parent(place);
	if (!parent)
		return GTK_INVALID_LIST_POSITION;
	g_autoptr(CrimsonInfoRow) title = gtk_tree_list_row_get_item(parent);
	if (!title->is_title || title->section != INFO_ANIMATIONS)
		return GTK_INVALID_LIST_POSITION;
	return gtk_tree_list_row_get_position(place) - gtk_tree_list_row_get_position(parent) - 1;
}


static void get_row_texts(GtkTreeExpander *expander, GtkLabel **name, GtkLabel **value) {
	GtkWidget *texts = gtk_tree_expander_get_child(expander);
	*name = GTK_LABEL(gtk_widget_get_first_child(texts));
	*value = GTK_LABEL(gtk_widget_get_last_child(texts));
}


/* The whole title opens and closes its section, as a click on the arrow does, and an animation plays */
static void use_row(InfoPanel *panel, GtkTreeExpander *expander) {
	GtkTreeListRow *place = gtk_tree_expander_get_list_row(expander);
	if (!place)
		return;
	if (gtk_tree_list_row_get_depth(place) == 0) {
		gtk_tree_list_row_set_expanded(place, !gtk_tree_list_row_get_expanded(place));
		return;
	}
	guint animation = get_row_animation(place);
	if (animation != GTK_INVALID_LIST_POSITION)
		panel->clicked(animation, panel->data);
}


static void click_row(GtkGestureClick *click, int count, double x, double y, InfoPanel *panel) {
	GtkWidget *expander = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(click));
	if (gtk_widget_contains(expander, x, y))
		use_row(panel, GTK_TREE_EXPANDER(expander));
}


static gboolean is_event_inside(GdkEvent *event, GtkWidget *widget) {
	GtkNative *native = gtk_widget_get_native(widget);
	double x, y, native_x, native_y;
	gtk_native_get_surface_transform(native, &native_x, &native_y);
	graphene_point_t point;
	return gdk_event_get_position(event, &x, &y)
		&& gtk_widget_compute_point(GTK_WIDGET(native), widget,
			&GRAPHENE_POINT_INIT((float)(x - native_x), (float)(y - native_y)), &point)
		&& gtk_widget_contains(widget, point.x, point.y);
}


/* A text that can be selected keeps every click from the row's own gesture, so the row hears of the release here, unless
 * the pointer selected some of the text */
static gboolean release_on_text(GtkEventController *controller, GdkEvent *event, InfoPanel *panel) {
	GtkWidget *label = gtk_event_controller_get_widget(controller);
	GdkEventType type = gdk_event_get_event_type(event);
	gboolean is_release = type == GDK_TOUCH_END
		|| (type == GDK_BUTTON_RELEASE && gdk_button_event_get_button(event) == GDK_BUTTON_PRIMARY);
	if (is_release && gtk_label_get_selectable(GTK_LABEL(label)) && is_event_inside(event, label)
		&& !gtk_label_get_selection_bounds(GTK_LABEL(label), NULL, NULL))
		use_row(panel, GTK_TREE_EXPANDER(gtk_widget_get_ancestor(label, GTK_TYPE_TREE_EXPANDER)));
	return GDK_EVENT_PROPAGATE;
}


static GtkWidget *create_text(InfoPanel *panel, PangoEllipsizeMode ellipsize) {
	GtkWidget *label = gtk_label_new(NULL);
	gtk_label_set_ellipsize(GTK_LABEL(label), ellipsize);
	gtk_widget_set_has_tooltip(label, TRUE);
	g_signal_connect(label, "query-tooltip", G_CALLBACK(show_whole_text), NULL);
	GtkEventController *releases = gtk_event_controller_legacy_new();
	g_signal_connect(releases, "event", G_CALLBACK(release_on_text), panel);
	gtk_widget_add_controller(label, releases);
	return label;
}


static void set_up_row(GtkSignalListItemFactory *factory, GtkListItem *item, InfoPanel *panel) {
	/* The room between the texts belongs to the row, so a click there selects nothing */
	GtkWidget *name = create_text(panel, PANGO_ELLIPSIZE_MIDDLE);
	gtk_widget_set_halign(name, GTK_ALIGN_START);
	gtk_widget_set_hexpand(name, TRUE);
	GtkWidget *value = create_text(panel, PANGO_ELLIPSIZE_START);
	gtk_widget_add_css_class(value, "info-value");
	gtk_widget_add_css_class(value, "numeric");
	GtkWidget *texts = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_NORMAL);
	gtk_box_append(GTK_BOX(texts), name);
	gtk_box_append(GTK_BOX(texts), value);
	GtkWidget *expander = gtk_tree_expander_new();
	gtk_tree_expander_set_child(GTK_TREE_EXPANDER(expander), texts);
	GtkGesture *click = gtk_gesture_click_new();
	g_signal_connect(click, "released", G_CALLBACK(click_row), panel);
	gtk_widget_add_controller(expander, GTK_EVENT_CONTROLLER(click));
	gtk_list_item_set_child(item, expander);
	/* A click on a row leaves the keyboard with the view */
	gtk_list_item_set_activatable(item, FALSE);
	gtk_list_item_set_selectable(item, FALSE);
}


/* A section opened or closed here does so in every window, and stays so for the next model and the next launch */
static void notice_section(GtkTreeListRow *place, GParamSpec *spec, gpointer data) {
	g_autoptr(CrimsonInfoRow) row = gtk_tree_list_row_get_item(place);
	set_view_switch(&get_view_options()->opens_section[row->section], gtk_tree_list_row_get_expanded(place));
}


static void toggle_class(GtkWidget *widget, const char *class, gboolean is_on) {
	(is_on ? gtk_widget_add_css_class : gtk_widget_remove_css_class)(widget, class);
}


static void mark_current(GtkListItem *item, GParamSpec *spec, GtkSingleSelection *current) {
	guint animation = get_row_animation(gtk_list_item_get_item(item));
	toggle_class(gtk_list_item_get_child(item), "info-current", animation != GTK_INVALID_LIST_POSITION
		&& animation == gtk_single_selection_get_selected(current));
}


static void bind_row(GtkSignalListItemFactory *factory, GtkListItem *item, InfoPanel *panel) {
	GtkTreeListRow *place = gtk_list_item_get_item(item);
	g_autoptr(CrimsonInfoRow) row = gtk_tree_list_row_get_item(place);
	GtkTreeExpander *expander = GTK_TREE_EXPANDER(gtk_list_item_get_child(item));
	gtk_tree_expander_set_list_row(expander, place);
	/* Only a tree needs its depth shown, and other lines keep the whole width */
	gtk_tree_expander_set_indent_for_depth(expander, row->is_in_tree);
	gtk_tree_expander_set_indent_for_icon(expander, row->is_in_tree || row->is_title);
	gboolean is_animation = get_row_animation(place) != GTK_INVALID_LIST_POSITION;
	toggle_class(GTK_WIDGET(expander), "info-title", row->is_title);
	toggle_class(GTK_WIDGET(expander), "info-empty", row->is_title && !row->children);
	toggle_class(GTK_WIDGET(expander), "info-animation", is_animation);
	GtkLabel *name, *value;
	get_row_texts(expander, &name, &value);
	gtk_label_set_text(name, row->name);
	gtk_label_set_text(value, row->value ? row->value : "");
	gtk_widget_set_visible(GTK_WIDGET(value), row->value != NULL);
	gtk_label_set_selectable(name, !row->is_title);
	gtk_label_set_selectable(value, !row->is_title);
	/* An empty section never opens, and its try to do so changes nothing for other models */
	if (row->is_title && row->children)
		g_signal_connect(place, "notify::expanded", G_CALLBACK(notice_section), item);
	if (is_animation)
		g_signal_connect_swapped(panel->current_animation, "notify::selected", G_CALLBACK(mark_current), item);
	mark_current(item, NULL, panel->current_animation);
}


static void unbind_row(GtkSignalListItemFactory *factory, GtkListItem *item, InfoPanel *panel) {
	g_signal_handlers_disconnect_by_data(gtk_list_item_get_item(item), item);
	g_signal_handlers_disconnect_by_data(panel->current_animation, item);
	GtkTreeExpander *expander = GTK_TREE_EXPANDER(gtk_list_item_get_child(item));
	gtk_tree_expander_set_list_row(expander, NULL);
	/* The next row that uses these texts starts with nothing selected */
	GtkLabel *name, *value;
	get_row_texts(expander, &name, &value);
	gtk_label_select_region(name, 0, 0);
	gtk_label_select_region(value, 0, 0);
}


/* The model's name and every row on show, one to a line and deeper ones further in */
static void copy_rows(InfoPanel *panel) {
	g_autoptr(GString) text = g_string_new(panel->model_name);
	guint count = g_list_model_get_n_items(G_LIST_MODEL(panel->rows));
	for (guint position = 0; position < count; position++) {
		g_autoptr(GtkTreeListRow) place = gtk_tree_list_model_get_row(panel->rows, position);
		g_autoptr(CrimsonInfoRow) row = gtk_tree_list_row_get_item(place);
		int indent = (int)gtk_tree_list_row_get_depth(place) * COPIED_INDENT;
		g_string_append_printf(text, "\n%*s%s", indent, "", row->name);
		if (row->value)
			g_string_append_printf(text, ": %s", row->value);
	}
	gdk_clipboard_set_text(gtk_widget_get_clipboard(panel->widget), text->str);
	adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(panel->toasts), g_object_ref(panel->copied));
}


static GtkWidget *create_list(InfoPanel *panel) {
	GtkListItemFactory *factory = gtk_signal_list_item_factory_new();
	g_signal_connect(factory, "setup", G_CALLBACK(set_up_row), panel);
	g_signal_connect(factory, "bind", G_CALLBACK(bind_row), panel);
	g_signal_connect(factory, "unbind", G_CALLBACK(unbind_row), panel);
	GtkWidget *list = gtk_list_view_new(NULL, factory);
	gtk_accessible_update_property(GTK_ACCESSIBLE(list), GTK_ACCESSIBLE_PROPERTY_LABEL, TEXT_INFO, -1);
	gtk_widget_add_css_class(list, "info-list");
	return list;
}


InfoPanel *create_info_panel(GtkSingleSelection *current_animation, InfoAnimationClicked clicked, gpointer data) {
	InfoPanel *panel = g_new0(InfoPanel, 1);
	panel->current_animation = g_object_ref(current_animation);
	panel->clicked = clicked;
	panel->data = data;
	panel->list = create_list(panel);
	GtkWidget *scroller = gtk_scrolled_window_new();
	/* A very deep tree of bones scrolls sideways, and the panel keeps its width */
	gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), panel->list);
	panel->copy_button = gtk_button_new_with_label(TEXT_COPY_INFO);
	gtk_widget_add_css_class(panel->copy_button, "info-copy");
	gtk_widget_set_focus_on_click(panel->copy_button, FALSE);
	g_signal_connect_swapped(panel->copy_button, "clicked", G_CALLBACK(copy_rows), panel);
	panel->copied = adw_toast_new(TEXT_INFO_COPIED);
	panel->toasts = adw_toast_overlay_new();
	adw_toast_overlay_set_child(ADW_TOAST_OVERLAY(panel->toasts), scroller);
	panel->widget = adw_toolbar_view_new();
	adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(panel->widget), panel->toasts);
	adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(panel->widget), panel->copy_button);
	show_model_info(panel, NULL);
	return panel;
}


GtkWidget *get_info_panel_widget(InfoPanel *panel) {
	return panel->widget;
}


static GListModel *get_children(gpointer item, gpointer data) {
	const CrimsonInfoRow *row = item;
	return row->children ? G_LIST_MODEL(g_object_ref(row->children)) : NULL;
}


void show_open_sections(InfoPanel *panel) {
	for (guint section = 0; panel->rows && section < INFO_SECTION_COUNT; section++) {
		g_autoptr(GtkTreeListRow) place = gtk_tree_list_model_get_child_row(panel->rows, section);
		gtk_tree_list_row_set_expanded(place, get_view_options()->opens_section[section]);
	}
}


void show_model_info(InfoPanel *panel, const Model *model) {
	g_clear_object(&panel->rows);
	g_free(panel->model_name);
	panel->model_name = model ? g_utf8_make_valid(model->name, -1) : NULL;
	gtk_widget_set_sensitive(panel->copy_button, model != NULL);
	if (!model) {
		gtk_list_view_set_model(GTK_LIST_VIEW(panel->list), NULL);
		return;
	}
	/* A section that opens shows its whole tree at once */
	const gboolean opens_children = TRUE;
	panel->rows = gtk_tree_list_model_new(describe_model(model), FALSE, opens_children, get_children, NULL, NULL);
	show_open_sections(panel);
	g_autoptr(GtkNoSelection) shown = gtk_no_selection_new(G_LIST_MODEL(g_object_ref(panel->rows)));
	gtk_list_view_set_model(GTK_LIST_VIEW(panel->list), GTK_SELECTION_MODEL(shown));
}


void free_info_panel(InfoPanel *panel) {
	g_clear_object(&panel->rows);
	g_object_unref(panel->copied);
	g_object_unref(panel->current_animation);
	g_free(panel->model_name);
	g_free(panel);
}
