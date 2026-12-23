#pragma once

#include <gtk/gtk.h>

#include "model/model-info.h"

/* Where the light on the model comes from */
typedef enum {
	LIGHTING_STUDIO,
	LIGHTING_DAYLIGHT,
	LIGHTING_HEADLIGHT,
	LIGHTING_COUNT,
} Lighting;

/* The colours behind the model, from dark to light */
typedef enum {
	BACKGROUND_BLACK,
	BACKGROUND_MIDNIGHT,
	BACKGROUND_CHARCOAL,
	BACKGROUND_STUDIO,
	BACKGROUND_LIGHT,
	BACKGROUND_COUNT,
} Background;

#define DEFAULT_SPEED 100
#define MINIMUM_SPEED 10
#define MAXIMUM_SPEED 400

/* What the window shows, chosen from the header bar, and how fast the view moves, chosen in Settings, kept between
 * launches and shared by every window */
typedef struct {
	gboolean shows_wireframe, shows_skeleton, shows_grid, shows_textures, shows_shading, shows_info, is_turning;
	/* The sections of the info panel that are open */
	gboolean opens_section[INFO_SECTION_COUNT];
	Lighting lighting;
	Background background;
	/* Percentages of the default turning speed for dragging and of the default flying speed */
	int mouse_speed, fly_speed;
} ViewOptions;

/* The names the settings file and the actions use */
extern const char *const LIGHTING_NAMES[LIGHTING_COUNT];
extern const char *const BACKGROUND_NAMES[BACKGROUND_COUNT];

/* Called after any view option changed, so every window can follow */
typedef void (*ViewOptionsChanged)(gpointer data);

ViewOptions *get_view_options(void);
void save_view_options(void);
/* Changes one of the options' switches through its action, so every window follows and the choice is kept */
void set_view_switch(const gboolean *option, gboolean is_on);
/* Puts the view switches and choices on the application as actions, such as app.grid and app.lighting, so every
 * window shows the same state, with app.next-lighting and app.next-background stepping through the choices */
void add_view_actions(GtkApplication *application, ViewOptionsChanged changed, gpointer data);
