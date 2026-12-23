#pragma once

#include <glib.h>

#include "app/view-options.h"
#include "render/math3d.h"

#define LIGHT_COUNT 3
/* Colours without alpha, such as lights and the background */
#define RGB_CHANNELS 3

/* Light from three lamps and the sky, all in world directions except the headlight, which follows the eye */
typedef struct {
	float directions[LIGHT_COUNT][POINT_COMPONENTS];
	float colours[LIGHT_COUNT][RGB_CHANNELS];
	float sky[RGB_CHANNELS], ground[RGB_CHANNELS];
	gboolean is_view_relative;
} LightingPreset;

/* A backdrop from top to bottom, with a vignette that darkens the backdrop's sides, so the model looks softly lit */
typedef struct {
	float top[RGB_CHANNELS], bottom[RGB_CHANNELS];
	float grid[COLOUR_CHANNELS], wire[COLOUR_CHANNELS];
	float vignette;
} BackgroundPreset;

extern const LightingPreset LIGHTING_PRESETS[LIGHTING_COUNT];
extern const BackgroundPreset BACKGROUND_PRESETS[BACKGROUND_COUNT];
