#include <math.h>

#include "common/text/numbers.h"
#include "lang/en.h"
#include "model/model-info.h"

/* Dimensions show this many digits of the largest side, so a tiny model and a huge one both read well */
#define DIMENSION_DIGITS 3
#define MOST_DECIMALS 6

G_DEFINE_FINAL_TYPE(CrimsonInfoRow, crimson_info_row, G_TYPE_OBJECT)


static void crimson_info_row_finalize(GObject *object) {
	CrimsonInfoRow *row = CRIMSON_INFO_ROW(object);
	g_free(row->name);
	g_free(row->value);
	g_clear_object(&row->children);
	G_OBJECT_CLASS(crimson_info_row_parent_class)->finalize(object);
}


static void crimson_info_row_class_init(CrimsonInfoRowClass *class) {
	G_OBJECT_CLASS(class)->finalize = crimson_info_row_finalize;
}


static void crimson_info_row_init(CrimsonInfoRow *row) {
}


/* Names come from the file as they are, which some old formats write in other encodings than the interface reads */
static CrimsonInfoRow *add_line(GListStore *rows, const char *name) {
	g_autoptr(CrimsonInfoRow) row = g_object_new(CRIMSON_TYPE_INFO_ROW, NULL);
	row->name = g_utf8_make_valid(name, -1);
	g_list_store_append(rows, row);
	return row;
}


/* Takes the value */
static void add_row(GListStore *rows, const char *name, char *value) {
	add_line(rows, name)->value = value ? g_utf8_make_valid(value, -1) : NULL;
	g_free(value);
}


/* The three lengths have the same decimals, as many as the largest needs */
static void add_dimension_rows(GListStore *rows, const Model *model) {
	Vector3 size = subtract_vectors(model->maximum, model->minimum);
	float largest = fmaxf(fmaxf(fmaxf(size.x, size.y), size.z), SMALLEST_SIZE);
	int whole_digits = (int)floorf(log10f(largest)) + 1;
	int decimals = CLAMP(DIMENSION_DIGITS - whole_digits, 0, MOST_DECIMALS);
	add_row(rows, TEXT_WIDTH, g_strdup_printf(TEXT_LENGTH, decimals, size.x));
	add_row(rows, TEXT_HEIGHT, g_strdup_printf(TEXT_LENGTH, decimals, size.y));
	add_row(rows, TEXT_DEPTH, g_strdup_printf(TEXT_LENGTH, decimals, size.z));
}


static void add_model_rows(GListStore *rows, const Model *model) {
	add_dimension_rows(rows, model);
	add_row(rows, TEXT_TRIANGLES, format_count(model->triangle_count));
	add_row(rows, TEXT_VERTICES, format_count(model->vertex_count));
}


static void add_file_rows(GListStore *rows, const Model *model) {
	add_row(rows, TEXT_FILE_NAME, g_strdup(model->name));
	add_row(rows, TEXT_FILE_SIZE, g_format_size((guint64)model->file_size));
	if (model->changed) {
		g_autoptr(GDateTime) local = g_date_time_to_local(model->changed);
		add_row(rows, TEXT_CHANGED, g_date_time_format(local, TEXT_CHANGED_VALUE));
	}
	add_row(rows, TEXT_FOLDER, g_strdup(model->folder));
}


static void add_texture_rows(GListStore *rows, const Model *model) {
	for (guint index = 0; index < model->textures->len; index++) {
		const ModelTexture *texture = &g_array_index(model->textures, ModelTexture, index);
		add_row(rows, texture->name, g_strdup_printf(TEXT_TEXTURE_SIZE, texture->width, texture->height));
	}
}


/* A colour as sRGB, which every editor shows */
static int get_display_level(float linear) {
	float level = linear <= 0.0031308f ? linear * 12.92f : 1.055f * powf(linear, 1 / 2.4f) - 0.055f;
	return (int)roundf(CLAMP(level, 0, 1) * G_MAXUINT8);
}


static char *describe_material(const ModelMaterial *material) {
	if (material->texture >= 0)
		return g_strdup(material->texture_name);
	if (material->texture_name)
		return g_strdup_printf(TEXT_TEXTURE_UNREAD, material->texture_name);
	const float *colour = material->colour;
	return g_strdup_printf("#%02X%02X%02X", get_display_level(colour[0]), get_display_level(colour[1]),
		get_display_level(colour[2]));
}


static void add_material_rows(GListStore *rows, const Model *model) {
	for (guint index = 0; index < model->materials->len; index++) {
		const ModelMaterial *material = &g_array_index(model->materials, ModelMaterial, index);
		if (material->is_used)
			add_row(rows, material->name, describe_material(material));
	}
}


static void add_mesh_rows(GListStore *rows, const Model *model) {
	for (guint index = 0; index < model->meshes->len; index++) {
		const ModelMesh *mesh = &g_array_index(model->meshes, ModelMesh, index);
		guint count = mesh->index_count / TRIANGLE_CORNERS;
		g_autofree char *triangles = format_count(count);
		add_row(rows, mesh->name, count == 1 ? g_strdup(TEXT_ONE_TRIANGLE)
			: g_strdup_printf(TEXT_TRIANGLE_COUNT, triangles));
	}
}


static void add_animation_rows(GListStore *rows, const Model *model) {
	for (guint index = 0; index < model->animations->len; index++) {
		const ModelAnimation *animation = &g_array_index(model->animations, ModelAnimation, index);
		add_row(rows, animation->name, g_strdup_printf(TEXT_SECONDS, animation->duration));
	}
}


/* Each bone goes under the closest bone above it, since the file may have other parts between them */
static void add_bone_rows(GListStore *rows, const Model *model) {
	g_autofree CrimsonInfoRow **bones = g_new0(CrimsonInfoRow *, model->nodes->len);
	guint count = 0;
	for (guint index = 0; index < model->nodes->len; index++) {
		const ModelNode *node = &g_array_index(model->nodes, ModelNode, index);
		/* Parents come first, so a node that is no bone passes on the bone above it */
		CrimsonInfoRow *parent = node->parent >= 0 ? bones[node->parent] : NULL;
		bones[index] = parent;
		if (!node->is_bone)
			continue;
		count++;
		g_autofree char *numbered = g_strdup_printf(TEXT_BONE_NUMBERED, count);
		if (parent && !parent->children)
			parent->children = g_list_store_new(CRIMSON_TYPE_INFO_ROW);
		bones[index] = add_line(parent ? parent->children : rows, *node->name ? node->name : numbered);
		bones[index]->is_in_tree = TRUE;
	}
}


GListStore *describe_animations(const Model *model) {
	GListStore *rows = g_list_store_new(CRIMSON_TYPE_INFO_ROW);
	if (model)
		add_animation_rows(rows, model);
	return rows;
}


/* The model and its file have a few facts each, and each other section says how many parts it lists */
static const struct {
	const char *title;
	void (*add_rows)(GListStore *rows, const Model *model);
	gboolean is_counted;
} SECTIONS[INFO_SECTION_COUNT] = {
	[INFO_MODEL] = {TEXT_MODEL, add_model_rows, FALSE},
	[INFO_FILE] = {TEXT_FILE, add_file_rows, FALSE},
	[INFO_ANIMATIONS] = {TEXT_ANIMATIONS, add_animation_rows, TRUE},
	[INFO_MESHES] = {TEXT_MESHES, add_mesh_rows, TRUE},
	[INFO_MATERIALS] = {TEXT_MATERIALS, add_material_rows, TRUE},
	[INFO_TEXTURES] = {TEXT_TEXTURES, add_texture_rows, TRUE},
	[INFO_BONES] = {TEXT_BONES, add_bone_rows, TRUE},
};


static guint count_rows(GListStore *rows) {
	guint count = g_list_model_get_n_items(G_LIST_MODEL(rows)), total = count;
	for (guint index = 0; index < count; index++) {
		g_autoptr(CrimsonInfoRow) row = g_list_model_get_item(G_LIST_MODEL(rows), index);
		if (row->children)
			total += count_rows(row->children);
	}
	return total;
}


GListModel *describe_model(const Model *model) {
	GListStore *sections = g_list_store_new(CRIMSON_TYPE_INFO_ROW);
	for (guint section = 0; section < INFO_SECTION_COUNT; section++) {
		CrimsonInfoRow *title = add_line(sections, SECTIONS[section].title);
		title->is_title = TRUE;
		title->section = section;
		title->children = g_list_store_new(CRIMSON_TYPE_INFO_ROW);
		SECTIONS[section].add_rows(title->children, model);
		guint count = count_rows(title->children);
		if (SECTIONS[section].is_counted)
			title->value = format_count(count);
		/* An empty section has nothing to open */
		if (count == 0)
			g_clear_object(&title->children);
	}
	return G_LIST_MODEL(sections);
}
