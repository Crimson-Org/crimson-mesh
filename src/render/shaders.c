#include <gio/gio.h>

#include "render/looks.h"
#include "render/shaders.h"

#define SHADER_LOG_BYTES 1024

static const char *SURFACE_VERTEX =
	"layout(location = " G_STRINGIFY(ATTRIBUTE_POSITION) ") in vec3 position;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_NORMAL) ") in vec3 normal;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_UV) ") in vec2 uv;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_COLOUR) ") in vec4 colour;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_JOINTS) ") in uvec4 joint_ids;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_WEIGHTS) ") in vec4 weights;\n"
	"uniform mat4 model, view, projection;\n"
	"uniform mat3 normal_matrix;\n"
	"uniform bool is_skinned;\n"
	"uniform int joint_base;\n"
	"uniform sampler2D joints;\n"
	"out vec3 world_position, world_normal;\n"
	"out vec2 texture_uv;\n"
	"out vec4 vertex_colour;\n"
	"mat4 get_joint(uint id) {\n"
	"	int row = joint_base + int(id);\n"
	"	return mat4(texelFetch(joints, ivec2(0, row), 0), texelFetch(joints, ivec2(1, row), 0),\n"
	"		texelFetch(joints, ivec2(2, row), 0), texelFetch(joints, ivec2(3, row), 0));\n"
	"}\n"
	"void main() {\n"
	"	mat4 place = model;\n"
	"	mat3 turn = normal_matrix;\n"
	"	float total = weights.x + weights.y + weights.z + weights.w;\n"
	"	if (is_skinned && total > 0.0) {\n"
	"		place = (get_joint(joint_ids.x) * weights.x + get_joint(joint_ids.y) * weights.y\n"
	"			+ get_joint(joint_ids.z) * weights.z + get_joint(joint_ids.w) * weights.w) / total;\n"
	"		turn = transpose(inverse(mat3(place)));\n"
	"	}\n"
	"	vec4 placed = place * vec4(position, 1.0);\n"
	"	world_position = placed.xyz;\n"
	"	world_normal = turn * normal;\n"
	"	texture_uv = uv;\n"
	"	vertex_colour = colour;\n"
	"	gl_Position = projection * view * placed;\n"
	"}\n";

/* Colours are lit in linear light and turned back to sRGB, and only a material that shines gets a highlight. Every
 * surface mirrors some sky where it turns away from the eye, so a dark model stands out from a dark backdrop. */
static const char *SURFACE_FRAGMENT =
	"const int LIGHT_COUNT = " G_STRINGIFY(LIGHT_COUNT) ";\n"
	"const float CUTOUT_ALPHA = 0.1;\n"
	"const float SHININESS = 48.0;\n"
	"const float EDGE_SHARPNESS = 4.0;\n"
	"const float EDGE_STRENGTH = 0.5;\n"
	"in vec3 world_position, world_normal;\n"
	"in vec2 texture_uv;\n"
	"in vec4 vertex_colour;\n"
	"uniform vec4 base_colour, wire_colour;\n"
	"uniform sampler2D base_texture;\n"
	"uniform bool has_texture, is_lit, is_wire;\n"
	"uniform vec3 eye, sky, ground;\n"
	"uniform float shine;\n"
	"uniform vec3 light_directions[LIGHT_COUNT], light_colours[LIGHT_COUNT];\n"
	"out vec4 result;\n"
	"vec3 from_srgb(vec3 colour) {\n"
	"	return mix(colour / 12.92, pow((colour + 0.055) / 1.055, vec3(2.4)), step(0.04045, colour));\n"
	"}\n"
	"vec3 to_srgb(vec3 colour) {\n"
	"	return mix(colour * 12.92, 1.055 * pow(colour, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, colour));\n"
	"}\n"
	"void main() {\n"
	"	if (is_wire) {\n"
	"		result = wire_colour;\n"
	"		return;\n"
	"	}\n"
	"	vec3 face = cross(dFdx(world_position), dFdy(world_position));\n"
	"	vec4 colour = base_colour * vec4(from_srgb(vertex_colour.rgb), vertex_colour.a);\n"
	"	if (has_texture)\n"
	"		colour *= texture(base_texture, texture_uv);\n"
	"	if (colour.a < CUTOUT_ALPHA)\n"
	"		discard;\n"
	"	vec3 shade = colour.rgb;\n"
	"	if (is_lit) {\n"
	"		vec3 toward_eye = normalize(eye - world_position);\n"
	"		vec3 facing = gl_FrontFacing ? world_normal : -world_normal;\n"
	"		if (dot(facing, facing) == 0.0)\n"
	"			facing = faceforward(face, -toward_eye, face);\n"
	"		facing = normalize(facing);\n"
	"		vec3 light = mix(ground, sky, facing.y * 0.5 + 0.5);\n"
	"		vec3 highlight = vec3(0.0);\n"
	"		for (int index = 0; index < LIGHT_COUNT; index++) {\n"
	"			vec3 toward_light = -normalize(light_directions[index] + vec3(1e-6));\n"
	"			float lit = max(dot(facing, toward_light), 0.0);\n"
	"			light += light_colours[index] * lit;\n"
	"			vec3 halfway = normalize(toward_light + toward_eye);\n"
	"			highlight += light_colours[index] * pow(max(dot(facing, halfway), 0.0), SHININESS)\n"
	"				* sign(lit);\n"
	"		}\n"
	"		float edge = pow(1.0 - max(dot(facing, toward_eye), 0.0), EDGE_SHARPNESS) * EDGE_STRENGTH;\n"
	"		shade = shade * light + highlight * shine + sky * edge;\n"
	"	}\n"
	"	result = vec4(to_srgb(clamp(shade, 0.0, 1.0)), 1.0);\n"
	"}\n";

static const char *LINE_VERTEX =
	"layout(location = " G_STRINGIFY(ATTRIBUTE_POSITION) ") in vec3 position;\n"
	"layout(location = " G_STRINGIFY(ATTRIBUTE_COLOUR) ") in vec4 colour;\n"
	"uniform mat4 view_projection;\n"
	"uniform float point_size;\n"
	"out vec4 line_colour;\n"
	"out vec3 line_place;\n"
	"void main() {\n"
	"	line_colour = colour;\n"
	"	line_place = position;\n"
	"	gl_PointSize = point_size;\n"
	"	gl_Position = view_projection * vec4(position, 1.0);\n"
	"}\n";

/* Shapes on the ground, the grid and the shadow, fade out across the ground from a centre, over an ellipse with the
 * given radii, and other lines draw in full */
static const char *LINE_FRAGMENT =
	"in vec4 line_colour;\n"
	"in vec3 line_place;\n"
	"uniform vec4 tint;\n"
	"uniform bool is_point;\n"
	"uniform vec3 fade_centre;\n"
	"uniform vec2 fade_radii;\n"
	"uniform float fade_start;\n"
	"out vec4 result;\n"
	"void main() {\n"
	"	if (is_point && length(gl_PointCoord - vec2(0.5)) > 0.5)\n"
	"		discard;\n"
	"	float strength = 1.0;\n"
	"	if (fade_radii.x > 0.0)\n"
	"		strength -= smoothstep(fade_start, 1.0, length((line_place.xz - fade_centre.xz) / fade_radii));\n"
	"	result = line_colour * tint * vec4(1.0, 1.0, 1.0, strength);\n"
	"}\n";

/* One triangle larger than the screen, with place running from 0 to 1 across the screen, for the background and the
 * copy */
static const char *SCREEN_VERTEX =
	"out vec2 place;\n"
	"void main() {\n"
	"	vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
	"	place = corner;\n"
	"	gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

/* Copies the resolved frame into the area's own buffer, whatever format that buffer has, and always opaque, since
 * blended lines lower the frame's alpha and the window's colour would show through the lines */
static const char *COPY_FRAGMENT =
	"in vec2 place;\n"
	"uniform sampler2D image;\n"
	"out vec4 result;\n"
	"void main() {\n"
	"	result = vec4(texture(image, place).rgb, 1.0);\n"
	"}\n";

/* The colour runs from the bottom colour halfway to the top colour, so the top edge meets a dark title bar softly,
 * and the vignette darkens the sides more than the top and bottom. Noise of less than one step between colours hides
 * the bands that so slow a change would show. */
static const char *BACKGROUND_FRAGMENT =
	"const vec2 VIGNETTE_SHAPE = vec2(2.0, 1.0);\n"
	"in vec2 place;\n"
	"uniform vec3 top, bottom;\n"
	"uniform float vignette;\n"
	"out vec4 result;\n"
	"void main() {\n"
	"	vec3 colour = mix(bottom, top, clamp(place.y * 0.5, 0.0, 1.0));\n"
	"	vec2 from_centre = (place - vec2(0.5)) * VIGNETTE_SHAPE;\n"
	"	colour *= 1.0 - vignette * dot(from_centre, from_centre);\n"
	"	float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;\n"
	"	result = vec4(colour + noise / 255.0, 1.0);\n"
	"}\n";


/* The same shaders run on desktop OpenGL and on OpenGL ES, which only differ in this first line */
static const char *get_shader_header(gboolean is_es) {
	return is_es ? "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
		: "#version 330 core\n";
}


static GLuint compile_stage(GLenum stage, const char *source, gboolean is_es, GError **error) {
	GLuint shader = glCreateShader(stage);
	const char *parts[] = {get_shader_header(is_es), source};
	glShaderSource(shader, G_N_ELEMENTS(parts), parts, NULL);
	glCompileShader(shader);
	GLint is_compiled = 0;
	glGetShaderiv(shader, GL_COMPILE_STATUS, &is_compiled);
	if (is_compiled)
		return shader;
	char log[SHADER_LOG_BYTES] = "";
	glGetShaderInfoLog(shader, sizeof(log), NULL, log);
	g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "A shader did not compile: %s", log);
	glDeleteShader(shader);
	return 0;
}


static GLuint link_program(const char *vertex_source, const char *fragment_source, gboolean is_es, GError **error) {
	GLuint vertex = compile_stage(GL_VERTEX_SHADER, vertex_source, is_es, error);
	if (!vertex)
		return 0;
	GLuint fragment = compile_stage(GL_FRAGMENT_SHADER, fragment_source, is_es, error);
	if (!fragment) {
		glDeleteShader(vertex);
		return 0;
	}
	GLuint program = glCreateProgram();
	glAttachShader(program, vertex);
	glAttachShader(program, fragment);
	glLinkProgram(program);
	glDeleteShader(vertex);
	glDeleteShader(fragment);
	GLint is_linked = 0;
	glGetProgramiv(program, GL_LINK_STATUS, &is_linked);
	if (is_linked)
		return program;
	char log[SHADER_LOG_BYTES] = "";
	glGetProgramInfoLog(program, sizeof(log), NULL, log);
	g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "A shader did not link: %s", log);
	glDeleteProgram(program);
	return 0;
}


gboolean create_shaders(Shaders *shaders, gboolean is_es, GError **error) {
	SurfaceShader *surface = &shaders->surface;
	surface->program = link_program(SURFACE_VERTEX, SURFACE_FRAGMENT, is_es, error);
	shaders->lines.program = surface->program ? link_program(LINE_VERTEX, LINE_FRAGMENT, is_es, error) : 0;
	shaders->background.program = shaders->lines.program ? link_program(SCREEN_VERTEX, BACKGROUND_FRAGMENT,
		is_es, error) : 0;
	shaders->copy.program = shaders->background.program ? link_program(SCREEN_VERTEX, COPY_FRAGMENT, is_es, error)
		: 0;
	if (!shaders->copy.program)
		return FALSE;
	GLuint program = surface->program;
	surface->model = glGetUniformLocation(program, "model");
	surface->view = glGetUniformLocation(program, "view");
	surface->projection = glGetUniformLocation(program, "projection");
	surface->normal_matrix = glGetUniformLocation(program, "normal_matrix");
	surface->is_skinned = glGetUniformLocation(program, "is_skinned");
	surface->joint_base = glGetUniformLocation(program, "joint_base");
	surface->joints = glGetUniformLocation(program, "joints");
	surface->base_colour = glGetUniformLocation(program, "base_colour");
	surface->base_texture = glGetUniformLocation(program, "base_texture");
	surface->has_texture = glGetUniformLocation(program, "has_texture");
	surface->eye = glGetUniformLocation(program, "eye");
	surface->light_directions = glGetUniformLocation(program, "light_directions");
	surface->light_colours = glGetUniformLocation(program, "light_colours");
	surface->sky = glGetUniformLocation(program, "sky");
	surface->ground = glGetUniformLocation(program, "ground");
	surface->is_lit = glGetUniformLocation(program, "is_lit");
	surface->is_wire = glGetUniformLocation(program, "is_wire");
	surface->wire_colour = glGetUniformLocation(program, "wire_colour");
	surface->shine = glGetUniformLocation(program, "shine");
	shaders->lines.view_projection = glGetUniformLocation(shaders->lines.program, "view_projection");
	shaders->lines.point_size = glGetUniformLocation(shaders->lines.program, "point_size");
	shaders->lines.tint = glGetUniformLocation(shaders->lines.program, "tint");
	shaders->lines.is_point = glGetUniformLocation(shaders->lines.program, "is_point");
	shaders->lines.fade_centre = glGetUniformLocation(shaders->lines.program, "fade_centre");
	shaders->lines.fade_radii = glGetUniformLocation(shaders->lines.program, "fade_radii");
	shaders->lines.fade_start = glGetUniformLocation(shaders->lines.program, "fade_start");
	shaders->background.top = glGetUniformLocation(shaders->background.program, "top");
	shaders->background.bottom = glGetUniformLocation(shaders->background.program, "bottom");
	shaders->background.vignette = glGetUniformLocation(shaders->background.program, "vignette");
	shaders->copy.image = glGetUniformLocation(shaders->copy.program, "image");
	return TRUE;
}


void free_shaders(Shaders *shaders) {
	glDeleteProgram(shaders->surface.program);
	glDeleteProgram(shaders->lines.program);
	glDeleteProgram(shaders->background.program);
	glDeleteProgram(shaders->copy.program);
}
