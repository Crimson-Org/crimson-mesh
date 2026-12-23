#pragma once

#include <gtk/gtk.h>

#include "model/model.h"

/* The side panel with all there is to tell about the model, in sections that open and close, with text to select and a
 * button that copies what the open sections show */
typedef struct InfoPanel InfoPanel;

typedef void (*InfoAnimationClicked)(guint index, gpointer data);

/* A click on an animation calls the function, and the panel marks the current one */
InfoPanel *create_info_panel(GtkSingleSelection *current_animation, InfoAnimationClicked clicked, gpointer data);
GtkWidget *get_info_panel_widget(InfoPanel *panel);
/* Lists the model's details, or nothing without one */
void show_model_info(InfoPanel *panel, const Model *model);
/* Opens and closes the sections as the view options say, which every window shares */
void show_open_sections(InfoPanel *panel);
void free_info_panel(InfoPanel *panel);
