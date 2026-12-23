#pragma once

#include <gio/gio.h>

#include "model/model.h"

/* The kinds of details, in the order they are listed */
typedef enum {
	INFO_MODEL,
	INFO_FILE,
	INFO_ANIMATIONS,
	INFO_MESHES,
	INFO_MATERIALS,
	INFO_TEXTURES,
	INFO_BONES,
	INFO_SECTION_COUNT,
} InfoSection;

/* One line about a model, such as a texture and its size, or a section's title with the section's lines under it */
#define CRIMSON_TYPE_INFO_ROW (crimson_info_row_get_type())
G_DECLARE_FINAL_TYPE(CrimsonInfoRow, crimson_info_row, CRIMSON, INFO_ROW, GObject)

struct _CrimsonInfoRow {
	GObject parent_instance;
	/* The section a title is for */
	InfoSection section;
	gboolean is_title;
	/* The line has a place in a tree, as bones do */
	gboolean is_in_tree;
	char *name, *value;
	/* The lines under this one, or NULL */
	GListStore *children;
};

/* All there is to tell about a model, as the title of every section, with its lines under it */
GListModel *describe_model(const Model *model);
/* A row with the name and the length of each animation, and none without a model */
GListStore *describe_animations(const Model *model);
