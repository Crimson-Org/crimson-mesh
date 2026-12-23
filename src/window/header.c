#include "app/view-options.h"
#include "common/widgets/spacing.h"
#include "lang/en.h"
#include "window/controls.h"
#include "window/header.h"

#define ACCEL_ATTRIBUTE "accel"

/* Keys that act on the view, which reach it only when no focused button or dialog took them */
static const struct {
	const char *key, *action;
} VIEW_KEYS[] = {
	{"f", "win.frame"}, {"Home", "win.frame"}, {"g", "app.grid"}, {"z", "app.wireframe"}, {"j", "app.skeleton"},
	{"t", "app.textures"}, {"h", "app.shading"}, {"r", "app.turntable"}, {"l", "app.next-lighting"},
	{"b", "app.next-background"}, {"i", "app.info"}, {"space", "win.play"}, {"p", "win.previous-animation"},
	{"n", "win.next-animation"},
};

static const char *const LIGHTING_TITLES[LIGHTING_COUNT] = {
	TEXT_LIGHT_STUDIO, TEXT_LIGHT_DAYLIGHT, TEXT_LIGHT_HEADLIGHT,
};
static const char *const BACKGROUND_TITLES[BACKGROUND_COUNT] = {
	TEXT_BACKGROUND_BLACK, TEXT_BACKGROUND_MIDNIGHT, TEXT_BACKGROUND_CHARCOAL, TEXT_BACKGROUND_STUDIO,
	TEXT_BACKGROUND_LIGHT,
};


static GMenu *create_choice_menu(const char *action, const char *const *names, const char *const *titles, int count) {
	GMenu *menu = g_menu_new();
	for (int index = 0; index < count; index++) {
		g_autofree char *detailed = g_strdup_printf("app.%s::%s", action, names[index]);
		g_menu_append(menu, titles[index], detailed);
	}
	return menu;
}


static const char *find_view_key(const char *action) {
	for (guint index = 0; index < G_N_ELEMENTS(VIEW_KEYS); index++)
		if (g_strcmp0(VIEW_KEYS[index].action, action) == 0)
			return VIEW_KEYS[index].key;
	return NULL;
}


/* A view action's menu item shows the action's key, as items with application shortcuts do */
static void append_view_item(GMenu *menu, const char *label, const char *action) {
	g_autoptr(GMenuItem) item = g_menu_item_new(label, action);
	const char *key = find_view_key(action);
	if (key)
		g_menu_item_set_attribute(item, ACCEL_ATTRIBUTE, "s", key);
	g_menu_append_item(menu, item);
}


static GMenu *create_view_menu(void) {
	GMenu *view = g_menu_new();
	append_view_item(view, TEXT_GRID, "app.grid");
	append_view_item(view, TEXT_WIREFRAME, "app.wireframe");
	append_view_item(view, TEXT_SKELETON, "app.skeleton");
	append_view_item(view, TEXT_TEXTURES, "app.textures");
	append_view_item(view, TEXT_SHADING, "app.shading");
	append_view_item(view, TEXT_TURNTABLE, "app.turntable");
	append_view_item(view, TEXT_INFO, "app.info");
	return view;
}


/* Lighting and background share one button, each list of choices under a heading */
static GMenu *create_look_menu(GMenuModel *lighting, GMenuModel *backgrounds) {
	GMenu *looks = g_menu_new();
	g_menu_append_section(looks, TEXT_LIGHTING, lighting);
	g_menu_append_section(looks, TEXT_BACKGROUND, backgrounds);
	return looks;
}


/* Laid out as Crimson Code's menu, the everyday commands first, then how the model is seen, then the program */
static GMenu *create_main_menu(GMenuModel *view, GMenuModel *lighting, GMenuModel *backgrounds) {
	g_autoptr(GMenu) everyday = g_menu_new();
	g_menu_append(everyday, TEXT_OPEN, "win.open");
	g_autoptr(GMenu) submenus = g_menu_new();
	append_view_item(submenus, TEXT_FRAME, "win.frame");
	g_menu_append_submenu(submenus, TEXT_VIEW, view);
	g_menu_append_submenu(submenus, TEXT_LIGHTING, lighting);
	g_menu_append_submenu(submenus, TEXT_BACKGROUND, backgrounds);
	g_autoptr(GMenu) program = g_menu_new();
	g_menu_append(program, TEXT_SETTINGS, "app.settings");
	g_menu_append(program, TEXT_ABOUT, "app.about");
	g_menu_append(program, TEXT_QUIT, "app.quit");
	GMenu *menu = g_menu_new();
	g_menu_append_section(menu, NULL, G_MENU_MODEL(everyday));
	g_menu_append_section(menu, NULL, G_MENU_MODEL(submenus));
	g_menu_append_section(menu, NULL, G_MENU_MODEL(program));
	return menu;
}


static GtkWidget *create_menu_button(const char *icon, const char *tooltip, GMenuModel *menu) {
	GtkWidget *button = gtk_menu_button_new();
	gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(button), icon);
	gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(button), menu);
	gtk_widget_set_focus_on_click(button, FALSE);
	gtk_widget_set_tooltip_text(button, tooltip);
	return button;
}


/* The controls for the model fade in and out as one */
static GtkWidget *create_view_controls(GtkWidget *child, guint fade_duration) {
	GtkWidget *revealer = gtk_revealer_new();
	gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), fade_duration);
	gtk_revealer_set_child(GTK_REVEALER(revealer), child);
	return revealer;
}


/* What the model shows sits by Open */
static GtkWidget *create_switches(Header *header, GMenuModel *view_menu) {
	/* The skeleton switch is the same for every window, but only a model with a skeleton can show one */
	header->skeleton_button = create_toggle("crimson-skeleton-symbolic", TEXT_SKELETON_TOOLTIP, "app.skeleton");
	gtk_widget_set_sensitive(header->skeleton_button, FALSE);
	GtkWidget *const shown[] = {
		create_toggle("crimson-grid-symbolic", TEXT_GRID_TOOLTIP, "app.grid"),
		create_toggle("crimson-wireframe-symbolic", TEXT_WIREFRAME_TOOLTIP, "app.wireframe"),
		header->skeleton_button,
		create_toggle("crimson-textures-symbolic", TEXT_TEXTURES_TOOLTIP, "app.textures"),
		create_toggle("crimson-shading-symbolic", TEXT_SHADING_TOOLTIP, "app.shading"),
	};
	header->switch_group = create_group(shown, G_N_ELEMENTS(shown));
	header->view_menu_button = create_menu_button("view-reveal-symbolic", TEXT_VIEW_TOOLTIP, view_menu);
	gtk_widget_set_visible(header->view_menu_button, FALSE);
	GtkWidget *open = gtk_button_new_with_label(TEXT_OPEN);
	gtk_widget_set_tooltip_text(open, TEXT_OPEN_TOOLTIP);
	gtk_actionable_set_action_name(GTK_ACTIONABLE(open), "win.open");
	GtkWidget *switches = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_NORMAL);
	gtk_box_append(GTK_BOX(switches), open);
	gtk_box_append(GTK_BOX(switches), header->switch_group);
	gtk_box_append(GTK_BOX(switches), header->view_menu_button);
	return switches;
}


/* The camera, the lighting and backdrop, and the info panel over its own side sit by the menu */
static GtkWidget *create_choices(Header *header, GMenuModel *look_menu) {
	GtkWidget *const camera[] = {
		create_button("crimson-frame-symbolic", TEXT_FRAME_TOOLTIP, "win.frame"),
		create_toggle("crimson-turntable-symbolic", TEXT_TURNTABLE_TOOLTIP, "app.turntable"),
	};
	header->camera_group = create_group(camera, G_N_ELEMENTS(camera));
	header->look_button = create_menu_button("crimson-look-symbolic", TEXT_LOOK_TOOLTIP, look_menu);
	GtkWidget *const panels[] = {
		header->look_button, create_toggle("crimson-info-symbolic", TEXT_INFO_TOOLTIP, "app.info"),
	};
	GtkWidget *choices = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_NORMAL);
	gtk_box_append(GTK_BOX(choices), header->camera_group);
	gtk_box_append(GTK_BOX(choices), create_group(panels, G_N_ELEMENTS(panels)));
	return choices;
}


void create_header(Header *header, GtkWidget *view_area, guint fade_duration) {
	g_autoptr(GMenu) view = create_view_menu();
	g_autoptr(GMenu) lighting = create_choice_menu("lighting", LIGHTING_NAMES, LIGHTING_TITLES, LIGHTING_COUNT);
	g_autoptr(GMenu) backgrounds = create_choice_menu("background", BACKGROUND_NAMES, BACKGROUND_TITLES,
		BACKGROUND_COUNT);
	g_autoptr(GMenu) looks = create_look_menu(G_MENU_MODEL(lighting), G_MENU_MODEL(backgrounds));
	g_autoptr(GMenu) menu = create_main_menu(G_MENU_MODEL(view), G_MENU_MODEL(lighting), G_MENU_MODEL(backgrounds));
	header->bar = adw_header_bar_new();
	header->title = adw_window_title_new(TEXT_APPLICATION_NAME, NULL);
	adw_header_bar_set_title_widget(ADW_HEADER_BAR(header->bar), header->title);
	header->view_switches = create_view_controls(create_switches(header, G_MENU_MODEL(view)), fade_duration);
	adw_header_bar_pack_start(ADW_HEADER_BAR(header->bar), header->view_switches);
	GtkWidget *menu_button = create_menu_button("open-menu-symbolic", TEXT_MENU, G_MENU_MODEL(menu));
	adw_header_bar_pack_end(ADW_HEADER_BAR(header->bar), menu_button);
	header->view_choices = create_view_controls(create_choices(header, G_MENU_MODEL(looks)), fade_duration);
	gtk_widget_set_margin_end(header->view_choices, SPACING_SMALL);
	adw_header_bar_pack_end(ADW_HEADER_BAR(header->bar), header->view_choices);
	GtkWidget *const menu_buttons[] = {menu_button, header->view_menu_button, header->look_button};
	for (guint index = 0; index < G_N_ELEMENTS(menu_buttons); index++)
		return_focus(menu_buttons[index], view_area);
}


void show_view_controls(const Header *header, gboolean is_shown, gboolean fades) {
	GtkRevealerTransitionType fade = fades ? GTK_REVEALER_TRANSITION_TYPE_CROSSFADE
		: GTK_REVEALER_TRANSITION_TYPE_NONE;
	GtkWidget *const controls[] = {header->view_switches, header->view_choices};
	for (guint index = 0; index < G_N_ELEMENTS(controls); index++) {
		gtk_revealer_set_transition_type(GTK_REVEALER(controls[index]), fade);
		gtk_revealer_set_reveal_child(GTK_REVEALER(controls[index]), is_shown);
	}
}


void add_narrow_header_layout(const Header *header, AdwBreakpoint *narrow, gboolean is_small) {
	adw_breakpoint_add_setters(narrow, G_OBJECT(header->switch_group), "visible", FALSE,
		G_OBJECT(header->view_menu_button), "visible", TRUE,
		G_OBJECT(header->camera_group), "visible", !is_small,
		G_OBJECT(header->look_button), "visible", !is_small, NULL);
}


void add_view_keys(GtkWidget *page) {
	GtkEventController *keys = gtk_shortcut_controller_new();
	for (guint index = 0; index < G_N_ELEMENTS(VIEW_KEYS); index++)
		gtk_shortcut_controller_add_shortcut(GTK_SHORTCUT_CONTROLLER(keys), gtk_shortcut_new(
			gtk_shortcut_trigger_parse_string(VIEW_KEYS[index].key), gtk_named_action_new(VIEW_KEYS[index].action)));
	gtk_widget_add_controller(page, keys);
}
