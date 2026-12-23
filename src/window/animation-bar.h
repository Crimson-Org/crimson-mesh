#pragma once

#include <adwaita.h>

#include "model/model.h"
#include "render/viewer.h"

/* The controls that float over the bottom of the view while the model has animations: step, play, pick and scrub */
typedef struct AnimationBar AnimationBar;

/* Puts the actions play, previous-animation and next-animation on the map */
AnimationBar *create_animation_bar(Viewer *viewer, GActionMap *actions);
/* Lays the bar over the bottom of the overlay, where the viewer keeps the model clear of it */
void place_animation_bar(AnimationBar *bar, GtkOverlay *overlay);
/* Lists the model's animations and plays the first, or hides without any */
void show_animations(AnimationBar *bar, const Model *model);
/* Shows the animation and plays it, also when the bar was paused */
void play_animation(AnimationBar *bar, guint index);
/* The animation in view among the model's animations */
GtkSingleSelection *get_current_animation(AnimationBar *bar);
/* Moves the timeline along with the playing animation */
void follow_animation_time(AnimationBar *bar, float time);
/* The animation's name takes less room while the breakpoint applies */
void add_narrow_bar_layout(AnimationBar *bar, AdwBreakpoint *narrow);
void free_animation_bar(AnimationBar *bar);
