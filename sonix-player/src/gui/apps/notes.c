#include "notes.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"

lv_obj_t *notes_screen;
lv_obj_t *note_edit_screen;
lv_obj_t *notes_search_screen;

#define MAX_NOTES 200
#define MAX_TEXT 16384
#define KEYBOARD_H 330

static char notes_dir[256];
static gui_config_t *config;
static lv_obj_t *list_container;
static lv_obj_t *list_group;
static lv_obj_t *textarea;
static keyboard_t *keyboard;
static char open_path[320]; // the note being edited, "" for a new one

typedef struct {
	char path[320];
	time_t modified;
} note_t;

static bool cache_stale = true; // the notes changed (or were never read) since the search cache was filled
static void rebuild_list(void);
static void rebuild_results(void);
static void load_search_cache(void);
static void refresh_search_cache(void);

// ---- Reading and writing ----

static bool read_text(const char *path, char *out, size_t size) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		return false;
	}
	size_t n = fread(out, 1, size - 1, f);
	out[n] = '\0';
	fclose(f);
	return true;
}

static void write_text(const char *path, const char *text) {
	FILE *f = fopen(path, "wb");
	if (!f) {
		return;
	}
	fwrite(text, 1, strlen(text), f);
	fclose(f);
}

// The first line with anything on it, and the line after, for the list.
static void headline(const char *text, char *title, size_t title_size, char *preview, size_t preview_size) {
	title[0] = preview[0] = '\0';
	const char *p = text;
	for (int which = 0; which < 2; which++) {
		while (*p == '\n' || *p == '\r' || *p == ' ') {
			p++;
		}
		const char *end = p;
		while (*end && *end != '\n' && *end != '\r') {
			end++;
		}
		size_t length = (size_t)(end - p);
		char *dest = which == 0 ? title : preview;
		size_t size = which == 0 ? title_size : preview_size;
		if (length >= size) {
			length = size - 1;
		}
		memcpy(dest, p, length);
		dest[length] = '\0';
		p = end;
	}
}

static int newest_first(const void *a, const void *b) {
	const note_t *x = a;
	const note_t *y = b;
	return (y->modified > x->modified) - (y->modified < x->modified);
}

static int scan_notes(note_t *out, int capacity) {
	DIR *dir = opendir(notes_dir);
	if (!dir) {
		return 0;
	}
	int count = 0;
	struct dirent *entry;
	while (count < capacity && (entry = readdir(dir)) != NULL) {
		size_t length = strlen(entry->d_name);
		if (length < 5 || strcmp(entry->d_name + length - 4, ".txt") != 0) {
			continue;
		}
		snprintf(out[count].path, sizeof(out[count].path), "%s/%s", notes_dir, entry->d_name);
		struct stat st;
		if (stat(out[count].path, &st) != 0) {
			continue;
		}
		out[count].modified = st.st_mtime;
		count++;
	}
	closedir(dir);
	qsort(out, (size_t)count, sizeof(note_t), newest_first);
	return count;
}

// ---- The editor ----

static void open_editor(const char *path) {
	snprintf(open_path, sizeof(open_path), "%s", path ? path : "");
	static char text[MAX_TEXT];
	text[0] = '\0';
	if (path) {
		read_text(path, text, sizeof(text));
	}
	lv_textarea_set_text(textarea, text);
	keyboard_reset(keyboard);
	switch_screen(note_edit_screen);
}

// Leaving the editor keeps what was typed: a note with words is saved (a new one
// gets a file named for the moment), and one emptied of them is removed.
static void save_on_leave_cb(lv_event_t *e) {
	(void)e;
	const char *text = lv_textarea_get_text(textarea);
	bool empty = true;
	for (const char *c = text; *c; c++) {
		if (*c != ' ' && *c != '\n' && *c != '\r' && *c != '\t') {
			empty = false;
			break;
		}
	}
	if (empty) {
		if (open_path[0]) {
			unlink(open_path);
		}
	} else {
		if (!open_path[0]) {
			snprintf(open_path, sizeof(open_path), "%s/note_%ld.txt", notes_dir, (long)time(NULL));
		}
		write_text(open_path, text);
	}
	cache_stale = true;
	open_path[0] = '\0';
}

static void done_cb(lv_event_t *e) {
	(void)e;
	switch_screen_return_to(notes_screen);
}

static void delete_confirmed_cb(void *user) {
	(void)user;
	lv_textarea_set_text(textarea, ""); // an emptied note is removed on the way out
	switch_screen_return_to(notes_screen);
}

static void trash_cb(lv_event_t *e) {
	(void)e;
	confirm_show(tr("Delete note"), tr("This note will be removed from the card."), tr("Delete"), delete_confirmed_cb, NULL);
}

static lv_obj_t *header_button(lv_obj_t *parent, const char *text, const lv_image_dsc_t *icon, lv_event_cb_t cb, lv_align_t align,
							   int x) {
	lv_obj_t *button = lv_obj_create(parent);
	lv_obj_remove_style_all(button);
	lv_obj_set_size(button, text ? 120 : 56, 56);
	lv_obj_set_style_opa(button, LV_OPA_60, LV_STATE_PRESSED);
	lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_align(button, align, x, config->top_bar_height + config->padding);
	if (text) {
		lv_obj_t *label = lv_label_create(button);
		lv_label_set_text(label, text);
		lv_obj_set_style_text_font(label, &font_ui_28, 0);
		lv_obj_set_style_text_color(label, theme()->accent, 0);
		lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
	} else {
		lv_obj_t *image = lv_image_create(button);
		lv_image_set_src(image, icon);
		lv_obj_set_style_image_recolor(image, theme()->accent, 0);
		lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
		lv_obj_center(image);
	}
	lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, NULL);
	return button;
}

static void build_editor(gui_config_t *cfg) {
	lv_obj_add_style(note_edit_screen, &theme_style_screen, 0);

	header_button(note_edit_screen, tr("Done"), NULL, done_cb, LV_ALIGN_TOP_RIGHT, -cfg->padding);
	header_button(note_edit_screen, NULL, &icon_trash, trash_cb, LV_ALIGN_TOP_RIGHT, -cfg->padding - 130);

	int top = cfg->top_bar_height + cfg->padding + 64;
	int height = cfg->screen_height - top - KEYBOARD_H;

	textarea = lv_textarea_create(note_edit_screen);
	lv_obj_set_size(textarea, cfg->screen_width - 2 * cfg->padding, height);
	lv_obj_align(textarea, LV_ALIGN_TOP_LEFT, cfg->padding, top);
	lv_textarea_set_placeholder_text(textarea, tr("Note"));
	lv_textarea_set_max_length(textarea, MAX_TEXT - 1);
	lv_obj_set_style_bg_opa(textarea, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(textarea, 0, 0);
	lv_obj_set_style_text_font(textarea, &font_ui_28, 0);
	lv_obj_add_style(textarea, &theme_style_text, 0);
	lv_obj_add_style(textarea, &theme_style_text_dim, LV_PART_TEXTAREA_PLACEHOLDER);
	lv_obj_set_style_pad_all(textarea, 8, 0);
	lv_obj_set_style_radius(textarea, 0, 0);
	keyboard_style_caret(textarea);

	keyboard = keyboard_create(note_edit_screen, cfg->screen_width, KEYBOARD_H, textarea, NULL, tr("Done"), done_cb, NULL);
	lv_obj_align(keyboard_obj(keyboard), LV_ALIGN_BOTTOM_MID, 0, 0);
	keyboard_set_visible(keyboard, true);

	lv_obj_add_event_cb(note_edit_screen, save_on_leave_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);
}

// ---- The list ----

static char pending_delete[320];

static void delete_note_confirmed_cb(void *user) {
	(void)user;
	if (pending_delete[0]) {
		unlink(pending_delete);
		pending_delete[0] = '\0';
		notes_changed();
	}
	rebuild_list();
	refresh_search_cache();
	rebuild_results();
}

// Holding a note asks whether to delete it.
static void note_row_hold_cb(lv_event_t *e) {
	const char *path = lv_event_get_user_data(e);
	snprintf(pending_delete, sizeof(pending_delete), "%s", path);
	confirm_show(tr("Delete note"), tr("This note will be removed from the card."), tr("Delete"), delete_note_confirmed_cb, NULL);
}

static void note_row_cb(lv_event_t *e) {
	const char *path = lv_event_get_user_data(e);
	open_editor(path);
}

static void new_note_cb(lv_event_t *e) {
	(void)e;
	open_editor(NULL);
}

static lv_obj_t *add_row_ex(lv_obj_t *group, const char *title, const char *preview, const char *path, lv_event_cb_t action, bool last);

static lv_obj_t *add_row(lv_obj_t *group, const char *title, const char *preview, const char *path, bool first, bool last) {
	(void)first;
	return add_row_ex(group, title, preview, path, NULL, last);
}

static lv_obj_t *add_row_ex(lv_obj_t *group, const char *title, const char *preview, const char *path, lv_event_cb_t action, bool last) {
	lv_obj_t *row = lv_obj_create(group);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
	lv_obj_set_style_min_height(row, 84, 0);
	lv_obj_set_style_pad_hor(row, 20, 0);
	lv_obj_set_style_pad_ver(row, 14, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(row, 2, 0);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_event_bubble(row, true);

	lv_obj_t *t = lv_label_create(row);
	lv_label_set_text(t, title);
	lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
	lv_obj_set_width(t, lv_pct(100));
	lv_obj_set_style_text_font(t, &font_ui_26, 0);
	lv_obj_add_style(t, &theme_style_text, 0);
	if (preview && preview[0]) {
		lv_obj_t *p = lv_label_create(row);
		lv_label_set_text(p, preview);
		lv_label_set_long_mode(p, LV_LABEL_LONG_DOT);
		lv_obj_set_width(p, lv_pct(100));
		lv_obj_set_style_text_font(p, &font_ui_20, 0);
		lv_obj_add_style(p, &theme_style_text_dim, 0);
	}

	if (!last) {
		lv_obj_t *line = lv_obj_create(row);
		lv_obj_remove_style_all(line);
		lv_obj_add_flag(line, LV_OBJ_FLAG_FLOATING);
		lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_size(line, lv_pct(100), 1);
		lv_obj_add_style(line, &theme_style_hairline, 0);
		lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, 20, 0);
	}

	if (path) {
		lv_obj_add_event_cb(row, note_row_cb, LV_EVENT_SHORT_CLICKED, (void *)path);
		lv_obj_add_event_cb(row, note_row_hold_cb, LV_EVENT_LONG_PRESSED, (void *)path);
	} else if (title && action) {
		lv_obj_add_event_cb(row, action, LV_EVENT_CLICKED, NULL);
	} else {
		lv_obj_add_event_cb(row, new_note_cb, LV_EVENT_CLICKED, NULL);
	}
	return row;
}

static note_t listed[MAX_NOTES];

static void open_search_cb(lv_event_t *e) {
	(void)e;
	switch_screen(notes_search_screen);
}

static void rebuild_list(void) {
	if (!list_container) {
		return;
	}
	lv_obj_clean(list_container);

	lv_obj_t *group = lv_obj_create(list_container);
	lv_obj_remove_style_all(group);
	lv_obj_set_width(group, lv_pct(100));
	lv_obj_set_height(group, LV_SIZE_CONTENT);
	lv_obj_add_style(group, &theme_style_card, 0);
	lv_obj_set_style_shadow_width(group, 0, 0);
	lv_obj_set_style_border_width(group, 0, 0);
	lv_obj_add_flag(group, LV_OBJ_FLAG_USER_3);
	lv_obj_set_style_radius(group, 16, 0);
	lv_obj_set_style_clip_corner(group, true, 0);
	lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);
	list_group = group;

	int count = scan_notes(listed, MAX_NOTES);

	// A row for searching, then one that starts a new note.
	add_row_ex(group, tr("Search"), NULL, NULL, open_search_cb, false);
	lv_obj_t *new_row = add_row(group, tr("New note"), NULL, NULL, true, count == 0);
	lv_obj_t *new_label = lv_obj_get_child(new_row, 0);
	lv_obj_set_style_text_color(new_label, theme()->accent, 0);

	for (int i = 0; i < count; i++) {
		static char text[600]; // the list only needs the first lines of each note
		char title[96];
		char preview[96];
		if (!read_text(listed[i].path, text, sizeof(text))) {
			continue;
		}
		headline(text, title, sizeof(title), preview, sizeof(preview));
		add_row(group, title[0] ? title : tr("Note"), preview, listed[i].path, false, i == count - 1);
	}
}

bool notes_latest(char *title, size_t title_size, char *preview, size_t preview_size) {
	title[0] = preview[0] = '\0';
	if (!notes_dir[0]) {
		return false;
	}
	static note_t newest[1];
	DIR *dir = opendir(notes_dir);
	if (!dir) {
		return false;
	}
	bool found = false;
	struct dirent *entry;
	while ((entry = readdir(dir)) != NULL) {
		size_t length = strlen(entry->d_name);
		if (length < 5 || strcmp(entry->d_name + length - 4, ".txt") != 0) {
			continue;
		}
		char path[320];
		snprintf(path, sizeof(path), "%s/%s", notes_dir, entry->d_name);
		struct stat st;
		if (stat(path, &st) == 0 && (!found || st.st_mtime > newest[0].modified)) {
			snprintf(newest[0].path, sizeof(newest[0].path), "%s", path);
			newest[0].modified = st.st_mtime;
			found = true;
		}
	}
	closedir(dir);
	if (!found) {
		return false;
	}
	static char text[2048];
	FILE *f = fopen(newest[0].path, "rb");
	if (!f) {
		return false;
	}
	size_t n = fread(text, 1, sizeof(text) - 1, f);
	text[n] = '\0';
	fclose(f);

	// First line as the title; the rest, run together, as the preview.
	size_t i = 0;
	while (text[i] == '\n' || text[i] == '\r' || text[i] == ' ') {
		i++;
	}
	size_t t = 0;
	while (text[i] && text[i] != '\n' && text[i] != '\r' && t < title_size - 1) {
		title[t++] = text[i++];
	}
	title[t] = '\0';
	size_t pv = 0;
	while (text[i] && pv < preview_size - 1) {
		char c = text[i++];
		if (c == '\n' || c == '\r') {
			c = ' ';
		}
		if (c == ' ' && (pv == 0 || preview[pv - 1] == ' ')) {
			continue;
		}
		preview[pv++] = c;
	}
	preview[pv] = '\0';
	return true;
}

static void list_shown_cb(lv_event_t *e) {
	(void)e;
	rebuild_list();
}

// ---- Searching ----

typedef struct {
	char path[320];
	char title[96];
	char preview[96];
	char lowered[1500]; // the start of the note, lower case, for matching
} cached_note_t;

static cached_note_t *search_cache;
static int search_cache_count;
static lv_obj_t *search_container;
static lv_obj_t *search_field;
static lv_obj_t *search_results;
static keyboard_t *search_keyboard;

static void load_search_cache(void) {
	cache_stale = false;
	if (!search_cache) {
		search_cache = calloc(MAX_NOTES, sizeof(cached_note_t));
	}
	search_cache_count = 0;
	if (!search_cache) {
		return;
	}
	static note_t found[MAX_NOTES];
	static char text[1600]; // enough to search, without reading whole notes
	int count = scan_notes(found, MAX_NOTES);
	for (int i = 0; i < count; i++) {
		if (!read_text(found[i].path, text, sizeof(text))) {
			continue;
		}
		cached_note_t *c = &search_cache[search_cache_count++];
		snprintf(c->path, sizeof(c->path), "%s", found[i].path);
		headline(text, c->title, sizeof(c->title), c->preview, sizeof(c->preview));
		size_t n = 0;
		for (; text[n] && n < sizeof(c->lowered) - 1; n++) {
			char ch = text[n];
			c->lowered[n] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
		}
		c->lowered[n] = '\0';
	}
}

static void refresh_search_cache(void) {
	if (search_cache) {
		load_search_cache(); // only once it has been used: the search page has been opened
	}
}

static void rebuild_results(void) {
	if (!search_results) {
		return;
	}
	lv_obj_clean(search_results);
	const char *query = lv_textarea_get_text(search_field);
	char lowered[96];
	size_t n = 0;
	for (; query[n] && n < sizeof(lowered) - 1; n++) {
		char ch = query[n];
		lowered[n] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
	}
	lowered[n] = '\0';
	if (n == 0) {
		return;
	}
	int shown = 0;
	for (int i = 0; i < search_cache_count && shown < 40; i++) {
		if (strstr(search_cache[i].lowered, lowered)) {
			add_row(search_results, search_cache[i].title[0] ? search_cache[i].title : tr("Note"), search_cache[i].preview,
					search_cache[i].path, false, false);
			shown++;
		}
	}
	if (shown == 0) {
		lv_obj_t *none = lv_label_create(search_results);
		lv_label_set_text(none, tr("No results"));
		lv_obj_add_style(none, &theme_style_text_dim, 0);
		lv_obj_set_style_text_font(none, &font_ui_24, 0);
		lv_obj_set_style_pad_all(none, 20, 0);
	}
}

static void search_changed_cb(lv_event_t *e) {
	(void)e;
	rebuild_results();
}

static void search_shown_cb(lv_event_t *e) {
	(void)e;
	load_search_cache();
	lv_textarea_set_text(search_field, "");
	keyboard_reset(search_keyboard);
	rebuild_results();
}

static void search_left_cb(lv_event_t *e) {
	(void)e;
	notes_release_search_cache(); // the notes' text is not kept in memory once the search is left
}

static void search_done_cb(lv_event_t *e) {
	(void)e;
	switch_screen_return_to(notes_screen);
}

static void build_search(gui_config_t *cfg) {
	search_container = settingsrow_page(notes_search_screen, cfg, "Search");
	lv_obj_add_flag(search_container, LV_OBJ_FLAG_USER_4);
	lv_obj_set_style_pad_bottom(search_container, KEYBOARD_H + 10, 0);

	search_field = lv_textarea_create(search_container);
	lv_textarea_set_one_line(search_field, true);
	lv_textarea_set_placeholder_text(search_field, tr("Search"));
	lv_obj_set_width(search_field, lv_pct(100));
	lv_obj_set_height(search_field, 64);
	lv_obj_add_style(search_field, &theme_style_card, 0);
	lv_obj_set_style_radius(search_field, 16, 0);
	lv_obj_set_style_border_width(search_field, 0, 0);
	lv_obj_set_style_text_font(search_field, &font_ui_26, 0);
	lv_obj_add_style(search_field, &theme_style_text, 0);
	lv_obj_add_style(search_field, &theme_style_text_dim, LV_PART_TEXTAREA_PLACEHOLDER);
	keyboard_style_caret(search_field);
	lv_obj_add_event_cb(search_field, search_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

	search_results = lv_obj_create(search_container);
	lv_obj_remove_style_all(search_results);
	lv_obj_set_width(search_results, lv_pct(100));
	lv_obj_set_height(search_results, LV_SIZE_CONTENT);
	lv_obj_add_style(search_results, &theme_style_card, 0);
	lv_obj_set_style_radius(search_results, 16, 0);
	lv_obj_set_style_clip_corner(search_results, true, 0);
	lv_obj_add_flag(search_results, LV_OBJ_FLAG_USER_3);
	lv_obj_set_flex_flow(search_results, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(search_results, LV_OBJ_FLAG_SCROLLABLE);

	search_keyboard = keyboard_create(notes_search_screen, cfg->screen_width, KEYBOARD_H, search_field, NULL, tr("Done"),
									  search_done_cb, NULL);
	lv_obj_align(keyboard_obj(search_keyboard), LV_ALIGN_BOTTOM_MID, 0, 0);
	keyboard_set_visible(search_keyboard, true);
	lv_obj_add_event_cb(notes_search_screen, search_shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	lv_obj_add_event_cb(notes_search_screen, search_left_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
}

void notes_init(gui_config_t *cfg) {
	config = cfg;
	snprintf(notes_dir, sizeof(notes_dir), "%s/Notes", cfg->sd_root_path ? cfg->sd_root_path : ".");
	mkdir(notes_dir, 0755);

	list_container = settingsrow_page(notes_screen, cfg, "Notes");
	lv_obj_add_flag(list_container, LV_OBJ_FLAG_USER_4); // the list is grouped by hand
	lv_obj_add_event_cb(notes_screen, list_shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);

	build_editor(cfg);
	build_search(cfg);
	rebuild_list();
}

int notes_find(const char *query, char (*titles)[96], char (*paths)[320], int max) {
	if (!query || !query[0]) {
		return 0;
	}
	if (cache_stale || !search_cache) {
		load_search_cache(); // once, not at every key typed: it reads every note on the card
	}
	char lowered[96];
	size_t n = 0;
	for (; query[n] && n < sizeof(lowered) - 1; n++) {
		char ch = query[n];
		lowered[n] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
	}
	lowered[n] = '\0';
	int found = 0;
	for (int i = 0; i < search_cache_count && found < max; i++) {
		if (strstr(search_cache[i].lowered, lowered)) {
			snprintf(titles[found], 96, "%s", search_cache[i].title[0] ? search_cache[i].title : "Note");
			snprintf(paths[found], 320, "%s", search_cache[i].path);
			found++;
		}
	}
	return found;
}

void notes_open_note(const char *path) { open_editor(path); }

void notes_changed(void) { cache_stale = true; }

void notes_release_search_cache(void) {
	free(search_cache);
	search_cache = NULL;
	search_cache_count = 0;
	cache_stale = true;
}

