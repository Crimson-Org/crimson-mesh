#pragma once

#include <epoxy/gl.h>
#include <glib.h>

#define ATTRIBUTE_POSITION 0
#define ATTRIBUTE_NORMAL 1
#define ATTRIBUTE_UV 2
#define ATTRIBUTE_COLOUR 3
#define ATTRIBUTE_JOINTS 4
#define ATTRIBUTE_WEIGHTS 5

/* The parts of a shader program the renderer sets each frame */
typedef struct {
	GLuint program;
	GLint model, view, projection, normal_matrix, is_skinned, joint_base, joints, base_colour, base_texture;
	GLint has_texture, eye, light_directions, light_colours, sky, ground, is_lit, is_wire, wire_colour, shine;
} SurfaceShader;

typedef struct {
	GLuint program;
	GLint view_projection, point_size, tint, is_point, fade_centre, fade_radii, fade_start;
} LineShader;

typedef struct {
	GLuint program;
	GLint top, bottom, vignette;
} BackgroundShader;

typedef struct {
	GLuint program;
	GLint image;
} CopyShader;

typedef struct {
	SurfaceShader surface;
	LineShader lines;
	BackgroundShader background;
	CopyShader copy;
} Shaders;

/* Compiles every shader while the drawing area's context is current, for desktop OpenGL or OpenGL ES */
gboolean create_shaders(Shaders *shaders, gboolean is_es, GError **error);
void free_shaders(Shaders *shaders);
