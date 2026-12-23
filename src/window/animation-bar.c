#include "common/widgets/spacing.h"
#include "lang/en.h"
#include "window/animation-bar.h"
#include "window/animation-picker.h"
#include "window/controls.h"

#define TIMELINE_STEP 0.01
/* GTK marks a slider so from the press to the release */
#define HELD_TIMELINE_CLASS "dragging"
/* The bar is this wide whichever animation it shows, or as wide as a narrower view, and the timeline takes the room
 * the other controls leave, so nothing moves when the animation changes */
#define BAR_WIDTH 780

struct AnimationBar {
	Viewer *viewer;
	const Model *model;
	AnimationPicker *picker;
	GtkWidget *widget, *previous_button, *play_button, *next_button, *timeline, *time_label, *duration_label;
	GSimpleAction *play_action, *previous_action, *next_action;
	/* The timeline is being moved by the animation and not by a drag */
	gboolean is_following_time;
};


static void show_time(AnimationBar *bar, float time) {
	g_autofree char *text = g_strdup_printf(TEXT_TIME, time);
	gtk_label_set_text(GTK_LABEL(bar->time_label), text);
}


void follow_animation_time(AnimationBar *bar, float time) {
	/* The pointer holding the timeline sets the time, so the animation waits there and does not move the slider away */
	if (gtk_widget_has_css_class(bar->timeline, HELD_TIMELINE_CLASS)) {
		seek_viewer(bar->viewer, (float)gtk_range_get_value(GTK_RANGE(bar->timeline)));
		return;
	}
	bar->is_following_time = TRUE;
	gtk_range_set_value(GTK_RANGE(bar->timeline), time);
	bar->is_following_time = FALSE;
	show_time(bar, time);
}


static void show_animation(AnimationBar *bar, guint index) {
	set_picker_index(bar->picker, index);
	set_viewer_animation(bar->viewer, index);
	float duration = get_viewer_duration(bar->viewer);
	bar->is_following_time = TRUE;
	gtk_range_set_range(GTK_RANGE(bar->timeline), 0, MAX(duration, TIMELINE_STEP));
	gtk_range_set_value(GTK_RANGE(bar->timeline), 0);
	bar->is_following_time = FALSE;
	g_autofree char *text = g_strdup_printf(TEXT_DURATION, duration);
	gtk_label_set_text(GTK_LABEL(bar->duration_label), text);
	show_time(bar, 0);
}


void play_animation(AnimationBar *bar, guint index) {
	show_animation(bar, index);
	g_action_change_state(G_ACTION(bar->play_action), g_variant_new_boolean(TRUE));
}


static void pick_animation(guint index, gpointer data) {
	play_animation(data, index);
}


GtkSingleSelection *get_current_animation(AnimationBar *bar) {
	return get_picker_selection(bar->picker);
}


/* The last animation leads on to the first, and the first back to the last */
static void step_animation(AnimationBar *bar, int step) {
	int count = (int)bar->model->animations->len;
	show_animation(bar, (guint)(((int)get_picker_index(bar->picker) + step + count) % count));
}


static void show_previous(GSimpleAction *action, GVariant *parameter, gpointer data) {
	step_animation(data, -1);
}


static void show_next(GSimpleAction *action, GVariant *parameter, gpointer data) {
	step_animation(data, 1);
}


static void move_timeline(GtkRange *range, AnimationBar *bar) {
	if (bar->is_following_time)
		return;
	float time = (float)gtk_range_get_value(range);
	seek_viewer(bar->viewer, time);
	show_time(bar, time);
}


/* The action, the button's icon and the viewer always change together */
static void show_playing(AnimationBar *bar, gboolean is_playing) {
	g_simple_action_set_state(bar->play_action, g_variant_new_boolean(is_playing));
	set_viewer_playing(bar->viewer, is_playing);
	gtk_button_set_icon_name(GTK_BUTTON(bar->play_button),
		is_playing ? "media-playback-pause-symbolic" : "media-playback-start-symbolic");
}


static void change_playing(GSimpleAction *action, GVariant *value, gpointer data) {
	show_playing(data, g_variant_get_boolean(value));
}


/* Both times keep the width of the model's longest animation, so the bar stays still when the time or the animation
 * changes, and the digits all take the same width */
static void size_time_labels(AnimationBar *bar) {
	float longest = 0;
	for (guint index = 0; index < bar->model->animations->len; index++)
		longest = MAX(longest, g_array_index(bar->model->animations, ModelAnimation, index).duration);
	g_autofree char *time = g_strdup_printf(TEXT_TIME, longest);
	gtk_label_set_width_chars(GTK_LABEL(bar->time_label), (int)g_utf8_strlen(time, -1));
	g_autofree char *duration = g_strdup_printf(TEXT_DURATION, longest);
	gtk_label_set_width_chars(GTK_LABEL(bar->duration_label), (int)g_utf8_strlen(duration, -1));
}


void show_animations(AnimationBar *bar, const Model *model) {
	guint count = model ? model->animations->len : 0;
	bar->model = model;
	gtk_widget_set_visible(bar->widget, count > 0);
	g_simple_action_set_enabled(bar->play_action, count > 0);
	g_simple_action_set_enabled(bar->previous_action, count > 1);
	g_simple_action_set_enabled(bar->next_action, count > 1);
	set_picker_animations(bar->picker, model);
	GtkWidget *const choosers[] = {bar->previous_button, bar->next_button, get_picker_widget(bar->picker)};
	for (guint index = 0; index < G_N_ELEMENTS(choosers); index++)
		gtk_widget_set_visible(choosers[index], count > 1);
	show_playing(bar, count > 0);
	if (count == 0)
		return;
	size_time_labels(bar);
	show_animation(bar, 0);
}


static void add_actions(AnimationBar *bar, GActionMap *actions) {
	static const GActionEntry ENTRIES[] = {
		{"play", NULL, NULL, "false", change_playing, {0}},
		{"previous-animation", show_previous, NULL, NULL, NULL, {0}},
		{"next-animation", show_next, NULL, NULL, NULL, {0}},
	};
	g_action_map_add_action_entries(actions, ENTRIES, G_N_ELEMENTS(ENTRIES), bar);
	bar->play_action = G_SIMPLE_ACTION(g_action_map_lookup_action(actions, "play"));
	bar->previous_action = G_SIMPLE_ACTION(g_action_map_lookup_action(actions, "previous-animation"));
	bar->next_action = G_SIMPLE_ACTION(g_action_map_lookup_action(actions, "next-animation"));
}


static GtkWidget *create_timeline(AnimationBar *bar) {
	GtkWidget *timeline = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, TIMELINE_STEP);
	gtk_scale_set_draw_value(GTK_SCALE(timeline), FALSE);
	gtk_widget_set_hexpand(timeline, TRUE);
	gtk_accessible_update_property(GTK_ACCESSIBLE(timeline), GTK_ACCESSIBLE_PROPERTY_LABEL, TEXT_TIMELINE, -1);
	g_signal_connect(timeline, "value-changed", G_CALLBACK(move_timeline), bar);
	return timeline;
}


static GtkWidget *create_times(AnimationBar *bar) {
	bar->time_label = gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(bar->time_label), 1);
	gtk_widget_add_css_class(bar->time_label, "numeric");
	bar->duration_label = gtk_label_new(NULL);
	gtk_label_set_xalign(GTK_LABEL(bar->duration_label), 0);
	gtk_widget_add_css_class(bar->duration_label, "numeric");
	gtk_widget_add_css_class(bar->duration_label, "dimmed");
	GtkWidget *times = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_TIGHT);
	gtk_widget_add_css_class(times, "animation-time");
	gtk_box_append(GTK_BOX(times), bar->time_label);
	gtk_box_append(GTK_BOX(times), bar->duration_label);
	return times;
}


AnimationBar *create_animation_bar(Viewer *viewer, GActionMap *actions) {
	AnimationBar *bar = g_new0(AnimationBar, 1);
	bar->viewer = viewer;
	bar->picker = create_animation_picker(pick_animation, bar);
	return_focus(get_picker_widget(bar->picker), get_viewer_widget(viewer));
	bar->previous_button = create_button("media-skip-backward-symbolic", TEXT_PREVIOUS_ANIMATION,
		"win.previous-animation");
	bar->play_button = create_toggle("media-playback-start-symbolic", TEXT_PLAY, "win.play");
	gtk_widget_add_css_class(bar->play_button, "play-button");
	bar->next_button = create_button("media-skip-forward-symbolic", TEXT_NEXT_ANIMATION, "win.next-animation");
	bar->timeline = create_timeline(bar);
	GtkWidget *const player[] = {bar->previous_button, bar->play_button, bar->next_button};
	for (guint index = 0; index < G_N_ELEMENTS(player); index++)
		gtk_widget_add_css_class(player[index], "circular");
	bar->widget = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_NORMAL);
	gtk_widget_add_css_class(bar->widget, "toolbar");
	gtk_widget_add_css_class(bar->widget, "osd");
	gtk_widget_add_css_class(bar->widget, "animation-bar");
	gtk_box_append(GTK_BOX(bar->widget), create_group(player, G_N_ELEMENTS(player)));
	gtk_box_append(GTK_BOX(bar->widget), get_picker_widget(bar->picker));
	gtk_box_append(GTK_BOX(bar->widget), bar->timeline);
	gtk_box_append(GTK_BOX(bar->widget), create_times(bar));
	gtk_widget_set_visible(bar->widget, FALSE);
	add_actions(bar, actions);
	return bar;
}


static gboolean allocate_bar(GtkOverlay *overlay, GtkWidget *child, GdkRectangle *place, AnimationBar *bar) {
	if (child != bar->widget)
		return FALSE;
	int width = gtk_widget_get_width(GTK_WIDGET(overlay));
	place->width = MIN(width, BAR_WIDTH);
	place->x = (width - place->width) / 2;
	gtk_widget_measure(child, GTK_ORIENTATION_VERTICAL, place->width, NULL, &place->height, NULL, NULL);
	place->y = gtk_widget_get_height(GTK_WIDGET(overlay)) - place->height;
	return TRUE;
}


void place_animation_bar(AnimationBar *bar, GtkOverlay *overlay) {
	g_signal_connect(overlay, "get-child-position", G_CALLBACK(allocate_bar), bar);
	gtk_overlay_add_overlay(overlay, bar->widget);
	set_viewer_cover(bar->viewer, bar->widget);
}


static void narrow_picker(AnimationBar *bar) {
	set_picker_narrow(bar->picker, TRUE);
}


static void widen_picker(AnimationBar *bar) {
	set_picker_narrow(bar->picker, FALSE);
}


void add_narrow_bar_layout(AnimationBar *bar, AdwBreakpoint *narrow) {
	g_signal_connect_swapped(narrow, "apply", G_CALLBACK(narrow_picker), bar);
	g_signal_connect_swapped(narrow, "unapply", G_CALLBACK(widen_picker), bar);
}


void free_animation_bar(AnimationBar *bar) {
	free_animation_picker(bar->picker);
	g_free(bar);
}
