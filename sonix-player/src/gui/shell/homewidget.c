#include "homewidget.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "src/gui/apps/notes.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/clocklabel.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/nowplayingwidget.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"

lv_obj_t *widget_screen;

typedef enum { WIDGET_NOW_PLAYING, WIDGET_CLOCK, WIDGET_NOTES, WIDGET_COUNT } widget_t;

static const char *const NAMES[WIDGET_COUNT] = {"Now Playing", "Clock", "Notes"};

static lv_obj_t *slot;
static int slot_w;
static int slot_h;
static lv_timer_t *widget_timer;
static lv_obj_t *clock_big;
static lv_obj_t *clock_date;
static lv_obj_t *notes_title;
static lv_obj_t *notes_body;
static lv_obj_t *check[WIDGET_COUNT];

static int current(void) {
	int type = config_get_int("home", "widget", WIDGET_NOW_PLAYING);
	return type >= 0 && type < WIDGET_COUNT ? type : WIDGET_NOW_PLAYING;
}

static lv_obj_t *glass_card(lv_obj_t *parent) {
	lv_obj_t *card = lv_obj_create(parent);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, slot_w, slot_h);
	lv_obj_set_style_radius(card, 32, 0);
	lv_obj_set_style_bg_color(card, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_20, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, lv_color_white(), 0);
	lv_obj_set_style_border_opa(card, LV_OPA_20, 0);
	lv_obj_set_style_pad_all(card, 22, 0);
	lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_event_bubble(card, true);
	return card;
}

static void open_picker_cb(lv_event_t *e) {
	(void)e;
	switch_screen(widget_screen);
}

// ---- Clock ----

static void clock_tick_cb(lv_timer_t *timer) {
	(void)timer;
	if (!clock_big || lv_screen_active() != lv_obj_get_screen(slot)) {
		return;
	}
	time_t now = time(NULL);
	struct tm local;
	char text[48];
	localtime_r(&now, &local);
	strftime(text, sizeof(text), "%A, %d %B", &local);
	lv_label_set_text(clock_date, text);
	clocklabel_refresh(clock_big);
}

static void build_clock(void) {
	lv_obj_t *card = glass_card(slot);
	lv_obj_add_event_cb(card, open_picker_cb, LV_EVENT_LONG_PRESSED, NULL);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	clock_date = lv_label_create(card);
	lv_obj_set_style_text_font(clock_date, &font_ui_28, 0);
	lv_obj_set_style_text_color(clock_date, lv_color_make(235, 230, 250), 0);
	lv_obj_set_style_text_align(clock_date, LV_TEXT_ALIGN_CENTER, 0);

	clock_big = clocklabel_create(card, &font_ui_72, 72, &font_ui_32, 32);
	lv_obj_set_style_text_color(clock_big, lv_color_white(), 0);
	widget_timer = lv_timer_create(clock_tick_cb, 1000, NULL);
	clock_tick_cb(NULL);
}

// ---- Latest note ----

static void notes_tick_cb(lv_timer_t *timer) {
	(void)timer;
	// Nothing to read from the card while some other page (a game, say) is up.
	if (!notes_title || lv_screen_active() != lv_obj_get_screen(slot)) {
		return;
	}
	char title[96];
	char preview[200];
	if (notes_latest(title, sizeof(title), preview, sizeof(preview))) {
		lv_label_set_text(notes_title, title[0] ? title : tr("Note"));
		lv_label_set_text(notes_body, preview);
	} else {
		lv_label_set_text(notes_title, tr("No notes yet"));
		lv_label_set_text(notes_body, tr("Tap to write one."));
	}
}

static void notes_open_cb(lv_event_t *e) {
	(void)e;
	switch_screen(notes_screen);
}

static void build_notes(void) {
	lv_obj_t *card = glass_card(slot);
	lv_obj_add_event_cb(card, notes_open_cb, LV_EVENT_SHORT_CLICKED, NULL);
	lv_obj_add_event_cb(card, open_picker_cb, LV_EVENT_LONG_PRESSED, NULL);
	lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_style_pad_row(card, 8, 0);

	lv_obj_t *heading = lv_label_create(card);
	lv_label_set_text(heading, tr("Notes"));
	lv_obj_set_style_text_font(heading, &font_ui_20, 0);
	lv_obj_set_style_text_color(heading, lv_color_make(255, 214, 10), 0);

	notes_title = lv_label_create(card);
	lv_label_set_long_mode(notes_title, LV_LABEL_LONG_DOT);
	lv_obj_set_width(notes_title, lv_pct(100));
	lv_obj_set_style_text_font(notes_title, &font_ui_28, 0);
	lv_obj_set_style_text_color(notes_title, lv_color_white(), 0);

	notes_body = lv_label_create(card);
	lv_label_set_long_mode(notes_body, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(notes_body, lv_pct(100));
	lv_obj_set_height(notes_body, 3 * 26);
	lv_obj_set_style_text_font(notes_body, &font_ui_20, 0);
	lv_obj_set_style_text_color(notes_body, lv_color_make(225, 225, 235), 0);

	widget_timer = lv_timer_create(notes_tick_cb, 3000, NULL);
	notes_tick_cb(NULL);
}

// ---- Now Playing ----

static void build_now_playing(void) {
	lv_obj_t *card = nowplayingwidget_create(slot, slot_w, slot_h);
	lv_obj_add_event_cb(card, open_picker_cb, LV_EVENT_LONG_PRESSED, NULL);
}

// ---- Putting the chosen one in the slot ----

static void fill(void) {
	if (widget_timer) {
		lv_timer_delete(widget_timer);
		widget_timer = NULL;
	}
	nowplayingwidget_destroy();
	clock_big = clock_date = notes_title = notes_body = NULL;
	lv_obj_clean(slot);

	switch (current()) {
	case WIDGET_CLOCK:
		build_clock();
		break;
	case WIDGET_NOTES:
		build_notes();
		break;
	default:
		build_now_playing();
		break;
	}
}

lv_obj_t *homewidget_create(lv_obj_t *parent, int width, int height) {
	slot_w = width;
	slot_h = height;
	slot = lv_obj_create(parent);
	lv_obj_remove_style_all(slot);
	lv_obj_set_size(slot, width, height);
	lv_obj_remove_flag(slot, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_event_bubble(slot, true);
	fill();
	return slot;
}

// ---- The picker ----

static void refresh_checks(void) {
	for (int i = 0; i < WIDGET_COUNT; i++) {
		lv_obj_set_hidden(check[i], i != current());
	}
}

static void pick_cb(lv_event_t *e) {
	int type = (int)(intptr_t)lv_event_get_user_data(e);
	config_set_int("home", "widget", type);
	config_save();
	if (slot) {
		fill();
	}
	refresh_checks();
}

void homewidget_init(gui_config_t *cfg) {
	lv_obj_t *container = settingsrow_page(widget_screen, cfg, "Widget");
	lv_obj_add_flag(container, LV_OBJ_FLAG_USER_4); // grouped by hand

	lv_obj_t *group = lv_obj_create(container);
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

	for (int i = 0; i < WIDGET_COUNT; i++) {
		lv_obj_t *row = lv_obj_create(group);
		lv_obj_remove_style_all(row);
		lv_obj_set_size(row, lv_pct(100), 84);
		lv_obj_set_style_pad_hor(row, 20, 0);
		lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
		lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
		lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_event_bubble(row, true);

		lv_obj_t *label = lv_label_create(row);
		lv_label_set_text(label, tr(NAMES[i]));
		lv_obj_add_style(label, &theme_style_text, 0);
		lv_obj_set_style_text_font(label, &font_ui_26, 0);
		lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

		check[i] = lv_image_create(row);
		lv_image_set_src(check[i], &icon_check);
		lv_obj_set_style_image_recolor(check[i], theme()->accent, 0);
		lv_obj_set_style_image_recolor_opa(check[i], LV_OPA_COVER, 0);
		lv_obj_align(check[i], LV_ALIGN_RIGHT_MID, 0, 0);

		if (i < WIDGET_COUNT - 1) {
			lv_obj_t *line = lv_obj_create(row);
			lv_obj_remove_style_all(line);
			lv_obj_add_flag(line, LV_OBJ_FLAG_FLOATING);
			lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
			lv_obj_set_size(line, lv_pct(100), 1);
			lv_obj_add_style(line, &theme_style_hairline, 0);
			lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, 20, 0);
		}
		lv_obj_add_event_cb(row, pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
	}
	refresh_checks();
}
