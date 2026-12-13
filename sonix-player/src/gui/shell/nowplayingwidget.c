#include "nowplayingwidget.h"

#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/main_menu.h"
#include "src/system/audio/audio.h"
#include "src/system/core/lang.h"
#include "src/system/playback/device_state.h"

#define PAD 18
#define GAP 16
#define TICK_MS 1000

static lv_obj_t *card;
static lv_obj_t *cover_box;
static lv_obj_t *cover_img;
static lv_obj_t *cover_note;
static lv_obj_t *title_label;
static lv_obj_t *artist_label;
static lv_obj_t *btn_prev;
static lv_obj_t *btn_play;
static lv_obj_t *btn_next;
static lv_obj_t *play_icon;
static int cover_side;
static lv_timer_t *tick_timer;

static char shown_title[256];
static char shown_artist[256];
static const void *shown_cover;
static int shown_playing = -1;

static lv_obj_t *add_button(lv_obj_t *row, const lv_image_dsc_t *icon, int size, lv_obj_t **icon_out) {
	lv_obj_t *button = lv_obj_create(row);
	lv_obj_remove_style_all(button);
	lv_obj_set_size(button, size, size);
	lv_obj_set_style_opa(button, LV_OPA_60, LV_STATE_PRESSED);
	lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_event_bubble(button, true);

	lv_obj_t *image = lv_image_create(button);
	lv_image_set_src(image, icon);
	lv_obj_set_style_image_recolor(image, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
	lv_obj_center(image);
	if (icon_out) {
		*icon_out = image;
	}
	return button;
}

static void show_cover(const lv_image_dsc_t *cover) {
	if (!cover) {
		lv_image_set_src(cover_img, NULL);
		lv_obj_set_hidden(cover_img, true);
		lv_obj_set_hidden(cover_note, false);
		return;
	}
	// Scaled so the shorter side fills the square; the long side is cropped by
	// the square's rounded edge.
	int shorter = cover->header.w < cover->header.h ? cover->header.w : cover->header.h;
	lv_image_set_src(cover_img, cover);
	lv_image_set_pivot(cover_img, cover->header.w / 2, cover->header.h / 2);
	lv_image_set_scale(cover_img, (cover_side * 256) / (shorter > 0 ? shorter : 1));
	lv_obj_center(cover_img);
	lv_obj_set_hidden(cover_img, false);
	lv_obj_set_hidden(cover_note, true);
}

static void update_cb(lv_timer_t *timer) {
	(void)timer;
	if (!card || lv_screen_active() != main_menu_screen) {
		return;
	}

	device_state_t state;
	device_state_get(&state);

	const char *title = state.metadata.title[0] ? state.metadata.title : "";
	if (!title[0] && !state.live && state.current_file[0]) {
		const char *slash = strrchr(state.current_file, '/');
		title = slash ? slash + 1 : state.current_file;
	}
	const char *artist = state.metadata.artist;

	bool nothing = !state.live && !state.current_file[0];
	if (nothing) {
		title = tr("player_no_track_loaded");
		artist = "";
	}

	if (strcmp(title, shown_title) != 0) {
		snprintf(shown_title, sizeof(shown_title), "%s", title);
		lv_label_set_text(title_label, shown_title);
	}
	if (strcmp(artist, shown_artist) != 0) {
		snprintf(shown_artist, sizeof(shown_artist), "%s", artist);
		lv_label_set_text(artist_label, shown_artist);
	}

	const void *cover = nothing ? NULL : player_cover_image();
	if (cover != shown_cover) {
		shown_cover = cover;
		show_cover(cover);
	}

	int playing = audio_get_status() == AUDIO_STATUS_PLAYING;
	if (playing != shown_playing) {
		shown_playing = playing;
		lv_image_set_src(play_icon, playing ? &icon_pause_large : &icon_play_large);
	}
}

static void button_cb(lv_event_t *e) {
	lv_obj_t *target = lv_event_get_target_obj(e);
	if (target == btn_play) {
		player_key_play_pause();
	} else if (target == btn_prev) {
		player_screen_prev();
	} else if (target == btn_next) {
		player_screen_next();
	}
	shown_playing = -1; // repaint the play/pause symbol on the next tick
	update_cb(NULL);
}

static void card_cb(lv_event_t *e) {
	lv_obj_t *target = lv_event_get_target_obj(e);
	if (target == btn_prev || target == btn_play || target == btn_next) {
		return;
	}
	player_sheet_open(true);
}

void nowplayingwidget_destroy(void) {
	if (tick_timer) {
		lv_timer_delete(tick_timer);
		tick_timer = NULL;
	}
	if (cover_img) {
		lv_image_set_src(cover_img, NULL);
	}
	card = cover_box = cover_img = cover_note = title_label = artist_label = NULL;
	btn_prev = btn_play = btn_next = play_icon = NULL;
	shown_cover = NULL;
}

void nowplayingwidget_cover_detach(void) {
	if (!cover_img) {
		return;
	}
	shown_cover = NULL;
	lv_image_set_src(cover_img, NULL);
	lv_obj_set_hidden(cover_img, true);
	lv_obj_set_hidden(cover_note, false);
}

lv_obj_t *nowplayingwidget_create(lv_obj_t *parent, int width, int height) {
	card = lv_obj_create(parent);
	lv_obj_remove_style_all(card);
	lv_obj_set_size(card, width, height);
	lv_obj_set_style_radius(card, 32, 0);
	lv_obj_set_style_bg_color(card, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(card, LV_OPA_20, 0);
	lv_obj_set_style_border_width(card, 1, 0);
	lv_obj_set_style_border_color(card, lv_color_white(), 0);
	lv_obj_set_style_border_opa(card, LV_OPA_20, 0);
	lv_obj_set_style_pad_all(card, PAD, 0);
	lv_obj_set_style_pad_column(card, GAP, 0);
	lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_event_bubble(card, true);
	lv_obj_add_event_cb(card, card_cb, LV_EVENT_SHORT_CLICKED, NULL);

	cover_side = height - 2 * PAD;
	if (cover_side > 176) {
		cover_side = 176;
	}
	cover_box = lv_obj_create(card);
	lv_obj_remove_style_all(cover_box);
	lv_obj_set_size(cover_box, cover_side, cover_side);
	lv_obj_set_style_radius(cover_box, 24, 0);
	lv_obj_set_style_clip_corner(cover_box, true, 0);
	lv_obj_set_style_bg_color(cover_box, lv_color_make(255, 105, 97), 0);
	lv_obj_set_style_bg_grad_color(cover_box, lv_color_make(255, 55, 95), 0);
	lv_obj_set_style_bg_grad_dir(cover_box, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_opa(cover_box, LV_OPA_COVER, 0);
	lv_obj_remove_flag(cover_box, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_event_bubble(cover_box, true);

	cover_note = lv_image_create(cover_box);
	lv_image_set_src(cover_note, &icon_music_note);
	lv_obj_set_style_image_recolor(cover_note, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(cover_note, LV_OPA_COVER, 0);
	lv_obj_center(cover_note);

	cover_img = lv_image_create(cover_box);
	lv_obj_set_hidden(cover_img, true);
	lv_obj_remove_flag(cover_img, LV_OBJ_FLAG_CLICKABLE);

	int column_w = width - 2 * PAD - cover_side - GAP;
	lv_obj_t *column = lv_obj_create(card);
	lv_obj_remove_style_all(column);
	lv_obj_set_size(column, column_w, cover_side);
	lv_obj_remove_flag(column, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(column, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(column, 4, 0);
	lv_obj_set_event_bubble(column, true);

	title_label = lv_label_create(column);
	lv_label_set_text(title_label, tr("player_no_track_loaded"));
	lv_label_set_long_mode(title_label, LV_LABEL_LONG_DOT);
	lv_obj_set_width(title_label, lv_pct(100));
	lv_obj_set_style_text_font(title_label, &font_ui_24_bold, 0);
	lv_obj_set_style_text_color(title_label, lv_color_white(), 0);
	lv_obj_set_style_pad_top(title_label, 6, 0);

	artist_label = lv_label_create(column);
	lv_label_set_text(artist_label, "");
	lv_label_set_long_mode(artist_label, LV_LABEL_LONG_DOT);
	lv_obj_set_width(artist_label, lv_pct(100));
	lv_obj_set_style_text_font(artist_label, &font_ui_18, 0);
	lv_obj_set_style_text_color(artist_label, lv_color_make(225, 220, 245), 0);

	lv_obj_t *controls = lv_obj_create(column);
	lv_obj_remove_style_all(controls);
	lv_obj_set_width(controls, lv_pct(100));
	lv_obj_set_flex_grow(controls, 1);
	lv_obj_remove_flag(controls, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(controls, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(controls, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
	lv_obj_set_event_bubble(controls, true);

	btn_prev = add_button(controls, &icon_skip_back, 48, NULL);
	btn_play = add_button(controls, &icon_play_large, 60, &play_icon);
	btn_next = add_button(controls, &icon_skip_forward, 48, NULL);
	lv_obj_add_event_cb(btn_prev, button_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(btn_play, button_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_add_event_cb(btn_next, button_cb, LV_EVENT_CLICKED, NULL);

	shown_title[0] = shown_artist[0] = '\0';
	shown_cover = NULL;
	shown_playing = -1;
	tick_timer = lv_timer_create(update_cb, TICK_MS, NULL);
	update_cb(NULL);
	return card;
}
