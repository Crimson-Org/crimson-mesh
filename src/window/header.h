#pragma once

#include <adwaita.h>

/* The header bar's parts that the window changes later */
typedef struct {
	GtkWidget *bar, *title, *skeleton_button;
	/* The controls for the model, shown only while one is in view, since the other pages lead on with Open */
	GtkWidget *view_switches, *view_choices;
	/* The switches stand in the header in a wide window and fold into the view menu in a narrow one */
	GtkWidget *switch_group, *view_menu_button;
	/* These are in the main menu too, so a small window leaves them out */
	GtkWidget *camera_group, *look_button;
} Header;

/* The view controls fade as long as the pages below do, so both arrive together, and the menus give the keyboard back to
 * the view */
void create_header(Header *header, GtkWidget *view_area, guint fade_duration);
void show_view_controls(const Header *header, gboolean is_shown, gboolean fades);
/* Folds the view switches into one menu while the breakpoint applies, so the title stays readable, and in a small window
 * also leaves out what the main menu has */
void add_narrow_header_layout(const Header *header, AdwBreakpoint *narrow, gboolean is_small);
/* Gives the page the single keys the menus name, such as F, which it takes unless something in focus uses them, such
 * as Space pressing a button */
void add_view_keys(GtkWidget *page);
