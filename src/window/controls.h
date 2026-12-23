#pragma once

#include <gtk/gtk.h>

/* A button or a switch that shows an icon and runs an action. A click leaves the keyboard with the view, so its keys
 * keep working */
GtkWidget *create_button(const char *icon, const char *tooltip, const char *action);
GtkWidget *create_toggle(const char *icon, const char *tooltip, const char *action);
/* Gives the keyboard back to the view when the button's menu or list closes, so Space plays and does not open it
 * again */
void return_focus(GtkWidget *menu_button, GtkWidget *view);
/* Controls that belong together sit close, and groups keep the wider gap of their bar between them */
GtkWidget *create_group(GtkWidget *const *controls, guint count);
