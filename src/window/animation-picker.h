#pragma once

#include <gtk/gtk.h>

#include "model/model.h"

/* A button that names the animation in view and opens the list of them all, with that animation in the middle */
typedef struct AnimationPicker AnimationPicker;

typedef void (*AnimationPicked)(guint index, gpointer data);

AnimationPicker *create_animation_picker(AnimationPicked picked, gpointer data);
GtkWidget *get_picker_widget(AnimationPicker *picker);
void set_picker_animations(AnimationPicker *picker, const Model *model);
/* The place of the animation in view, or GTK_INVALID_LIST_POSITION without animations */
guint get_picker_index(AnimationPicker *picker);
void set_picker_index(AnimationPicker *picker, guint index);
/* The animation in view among them all, for others that show which one it is */
GtkSingleSelection *get_picker_selection(AnimationPicker *picker);
/* A narrow button cuts long names shorter */
void set_picker_narrow(AnimationPicker *picker, gboolean is_narrow);
void free_animation_picker(AnimationPicker *picker);
