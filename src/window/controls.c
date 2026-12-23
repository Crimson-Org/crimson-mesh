#include "common/app/startup.h"
#include "common/widgets/spacing.h"
#include "window/controls.h"


static GtkWidget *set_up_control(GtkWidget *button, const char *icon, const char *tooltip, const char *action) {
	gtk_button_set_icon_name(GTK_BUTTON(button), icon);
	gtk_widget_set_tooltip_text(button, tooltip);
	gtk_actionable_set_action_name(GTK_ACTIONABLE(button), action);
	gtk_widget_set_focus_on_click(button, FALSE);
	return button;
}


GtkWidget *create_button(const char *icon, const char *tooltip, const char *action) {
	return set_up_control(gtk_button_new(), icon, tooltip, action);
}


GtkWidget *create_toggle(const char *icon, const char *tooltip, const char *action) {
	return set_up_control(gtk_toggle_button_new(), icon, tooltip, action);
}


GtkWidget *create_group(GtkWidget *const *controls, guint count) {
	GtkWidget *group = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, SPACING_HAIRLINE);
	for (guint index = 0; index < count; index++)
		gtk_box_append(GTK_BOX(group), controls[index]);
	return group;
}


static gboolean focus_view(gpointer view) {
	gtk_widget_grab_focus(view);
	return G_SOURCE_REMOVE;
}


/* GTK gives the keyboard to the button right after the menu says it closed, so the view takes it in the next frame. The
 * start page and the error page have no view in sight, and keep it. */
static void focus_view_next(GtkWidget *view) {
	if (gtk_widget_get_mapped(view))
		run_after_frame(view, focus_view, view, NULL);
}


void return_focus(GtkWidget *menu_button, GtkWidget *view) {
	g_signal_connect_object(gtk_menu_button_get_popover(GTK_MENU_BUTTON(menu_button)), "closed",
		G_CALLBACK(focus_view_next), view, G_CONNECT_SWAPPED);
}
