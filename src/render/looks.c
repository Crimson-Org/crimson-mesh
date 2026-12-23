#include "render/looks.h"

/* The light on any surface adds up to about three quarters of full white, so every side of a plain white model keeps a
 * shade of its own, and a strong first lamp over a weak sky keeps those shades far apart */
const LightingPreset LIGHTING_PRESETS[LIGHTING_COUNT] = {
	[LIGHTING_STUDIO] = {
		{{-0.25f, -0.75f, -0.6f}, {0.7f, -0.3f, -0.4f}, {0.2f, -0.4f, 0.9f}},
		{{0.59f, 0.575f, 0.55f}, {0.1f, 0.11f, 0.13f}, {0.3f, 0.31f, 0.34f}},
		{0.135f, 0.14f, 0.16f}, {0.05f, 0.047f, 0.045f}, FALSE,
	},
	[LIGHTING_DAYLIGHT] = {
		{{-0.25f, -0.8f, -0.55f}, {0, 0, 0}, {0, 0, 0}},
		{{0.6f, 0.57f, 0.51f}, {0, 0, 0}, {0, 0, 0}},
		{0.17f, 0.2f, 0.26f}, {0.075f, 0.068f, 0.055f}, FALSE,
	},
	[LIGHTING_HEADLIGHT] = {
		{{0, 0, 1}, {0, 0, 0}, {0, 0, 0}},
		{{0.66f, 0.66f, 0.66f}, {0, 0, 0}, {0, 0, 0}},
		{0.1f, 0.1f, 0.11f}, {0.06f, 0.06f, 0.07f}, TRUE,
	},
};

const BackgroundPreset BACKGROUND_PRESETS[BACKGROUND_COUNT] = {
	[BACKGROUND_CHARCOAL] = {{0.17f, 0.18f, 0.2f}, {0.08f, 0.085f, 0.1f}, {1, 1, 1, 0.16f}, {0.31f, 0.78f, 0.78f, 0.7f},
		0.3f},
	[BACKGROUND_MIDNIGHT] = {{0.086f, 0.137f, 0.165f}, {0.04f, 0.07f, 0.086f}, {0.31f, 0.78f, 0.78f, 0.22f},
		{0.31f, 0.78f, 0.78f, 0.75f}, 0.35f},
	[BACKGROUND_STUDIO] = {{0.55f, 0.57f, 0.6f}, {0.27f, 0.28f, 0.31f}, {1, 1, 1, 0.22f}, {0.08f, 0.1f, 0.12f, 0.7f},
		0.3f},
	[BACKGROUND_LIGHT] = {{0.96f, 0.96f, 0.97f}, {0.82f, 0.84f, 0.87f}, {0, 0, 0, 0.16f}, {0.12f, 0.43f, 0.5f, 0.75f},
		0.1f},
	[BACKGROUND_BLACK] = {{0, 0, 0}, {0, 0, 0}, {1, 1, 1, 0.14f}, {0.31f, 0.78f, 0.78f, 0.7f}, 0},
};
