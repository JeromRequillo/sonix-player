#include "homesearch.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/apps/notes.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"

lv_obj_t *homesearch_screen;

#define KEYBOARD_H 330
#define MAX_HITS 24

static lv_obj_t *field;
static lv_obj_t *results;
static keyboard_t *kb;
static char note_titles[MAX_HITS][96];
static char note_paths[MAX_HITS][320];

static void open_app_cb(lv_event_t *e) {
	const grid_entry_t *entry = lv_event_get_user_data(e);
	if (entry->target) {
		switch_screen(*entry->target);
	} else if (entry->action) {
		entry->action();
	}
}

static void open_note_cb(lv_event_t *e) {
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	notes_open_note(note_paths[index]);
}

static lv_obj_t *result_row(lv_obj_t *group, const lv_image_dsc_t *icon, const char *text, lv_event_cb_t cb, void *user,
							bool last) {
	lv_obj_t *row = lv_obj_create(group);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), 76);
	lv_obj_set_style_pad_hor(row, 18, 0);
	lv_obj_set_style_pad_column(row, 16, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);

	if (icon) {
		lv_obj_t *image = lv_image_create(row);
		lv_image_set_src(image, icon);
		lv_obj_set_size(image, 48, 48);
		lv_image_set_inner_align(image, LV_IMAGE_ALIGN_STRETCH);
		lv_image_set_antialias(image, true);
	} else {
		lv_obj_t *glyph = lv_image_create(row);
		lv_image_set_src(glyph, &icon_search);
		lv_obj_set_style_image_recolor(glyph, theme()->text_secondary, 0);
		lv_obj_set_style_image_recolor_opa(glyph, LV_OPA_COVER, 0);
	}
	lv_obj_t *label = lv_label_create(row);
	lv_label_set_text(label, text);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_flex_grow(label, 1);
	lv_obj_add_style(label, &theme_style_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_26, 0);

	if (!last) {
		lv_obj_t *line = lv_obj_create(row);
		lv_obj_remove_style_all(line);
		lv_obj_add_flag(line, LV_OBJ_FLAG_FLOATING);
		lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_size(line, lv_pct(100), 1);
		lv_obj_add_style(line, &theme_style_hairline, 0);
		lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, 82, 0);
	}
	lv_obj_add_event_cb(row, cb, LV_EVENT_SHORT_CLICKED, user);
	return row;
}

static void rebuild(void) {
	lv_obj_clean(results);
	const char *query = lv_textarea_get_text(field);
	if (!query[0]) {
		return;
	}
	const grid_entry_t *apps[MAX_HITS];
	int app_hits = main_menu_find_apps(query, apps, MAX_HITS);
	int note_hits = notes_find(query, note_titles, note_paths, MAX_HITS);
	int total = app_hits + note_hits;

	if (total == 0) {
		lv_obj_t *none = lv_label_create(results);
		lv_label_set_text(none, tr("No results"));
		lv_obj_add_style(none, &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(none, &font_ui_24, 0);
		lv_obj_set_style_pad_all(none, 20, 0);
		return;
	}
	int shown = 0;
	for (int i = 0; i < app_hits; i++) {
		result_row(results, apps[i]->icon, tr(apps[i]->label), open_app_cb, (void *)apps[i], ++shown == total);
	}
	for (int i = 0; i < note_hits; i++) {
		result_row(results, NULL, note_titles[i], open_note_cb, (void *)(intptr_t)i, ++shown == total);
	}
}

static void changed_cb(lv_event_t *e) {
	(void)e;
	rebuild();
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	notes_changed(); // read the notes afresh when the page opens, then only search what was read
	lv_textarea_set_text(field, "");
	keyboard_reset(kb);
	rebuild();
}

static void left_cb(lv_event_t *e) {
	(void)e;
	notes_release_search_cache();
}

static void done_cb(lv_event_t *e) {
	(void)e;
	switch_screen_return_to(main_menu_screen);
}

void homesearch_init(gui_config_t *cfg) {
	lv_obj_t *container = settingsrow_page(homesearch_screen, cfg, "Search");
	lv_obj_add_flag(container, LV_OBJ_FLAG_USER_4);
	lv_obj_set_style_pad_bottom(container, KEYBOARD_H + 10, 0);

	field = lv_textarea_create(container);
	lv_textarea_set_one_line(field, true);
	lv_textarea_set_placeholder_text(field, tr("Search"));
	lv_obj_set_width(field, lv_pct(100));
	lv_obj_set_height(field, 64);
	lv_obj_add_style(field, &theme_style_card, 0);
	lv_obj_set_style_radius(field, 16, 0);
	lv_obj_set_style_border_width(field, 0, 0);
	lv_obj_set_style_text_font(field, &font_ui_26, 0);
	lv_obj_add_style(field, &theme_style_text, 0);
	lv_obj_add_style(field, &theme_style_text_dim, LV_PART_TEXTAREA_PLACEHOLDER);
	keyboard_style_caret(field);
	lv_obj_add_event_cb(field, changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

	results = lv_obj_create(container);
	lv_obj_remove_style_all(results);
	lv_obj_set_width(results, lv_pct(100));
	lv_obj_set_height(results, LV_SIZE_CONTENT);
	lv_obj_add_style(results, &theme_style_card, 0);
	lv_obj_set_style_radius(results, 16, 0);
	lv_obj_set_style_clip_corner(results, true, 0);
	lv_obj_add_flag(results, LV_OBJ_FLAG_USER_3);
	lv_obj_set_flex_flow(results, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(results, LV_OBJ_FLAG_SCROLLABLE);

	kb = keyboard_create(homesearch_screen, cfg->screen_width, KEYBOARD_H, field, NULL, tr("Done"), done_cb, NULL);
	lv_obj_align(keyboard_obj(kb), LV_ALIGN_BOTTOM_MID, 0, 0);
	keyboard_set_visible(kb, true);
	lv_obj_add_event_cb(homesearch_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	lv_obj_add_event_cb(homesearch_screen, left_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
}
