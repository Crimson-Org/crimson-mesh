#include <epoxy/gl.h>
#include <gio/gio.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#include "render/looks.h"
#include "render/renderer.h"
#include "render/shaders.h"

#define SAMPLES 4
/* Each upload step stops after this long, so a model of many meshes and textures spreads over several frames, while
 * one mesh or texture still goes up whole */
#define UPLOAD_BUDGET_MICROSECONDS 6000
#define ANISOTROPY 8.0f
#define JOINT_POINT_SIZE 7.0f
#define JOINT_RIM_SIZE 10.0f
#define TEXTURE_UNIT_BASE 0
#define TEXTURE_UNIT_JOINTS 1
/* Ten grid steps are a whole power of ten, and every fifth line is strong and the rest faint */
#define GRID_SCALE_BASE 10
#define MAJOR_GRID_EVERY 5
#define MINOR_GRID_STRENGTH 0.45f
/* The grid fades out around the model, from this share of the grid's reach out to the grid's edge, so the grid
 * ends softly and the horizon and the view's edges stay clear, and the reach is a few model sizes but never under a
 * few grid steps */
#define GRID_FADE_START 0.3f
#define GRID_FADE_MODEL_SIZES 2.5f
#define GRID_FADE_LEAST_STEPS 4
/* A soft shadow on the ground under the model, darkest in the middle and wide enough to show around a flat bottom */
#define SHADOW_SPREAD 1.9f
#define SHADOW_CORNERS 6
/* Each grid step draws a line across each axis, two ends apiece */
#define GRID_LINE_ENDS 4
/* Joint matrices travel as a float texture, one texel per matrix column */
#define JOINT_TEXELS MATRIX_ORDER

/* One mesh's buffers on the graphics card */
typedef struct {
	GLuint array, edge_array, vertices, indices, edges;
	gboolean is_uploaded;
} MeshBuffers;

/* A line or point with its own colour, for the grid and the skeleton */
typedef struct {
	float position[POINT_COMPONENTS];
	float colour[COLOUR_CHANNELS];
} LineVertex;

struct Renderer {
	Shaders shaders;
	gboolean is_es;
	GLuint empty_array;
	/* The ground holds the grid's lines and then the shadow's two triangles */
	GLuint grid_array, grid_buffer;
	int grid_count;
	/* Where the ground is under the model, how far the grid reaches before fading out and the shadow's size */
	Vector3 ground_centre;
	float grid_fade_radius, shadow_radius_x, shadow_radius_z;
	GLuint skeleton_array, skeleton_buffer;
	GLuint joint_texture;
	/* Rows the joint texture holds now, and the largest texture side the card takes */
	GLint joint_rows, maximum_texture_size;
	/* Drawn with several samples a pixel, then resolved into a plain texture that is copied to the area */
	GLuint frame_buffer, colour_buffer, depth_buffer, resolve_buffer, resolve_texture;
	int frame_width, frame_height;
	float anisotropy;
	const Model *model;
	MeshBuffers *meshes;
	GLuint *textures;
	guint uploaded_meshes, uploaded_textures;
};

static const float SHADOW_TINT[4] = {0, 0, 0, 0.42f};
/* Magenta shows up on nearly any model, and the dark rim keeps joints visible on light ones */
static const float SKELETON_COLOUR[4] = {1, 0.42f, 0.84f, 1};
static const float JOINT_RIM[4] = {0.05f, 0.02f, 0.04f, 0.85f};
static const float NO_TINT[4] = {1, 1, 1, 1};

static void describe_line_vertices(GLuint array, GLuint buffer) {
	glBindVertexArray(array);
	glBindBuffer(GL_ARRAY_BUFFER, buffer);
	glEnableVertexAttribArray(ATTRIBUTE_POSITION);
	glVertexAttribPointer(ATTRIBUTE_POSITION, POINT_COMPONENTS, GL_FLOAT, GL_FALSE, sizeof(LineVertex),
		(void *)offsetof(LineVertex, position));
	glEnableVertexAttribArray(ATTRIBUTE_COLOUR);
	glVertexAttribPointer(ATTRIBUTE_COLOUR, COLOUR_CHANNELS, GL_FLOAT, GL_FALSE, sizeof(LineVertex),
		(void *)offsetof(LineVertex, colour));
	glBindVertexArray(0);
}


Renderer *create_renderer(gboolean is_es, GError **error) {
	Renderer *renderer = g_new0(Renderer, 1);
	renderer->is_es = is_es;
	if (!create_shaders(&renderer->shaders, is_es, error)) {
		free_renderer(renderer);
		return NULL;
	}
	glGenVertexArrays(1, &renderer->empty_array);
	glGenVertexArrays(1, &renderer->grid_array);
	glGenBuffers(1, &renderer->grid_buffer);
	describe_line_vertices(renderer->grid_array, renderer->grid_buffer);
	glGenVertexArrays(1, &renderer->skeleton_array);
	glGenBuffers(1, &renderer->skeleton_buffer);
	describe_line_vertices(renderer->skeleton_array, renderer->skeleton_buffer);
	/* Joint matrices are rows of 4 float pixels, which OpenGL and OpenGL ES 3 both fetch unfiltered */
	glGenTextures(1, &renderer->joint_texture);
	glBindTexture(GL_TEXTURE_2D, renderer->joint_texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	if (epoxy_has_gl_extension("GL_EXT_texture_filter_anisotropic"))
		renderer->anisotropy = ANISOTROPY;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &renderer->maximum_texture_size);
	return renderer;
}


static void release_model(Renderer *renderer) {
	for (guint index = 0; renderer->model && index < renderer->model->meshes->len; index++) {
		MeshBuffers *buffers = &renderer->meshes[index];
		if (!buffers->is_uploaded)
			continue;
		glDeleteVertexArrays(1, &buffers->array);
		glDeleteVertexArrays(1, &buffers->edge_array);
		glDeleteBuffers(1, &buffers->vertices);
		glDeleteBuffers(1, &buffers->indices);
		glDeleteBuffers(1, &buffers->edges);
	}
	if (renderer->uploaded_textures)
		glDeleteTextures((GLsizei)renderer->uploaded_textures, renderer->textures);
	g_clear_pointer(&renderer->meshes, g_free);
	g_clear_pointer(&renderer->textures, g_free);
	renderer->uploaded_meshes = renderer->uploaded_textures = 0;
	renderer->model = NULL;
}


static void release_frame_buffer(Renderer *renderer) {
	if (!renderer->frame_buffer)
		return;
	glDeleteFramebuffers(1, &renderer->frame_buffer);
	glDeleteRenderbuffers(1, &renderer->colour_buffer);
	glDeleteRenderbuffers(1, &renderer->depth_buffer);
	glDeleteFramebuffers(1, &renderer->resolve_buffer);
	glDeleteTextures(1, &renderer->resolve_texture);
	renderer->frame_buffer = renderer->colour_buffer = renderer->depth_buffer = 0;
	renderer->resolve_buffer = renderer->resolve_texture = 0;
}


void free_renderer(Renderer *renderer) {
	release_model(renderer);
	release_frame_buffer(renderer);
	free_shaders(&renderer->shaders);
	glDeleteVertexArrays(1, &renderer->empty_array);
	glDeleteVertexArrays(1, &renderer->grid_array);
	glDeleteBuffers(1, &renderer->grid_buffer);
	glDeleteVertexArrays(1, &renderer->skeleton_array);
	glDeleteBuffers(1, &renderer->skeleton_buffer);
	glDeleteTextures(1, &renderer->joint_texture);
	g_free(renderer);
}


/* Two triangles under the model, wide enough for the shadow's fade to reach nothing at their edges */
static void add_shadow(Renderer *renderer, GArray *vertices, Vector3 centre) {
	float x = renderer->shadow_radius_x, z = renderer->shadow_radius_z;
	LineVertex corners[SHADOW_CORNERS] = {
		{{centre.x - x, centre.y, centre.z - z}, {1, 1, 1, 1}}, {{centre.x + x, centre.y, centre.z - z}, {1, 1, 1, 1}},
		{{centre.x + x, centre.y, centre.z + z}, {1, 1, 1, 1}}, {{centre.x - x, centre.y, centre.z - z}, {1, 1, 1, 1}},
		{{centre.x + x, centre.y, centre.z + z}, {1, 1, 1, 1}}, {{centre.x - x, centre.y, centre.z + z}, {1, 1, 1, 1}},
	};
	g_array_append_vals(vertices, corners, SHADOW_CORNERS);
}


/* Steps a tenth of the power of ten above the model's largest side, so a tall model stands on as wide a grid as a long
 * one, as far as the grid shows, then the shadow */
static void build_ground(Renderer *renderer, const Model *model) {
	Vector3 size = subtract_vectors(model->maximum, model->minimum);
	float largest = fmaxf(fmaxf(fmaxf(size.x, size.y), size.z), SMALLEST_SIZE);
	float step = powf(GRID_SCALE_BASE, ceilf(log10f(largest)) - 1);
	float centre_x = roundf((model->minimum.x + model->maximum.x) / 2 / step) * step;
	float centre_z = roundf((model->minimum.z + model->maximum.z) / 2 / step) * step;
	float ground = model->minimum.y;
	Vector3 middle = scale_vector(add_vectors(model->minimum, model->maximum), 0.5f);
	renderer->ground_centre = make_vector(middle.x, ground, middle.z);
	float reach = get_vector_length(size) * GRID_FADE_MODEL_SIZES;
	renderer->grid_fade_radius = fmaxf(reach, step * GRID_FADE_LEAST_STEPS);
	int lines = (int)ceilf(renderer->grid_fade_radius / step);
	float extent = (float)lines * step;
	renderer->shadow_radius_x = fmaxf(size.x / 2 * SHADOW_SPREAD, SMALLEST_SIZE);
	renderer->shadow_radius_z = fmaxf(size.z / 2 * SHADOW_SPREAD, SMALLEST_SIZE);
	GArray *vertices = g_array_new(FALSE, FALSE, sizeof(LineVertex));
	for (int line = -lines; line <= lines; line++) {
		float strength = line % MAJOR_GRID_EVERY == 0 ? 1.0f : MINOR_GRID_STRENGTH;
		float offset = (float)line * step;
		LineVertex ends[GRID_LINE_ENDS] = {
			{{centre_x + offset, ground, centre_z - extent}, {1, 1, 1, strength}},
			{{centre_x + offset, ground, centre_z + extent}, {1, 1, 1, strength}},
			{{centre_x - extent, ground, centre_z + offset}, {1, 1, 1, strength}},
			{{centre_x + extent, ground, centre_z + offset}, {1, 1, 1, strength}},
		};
		g_array_append_vals(vertices, ends, GRID_LINE_ENDS);
	}
	renderer->grid_count = (int)vertices->len;
	add_shadow(renderer, vertices, renderer->ground_centre);
	glBindBuffer(GL_ARRAY_BUFFER, renderer->grid_buffer);
	glBufferData(GL_ARRAY_BUFFER, vertices->len * sizeof(LineVertex), vertices->data, GL_STATIC_DRAW);
	g_array_unref(vertices);
}


void set_renderer_model(Renderer *renderer, const Model *model) {
	release_model(renderer);
	renderer->model = model;
	renderer->grid_count = 0;
	if (!model)
		return;
	renderer->meshes = g_new0(MeshBuffers, model->meshes->len);
	renderer->textures = g_new0(GLuint, MAX(model->textures->len, 1));
	build_ground(renderer, model);
}


static void describe_mesh_vertices(GLuint vertices) {
	glBindBuffer(GL_ARRAY_BUFFER, vertices);
	GLsizei stride = sizeof(ModelVertex);
	glEnableVertexAttribArray(ATTRIBUTE_POSITION);
	glVertexAttribPointer(ATTRIBUTE_POSITION, POINT_COMPONENTS, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(ModelVertex, position));
	glEnableVertexAttribArray(ATTRIBUTE_NORMAL);
	glVertexAttribPointer(ATTRIBUTE_NORMAL, POINT_COMPONENTS, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(ModelVertex, normal));
	glEnableVertexAttribArray(ATTRIBUTE_UV);
	glVertexAttribPointer(ATTRIBUTE_UV, TEXTURE_COORDINATES, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(ModelVertex, uv));
	glEnableVertexAttribArray(ATTRIBUTE_COLOUR);
	glVertexAttribPointer(ATTRIBUTE_COLOUR, COLOUR_CHANNELS, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(ModelVertex, colour));
	glEnableVertexAttribArray(ATTRIBUTE_JOINTS);
	glVertexAttribIPointer(ATTRIBUTE_JOINTS, JOINTS_PER_VERTEX, GL_UNSIGNED_SHORT, stride,
		(void *)offsetof(ModelVertex, joints));
	glEnableVertexAttribArray(ATTRIBUTE_WEIGHTS);
	glVertexAttribPointer(ATTRIBUTE_WEIGHTS, JOINTS_PER_VERTEX, GL_FLOAT, GL_FALSE, stride,
		(void *)offsetof(ModelVertex, weights));
}


/* The triangles and the wireframe edges share one vertex buffer, each with its own index list */
static void upload_mesh(MeshBuffers *buffers, const ModelMesh *mesh) {
	glGenVertexArrays(1, &buffers->array);
	glGenVertexArrays(1, &buffers->edge_array);
	glGenBuffers(1, &buffers->vertices);
	glGenBuffers(1, &buffers->indices);
	glGenBuffers(1, &buffers->edges);
	glBindBuffer(GL_ARRAY_BUFFER, buffers->vertices);
	glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(mesh->vertex_count * sizeof(ModelVertex)), mesh->vertices,
		GL_STATIC_DRAW);
	glBindVertexArray(buffers->array);
	describe_mesh_vertices(buffers->vertices);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers->indices);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh->index_count * sizeof(uint32_t)), mesh->indices,
		GL_STATIC_DRAW);
	glBindVertexArray(buffers->edge_array);
	describe_mesh_vertices(buffers->vertices);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers->edges);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(mesh->edge_count * sizeof(uint32_t)), mesh->edges,
		GL_STATIC_DRAW);
	glBindVertexArray(0);
	buffers->is_uploaded = TRUE;
}


/* Textures hold colours, so the card reads them as sRGB and the shader lights them in linear light, while one
 * larger than the card takes shows as plain white rather than failing without a word */
static GLuint upload_texture(const Renderer *renderer, const ModelTexture *texture) {
	static const guint8 WHITE[] = {G_MAXUINT8, G_MAXUINT8, G_MAXUINT8, G_MAXUINT8};
	gboolean fits = texture->width <= renderer->maximum_texture_size && texture->height <= renderer->maximum_texture_size;
	if (!fits)
		g_message("A %dx%d texture is larger than the graphics card takes", texture->width, texture->height);
	GLuint name;
	glGenTextures(1, &name);
	glBindTexture(GL_TEXTURE_2D, name);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, fits ? texture->width : 1, fits ? texture->height : 1, 0, GL_RGBA,
		GL_UNSIGNED_BYTE, fits ? g_bytes_get_data(texture->pixels, NULL) : WHITE);
	glGenerateMipmap(GL_TEXTURE_2D);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	if (renderer->anisotropy > 0)
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, renderer->anisotropy);
	return name;
}


/* Meshes go first so the geometry appears at once, and the textures follow to paint it */
gboolean upload_renderer_step(Renderer *renderer) {
	const Model *model = renderer->model;
	if (!model)
		return FALSE;
	gint64 deadline = g_get_monotonic_time() + UPLOAD_BUDGET_MICROSECONDS;
	while (renderer->uploaded_meshes < model->meshes->len && g_get_monotonic_time() < deadline) {
		guint index = renderer->uploaded_meshes++;
		upload_mesh(&renderer->meshes[index], &g_array_index(model->meshes, ModelMesh, index));
	}
	while (renderer->uploaded_meshes == model->meshes->len && renderer->uploaded_textures < model->textures->len
		&& g_get_monotonic_time() < deadline) {
		guint index = renderer->uploaded_textures;
		renderer->textures[index] = upload_texture(renderer, &g_array_index(model->textures, ModelTexture, index));
		renderer->uploaded_textures++;
	}
	return renderer->uploaded_meshes < model->meshes->len || renderer->uploaded_textures < model->textures->len;
}


/* The frame is drawn with several samples a pixel for smooth edges */
static void prepare_frame_buffer(Renderer *renderer, int width, int height) {
	if (renderer->frame_buffer && renderer->frame_width == width && renderer->frame_height == height)
		return;
	release_frame_buffer(renderer);
	glGenFramebuffers(1, &renderer->frame_buffer);
	glGenRenderbuffers(1, &renderer->colour_buffer);
	glGenRenderbuffers(1, &renderer->depth_buffer);
	glBindRenderbuffer(GL_RENDERBUFFER, renderer->colour_buffer);
	glRenderbufferStorageMultisample(GL_RENDERBUFFER, SAMPLES, GL_RGBA8, width, height);
	glBindRenderbuffer(GL_RENDERBUFFER, renderer->depth_buffer);
	glRenderbufferStorageMultisample(GL_RENDERBUFFER, SAMPLES, GL_DEPTH_COMPONENT24, width, height);
	glBindFramebuffer(GL_FRAMEBUFFER, renderer->frame_buffer);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, renderer->colour_buffer);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, renderer->depth_buffer);
	glGenTextures(1, &renderer->resolve_texture);
	glBindTexture(GL_TEXTURE_2D, renderer->resolve_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glGenFramebuffers(1, &renderer->resolve_buffer);
	glBindFramebuffer(GL_FRAMEBUFFER, renderer->resolve_buffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, renderer->resolve_texture, 0);
	renderer->frame_width = width;
	renderer->frame_height = height;
}


static void draw_background(Renderer *renderer, const BackgroundPreset *preset) {
	glDisable(GL_DEPTH_TEST);
	glUseProgram(renderer->shaders.background.program);
	glUniform3fv(renderer->shaders.background.top, 1, preset->top);
	glUniform3fv(renderer->shaders.background.bottom, 1, preset->bottom);
	glUniform1f(renderer->shaders.background.vignette, preset->vignette);
	glBindVertexArray(renderer->empty_array);
	glDrawArrays(GL_TRIANGLES, 0, TRIANGLE_CORNERS);
}


static void set_lighting(const Renderer *renderer, const RenderFrame *frame) {
	const SurfaceShader *surface = &renderer->shaders.surface;
	const LightingPreset *preset = &LIGHTING_PRESETS[frame->options->lighting];
	float directions[LIGHT_COUNT][POINT_COMPONENTS];
	memcpy(directions, preset->directions, sizeof(directions));
	if (preset->is_view_relative) {
		directions[0][0] = frame->forward.x;
		directions[0][1] = frame->forward.y;
		directions[0][2] = frame->forward.z;
	}
	glUniform3fv(surface->light_directions, LIGHT_COUNT, &directions[0][0]);
	glUniform3fv(surface->light_colours, LIGHT_COUNT, &preset->colours[0][0]);
	glUniform3fv(surface->sky, 1, preset->sky);
	glUniform3fv(surface->ground, 1, preset->ground);
	glUniform1i(surface->is_lit, frame->options->shows_shading);
	glUniform3f(surface->eye, frame->eye.x, frame->eye.y, frame->eye.z);
}


/* Each joint is one row, so the texture is made once for the model and only its values change each frame */
static void upload_joints(Renderer *renderer, const RenderFrame *frame) {
	guint count = renderer->model->joints->len;
	Matrix4 identity = get_identity_matrix();
	GLint rows = (GLint)MAX(count, 1);
	const float *values = count ? frame->joints->values : identity.values;
	glActiveTexture(GL_TEXTURE0 + TEXTURE_UNIT_JOINTS);
	glBindTexture(GL_TEXTURE_2D, renderer->joint_texture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, sizeof(float));
	if (rows > renderer->maximum_texture_size)
		return;
	if (rows != renderer->joint_rows) {
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, JOINT_TEXELS, rows, 0, GL_RGBA, GL_FLOAT, values);
		renderer->joint_rows = rows;
		return;
	}
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, JOINT_TEXELS, rows, GL_RGBA, GL_FLOAT, values);
}


/* A rig with more joints than the joint texture can hold is drawn in its resting pose */
static gboolean can_skin(const Renderer *renderer) {
	return (GLint)renderer->model->joints->len <= renderer->maximum_texture_size;
}


static void draw_mesh(const Renderer *renderer, const RenderFrame *frame, guint mesh_index, const Matrix4 *place,
	gboolean is_wire) {
	const SurfaceShader *surface = &renderer->shaders.surface;
	const ModelMesh *mesh = &g_array_index(renderer->model->meshes, ModelMesh, mesh_index);
	if (mesh_index >= renderer->uploaded_meshes || mesh->index_count == 0)
		return;
	const ModelMaterial *material = &g_array_index(renderer->model->materials, ModelMaterial, mesh->material);
	gboolean has_texture = frame->options->shows_textures && material->texture >= 0
		&& (guint)material->texture < renderer->uploaded_textures;
	Matrix4 identity = get_identity_matrix();
	gboolean is_skinned = mesh->is_skinned && can_skin(renderer);
	const Matrix4 *model = is_skinned ? &identity : place;
	float normal[NORMAL_MATRIX_VALUES];
	get_normal_matrix(model, normal);
	glUniformMatrix4fv(surface->model, 1, GL_FALSE, model->values);
	glUniformMatrix3fv(surface->normal_matrix, 1, GL_FALSE, normal);
	glUniform1i(surface->is_skinned, is_skinned);
	glUniform1i(surface->joint_base, (GLint)mesh->joint_base);
	glUniform4fv(surface->base_colour, 1, material->colour);
	glUniform1f(surface->shine, material->shine);
	glUniform1i(surface->has_texture, has_texture);
	glUniform1i(surface->is_wire, is_wire);
	if (has_texture) {
		glActiveTexture(GL_TEXTURE0 + TEXTURE_UNIT_BASE);
		glBindTexture(GL_TEXTURE_2D, renderer->textures[material->texture]);
	}
	if (is_wire) {
		glBindVertexArray(renderer->meshes[mesh_index].edge_array);
		glDrawElements(GL_LINES, (GLsizei)mesh->edge_count, GL_UNSIGNED_INT, NULL);
	} else {
		glBindVertexArray(renderer->meshes[mesh_index].array);
		glDrawElements(GL_TRIANGLES, (GLsizei)mesh->index_count, GL_UNSIGNED_INT, NULL);
	}
}


static void draw_model(Renderer *renderer, const RenderFrame *frame, gboolean is_wire) {
	const Model *model = renderer->model;
	for (guint index = 0; index < model->nodes->len; index++) {
		const ModelNode *node = &g_array_index(model->nodes, ModelNode, index);
		for (guint mesh = 0; mesh < node->mesh_count; mesh++)
			if (node->meshes[mesh] < model->meshes->len)
				draw_mesh(renderer, frame, node->meshes[mesh], &frame->globals[index], is_wire);
	}
}


static void draw_surfaces(Renderer *renderer, const RenderFrame *frame) {
	const SurfaceShader *surface = &renderer->shaders.surface;
	glUseProgram(surface->program);
	glUniformMatrix4fv(surface->view, 1, GL_FALSE, frame->view.values);
	glUniformMatrix4fv(surface->projection, 1, GL_FALSE, frame->projection.values);
	glUniform1i(surface->base_texture, TEXTURE_UNIT_BASE);
	glUniform1i(surface->joints, TEXTURE_UNIT_JOINTS);
	set_lighting(renderer, frame);
	upload_joints(renderer, frame);
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glDepthMask(GL_TRUE);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	/* The filled surface is drawn a little behind its own wireframe, so the lines show in full */
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(1, 1);
	draw_model(renderer, frame, FALSE);
	glDisable(GL_POLYGON_OFFSET_FILL);
	if (!frame->options->shows_wireframe)
		return;
	glUniform4fv(surface->wire_colour, 1, BACKGROUND_PRESETS[frame->options->background].wire);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glDepthMask(GL_FALSE);
	draw_model(renderer, frame, TRUE);
	glDepthMask(GL_TRUE);
}


static void use_line_shader(const Renderer *renderer, const RenderFrame *frame, float point_size, const float *tint) {
	Matrix4 view_projection = multiply_matrices(&frame->projection, &frame->view);
	glUseProgram(renderer->shaders.lines.program);
	glUniformMatrix4fv(renderer->shaders.lines.view_projection, 1, GL_FALSE, view_projection.values);
	glUniform1f(renderer->shaders.lines.point_size, point_size);
	glUniform4fv(renderer->shaders.lines.tint, 1, tint);
	glUniform1i(renderer->shaders.lines.is_point, FALSE);
	glUniform2f(renderer->shaders.lines.fade_radii, 0, 0);
}


static void fade_on_ground(const Renderer *renderer, float radius_x, float radius_z, float start) {
	Vector3 centre = renderer->ground_centre;
	glUniform3f(renderer->shaders.lines.fade_centre, centre.x, centre.y, centre.z);
	glUniform2f(renderer->shaders.lines.fade_radii, radius_x, radius_z);
	glUniform1f(renderer->shaders.lines.fade_start, start);
}


/* The shadow lies on the ground with the grid, under the model and seen only from above */
static void draw_shadow(Renderer *renderer, const RenderFrame *frame) {
	gboolean is_wanted = frame->options->shows_grid && renderer->model->triangle_count > 0;
	if (!is_wanted || renderer->grid_count == 0 || frame->eye.y <= renderer->ground_centre.y)
		return;
	use_line_shader(renderer, frame, 1, SHADOW_TINT);
	fade_on_ground(renderer, renderer->shadow_radius_x, renderer->shadow_radius_z, 0);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindVertexArray(renderer->grid_array);
	glDrawArrays(GL_TRIANGLES, renderer->grid_count, SHADOW_CORNERS);
	glDepthMask(GL_TRUE);
}


static void draw_grid(Renderer *renderer, const RenderFrame *frame) {
	if (!frame->options->shows_grid || renderer->grid_count == 0)
		return;
	use_line_shader(renderer, frame, 1, BACKGROUND_PRESETS[frame->options->background].grid);
	fade_on_ground(renderer, renderer->grid_fade_radius, renderer->grid_fade_radius, GRID_FADE_START);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glBindVertexArray(renderer->grid_array);
	glDrawArrays(GL_LINES, 0, renderer->grid_count);
	glDepthMask(GL_TRUE);
}


static gboolean is_bone(const Model *model, int node) {
	return g_array_index(model->nodes, ModelNode, node).is_bone;
}


/* Bones run from each bone to the nearest bone above it, drawn over the model so they always show,
 * and a file with no triangles always shows them since it has no geometry */
static void draw_skeleton(Renderer *renderer, const RenderFrame *frame) {
	const Model *model = renderer->model;
	gboolean is_wanted = frame->options->shows_skeleton || model->triangle_count == 0;
	if (!is_wanted || !model->has_skeleton)
		return;
	GArray *bones = g_array_new(FALSE, FALSE, sizeof(LineVertex));
	GArray *points = g_array_new(FALSE, FALSE, sizeof(LineVertex));
	for (guint index = 0; index < model->nodes->len; index++) {
		if (!is_bone(model, (int)index))
			continue;
		Vector3 here = get_matrix_position(&frame->globals[index]);
		LineVertex point = {{here.x, here.y, here.z}, {SKELETON_COLOUR[0], SKELETON_COLOUR[1], SKELETON_COLOUR[2], 1}};
		g_array_append_val(points, point);
		int parent = g_array_index(model->nodes, ModelNode, index).parent;
		while (parent >= 0 && !is_bone(model, parent))
			parent = g_array_index(model->nodes, ModelNode, parent).parent;
		if (parent < 0)
			continue;
		Vector3 above = get_matrix_position(&frame->globals[parent]);
		LineVertex top = {{above.x, above.y, above.z}, {SKELETON_COLOUR[0], SKELETON_COLOUR[1], SKELETON_COLOUR[2], 1}};
		g_array_append_val(bones, top);
		g_array_append_val(bones, point);
	}
	use_line_shader(renderer, frame, JOINT_POINT_SIZE, NO_TINT);
	glDisable(GL_DEPTH_TEST);
	/* OpenGL ES always takes the point size from the shader, desktop OpenGL only once enabled */
	if (!renderer->is_es)
		glEnable(GL_PROGRAM_POINT_SIZE);
	glBindVertexArray(renderer->skeleton_array);
	glBindBuffer(GL_ARRAY_BUFFER, renderer->skeleton_buffer);
	glBufferData(GL_ARRAY_BUFFER, bones->len * (GLsizeiptr)sizeof(LineVertex), bones->data, GL_STREAM_DRAW);
	glDrawArrays(GL_LINES, 0, (GLsizei)bones->len);
	glBufferData(GL_ARRAY_BUFFER, points->len * (GLsizeiptr)sizeof(LineVertex), points->data, GL_STREAM_DRAW);
	glUniform1i(renderer->shaders.lines.is_point, TRUE);
	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glUniform1f(renderer->shaders.lines.point_size, JOINT_RIM_SIZE);
	glUniform4fv(renderer->shaders.lines.tint, 1, JOINT_RIM);
	glDrawArrays(GL_POINTS, 0, (GLsizei)points->len);
	glUniform1f(renderer->shaders.lines.point_size, JOINT_POINT_SIZE);
	glUniform4fv(renderer->shaders.lines.tint, 1, NO_TINT);
	glDrawArrays(GL_POINTS, 0, (GLsizei)points->len);
	if (!renderer->is_es)
		glDisable(GL_PROGRAM_POINT_SIZE);
	g_array_unref(bones);
	g_array_unref(points);
}


void draw_renderer(Renderer *renderer, const RenderFrame *frame) {
	GLint target = 0;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
	prepare_frame_buffer(renderer, frame->width, frame->height);
	glBindFramebuffer(GL_FRAMEBUFFER, renderer->frame_buffer);
	glViewport(0, 0, frame->width, frame->height);
	glClear(GL_DEPTH_BUFFER_BIT);
	draw_background(renderer, &BACKGROUND_PRESETS[frame->options->background]);
	if (renderer->model) {
		draw_shadow(renderer, frame);
		draw_surfaces(renderer, frame);
		draw_grid(renderer, frame);
		draw_skeleton(renderer, frame);
	}
	glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->frame_buffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->resolve_buffer);
	glBlitFramebuffer(0, 0, frame->width, frame->height, 0, 0, frame->width, frame->height, GL_COLOR_BUFFER_BIT,
		GL_NEAREST);
	glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)target);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_BLEND);
	glUseProgram(renderer->shaders.copy.program);
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, renderer->resolve_texture);
	glUniform1i(renderer->shaders.copy.image, 0);
	glBindVertexArray(renderer->empty_array);
	glDrawArrays(GL_TRIANGLES, 0, TRIANGLE_CORNERS);
	glBindVertexArray(0);
}
