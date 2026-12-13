#include "wallpaper.h"

#include <stdio.h>
#include <string.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/apps/gallery.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/main_menu.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/topbar.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/core/respath.h"

lv_obj_t *wallpaper_screen;

#define WALLPAPER_DIR SONIX_RESOURCE_DIR "/wallpapers"
#ifdef HOST_BUILD
#define WALLPAPER_DIR_FALLBACK "assets/wallpapers"
#else
#define WALLPAPER_DIR_FALLBACK WALLPAPER_DIR
#endif

typedef struct {
	const char *name;	// shown, and the picture's file name in lower case
	const char *file;
	lv_color_t top;		// what the top strip of the picture looks like, for the status bar
	lv_color_t bottom;	// the plain gradient used when the picture cannot be read
} preset_t;

static const preset_t presets[] = {
	{"Aurora", "aurora.jpg", LV_COLOR_MAKE(44, 47, 138), LV_COLOR_MAKE(8, 8, 34)},
	{"Sunrise", "sunrise.jpg", LV_COLOR_MAKE(67, 30, 105), LV_COLOR_MAKE(28, 8, 40)},
	{"Lagoon", "lagoon.jpg", LV_COLOR_MAKE(15, 83, 126), LV_COLOR_MAKE(3, 18, 30)},
	{"Bloom", "bloom.jpg", LV_COLOR_MAKE(108, 26, 105), LV_COLOR_MAKE(30, 5, 32)},
	{"Midnight", "midnight.jpg", LV_COLOR_MAKE(14, 31, 88), LV_COLOR_MAKE(3, 5, 16)},
	{"Graphite", "graphite.jpg", LV_COLOR_MAKE(38, 39, 45), LV_COLOR_MAKE(12, 12, 15)},
};
#define PRESET_COUNT ((int)(sizeof(presets) / sizeof(presets[0])))
#define CUSTOM PRESET_COUNT // the index that means "a picture of the person's own"

// What the top strip of the person's own picture looks like, measured when it is
// loaded, for the status bar to match.
static lv_color_t custom_top = LV_COLOR_MAKE(24, 24, 32);

static int screen_w = 480;
static int screen_h = 800;
static cover_image_t current_image;
static bool current_loaded;
static int loaded_index = -1;

static lv_obj_t *tile[PRESET_COUNT + 1];
static lv_obj_t *check[PRESET_COUNT + 1];
static cover_image_t thumb[PRESET_COUNT];
static bool thumb_loaded[PRESET_COUNT];
static int thumb_next;
static int tile_w_px;
static lv_timer_t *thumb_timer;

static int current(void) {
	int index = config_get_int("home", "wallpaper", 0);
	return index >= 0 && index <= CUSTOM ? index : 0;
}

// The gradient colours of the picture in force, or of the first preset when the
// person's own picture is the choice but cannot be read.
static int preset_for_colours(void) {
	int index = current();
	return index < PRESET_COUNT ? index : 0;
}

lv_color_t wallpaper_top(void) {
	if (current() == CUSTOM && current_loaded) {
		return custom_top;
	}
	return presets[preset_for_colours()].top;
}

lv_color_t wallpaper_bottom(void) {
	if (current() == CUSTOM && current_loaded) {
		return lv_color_make(8, 8, 12);
	}
	return presets[preset_for_colours()].bottom;
}

// The average colour of a strip across the top of the picture.
static lv_color_t sample_top(const lv_image_dsc_t *d) {
	int bytes = (int)lv_color_format_get_size((lv_color_format_t)d->header.cf);
	if ((bytes != 2 && bytes != 3 && bytes != 4) || !d->data) {
		return lv_color_make(24, 24, 32);
	}
	int stride = d->header.stride ? (int)d->header.stride : (int)d->header.w * bytes;
	long r = 0, g = 0, b = 0;
	int n = 0;
	for (int y = 8; y < 44 && y < (int)d->header.h; y += 4) {
		for (int x = 0; x < (int)d->header.w; x += 8) {
			const uint8_t *px = d->data + (size_t)y * (size_t)stride + (size_t)x * (size_t)bytes;
			if (bytes == 2) {
				uint16_t v = (uint16_t)(px[0] | (px[1] << 8));
				r += ((v >> 11) & 31) * 255 / 31;
				g += ((v >> 5) & 63) * 255 / 63;
				b += (v & 31) * 255 / 31;
			} else {
				b += px[0];
				g += px[1];
				r += px[2];
			}
			n++;
		}
	}
	if (n == 0) {
		return lv_color_make(24, 24, 32);
	}
	return lv_color_make((uint8_t)(r / n), (uint8_t)(g / n), (uint8_t)(b / n));
}

static bool load_picture(int index, int w, int h, cover_image_t *out) {
	char path[300];
	if (index == CUSTOM) {
		const char *own = config_get("home", "wallpaper_photo", "");
		return own[0] && cover_load_image_file(own, w, h, COVER_FIT_COVER, out);
	}
	snprintf(path, sizeof(path), "%s/%s", WALLPAPER_DIR, presets[index].file);
	if (cover_load_image_file(path, w, h, COVER_FIT_COVER, out)) {
		return true;
	}
	snprintf(path, sizeof(path), "%s/%s", WALLPAPER_DIR_FALLBACK, presets[index].file);
	return cover_load_image_file(path, w, h, COVER_FIT_COVER, out);
}

// The picture in force is decoded the first time anything asks for it, and then
// kept: it is the one big thing the home screen and the lock screen share.
static void ensure_loaded(void) {
	int index = current();
	if (current_loaded && loaded_index == index) {
		return;
	}
	cover_image_t next;
	memset(&next, 0, sizeof(next));
	if (load_picture(index, screen_w, screen_h, &next)) {
		if (current_loaded) {
			cover_free(&current_image);
		}
		current_image = next;
		current_loaded = true;
		loaded_index = index;
		if (index == CUSTOM) {
			custom_top = sample_top(&current_image.dsc);
		}
	}
}

void wallpaper_apply(lv_obj_t *obj) {
	ensure_loaded();
	lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(obj, wallpaper_top(), 0);
	lv_obj_set_style_bg_grad_color(obj, wallpaper_bottom(), 0);
	lv_obj_set_style_bg_grad_dir(obj, LV_GRAD_DIR_VER, 0);
	if (current_loaded) {
		lv_obj_set_style_bg_image_src(obj, &current_image.dsc, 0);
		lv_obj_set_style_bg_image_opa(obj, LV_OPA_COVER, 0);
	} else {
		lv_obj_set_style_bg_image_src(obj, NULL, 0);
	}
}

static void refresh_checks(void) {
	for (int i = 0; i <= PRESET_COUNT; i++) {
		if (check[i]) {
			lv_obj_set_hidden(check[i], i != current());
		}
	}
}

// Puts `index` in force: the new picture goes on every surface that shows one
// before the old one's pixels are let go. False if it could not be read (then a
// preset still falls back to its plain gradient, an own picture changes nothing).
static bool select_index(int index) {
	cover_image_t next;
	memset(&next, 0, sizeof(next));
	bool ok = load_picture(index, screen_w, screen_h, &next);
	if (!ok && index == CUSTOM) {
		return false;
	}
	cover_image_t old = current_image;
	bool had_old = current_loaded;
	config_set_int("home", "wallpaper", index);
	config_save();
	if (ok) {
		current_image = next;
		current_loaded = true;
		loaded_index = index;
		if (index == CUSTOM) {
			custom_top = sample_top(&current_image.dsc);
		}
	} else {
		current_loaded = false;
		loaded_index = -1;
	}
	wallpaper_apply(main_menu_screen);
	topbar_tint_on_screen(main_menu_screen, true, wallpaper_top(), lv_color_white());
	screensaver_apply_wallpaper();
	if (had_old) {
		cover_free(&old);
	}
	refresh_checks();
	return ok;
}

bool wallpaper_set_photo(const char *path) {
	char previous[300];
	snprintf(previous, sizeof(previous), "%s", config_get("home", "wallpaper_photo", ""));
	config_set("home", "wallpaper_photo", path);
	if (select_index(CUSTOM)) {
		return true;
	}
	config_set("home", "wallpaper_photo", previous); // unreadable: nothing changes
	return false;
}

static void pick_cb(lv_event_t *e) {
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (index == current() && current_loaded) {
		return;
	}
	select_index(index);
}

static void photo_chosen_cb(const char *path) { wallpaper_set_photo(path); }

static void choose_photo_cb(lv_event_t *e) {
	(void)e;
	gallery_pick(photo_chosen_cb, wallpaper_screen);
}

// ---- The picker: each tile fills in with its picture, one per tick, so the page
// ---- opens at once instead of waiting on six decodes.

static void thumb_tick_cb(lv_timer_t *timer) {
	if (thumb_next >= PRESET_COUNT) {
		lv_timer_delete(timer);
		thumb_timer = NULL;
		return;
	}
	int i = thumb_next++;
	memset(&thumb[i], 0, sizeof(thumb[i]));
	if (load_picture(i, tile_w_px, 220, &thumb[i])) {
		thumb_loaded[i] = true;
		lv_obj_set_style_bg_image_src(tile[i], &thumb[i].dsc, 0);
		lv_obj_set_style_bg_image_opa(tile[i], LV_OPA_COVER, 0);
	}
}

static void page_shown_cb(lv_event_t *e) {
	(void)e;
	if (thumb_timer) {
		return;
	}
	thumb_next = 0;
	thumb_timer = lv_timer_create(thumb_tick_cb, 40, NULL);
}

static void page_left_cb(lv_event_t *e) {
	(void)e;
	if (thumb_timer) {
		lv_timer_delete(thumb_timer);
		thumb_timer = NULL;
	}
	for (int i = 0; i < PRESET_COUNT; i++) {
		if (thumb_loaded[i]) {
			lv_obj_set_style_bg_image_src(tile[i], NULL, 0); // nothing draws from it past here
			cover_free(&thumb[i]);
			thumb_loaded[i] = false;
		}
	}
}

void wallpaper_init(gui_config_t *cfg) {
	screen_w = (int)cfg->screen_width;
	screen_h = (int)cfg->screen_height;

	lv_obj_t *container = settingsrow_page(wallpaper_screen, cfg, "Wallpaper");

	lv_obj_t *grid = lv_obj_create(container);
	lv_obj_remove_style_all(grid);
	lv_obj_set_width(grid, lv_pct(100));
	lv_obj_set_height(grid, LV_SIZE_CONTENT);
	lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_row(grid, 16, 0);
	lv_obj_set_event_bubble(grid, true);

	tile_w_px = (cfg->screen_width - 4 * cfg->padding - 16) / 2;
	for (int i = 0; i < PRESET_COUNT; i++) {
		lv_obj_t *t = lv_obj_create(grid);
		lv_obj_remove_style_all(t);
		lv_obj_set_size(t, tile_w_px, 220);
		lv_obj_set_style_radius(t, 24, 0);
		lv_obj_set_style_clip_corner(t, true, 0);
		lv_obj_set_style_bg_color(t, presets[i].top, 0);
		lv_obj_set_style_bg_grad_color(t, presets[i].bottom, 0);
		lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_VER, 0);
		lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
		lv_obj_set_style_opa(t, LV_OPA_70, LV_STATE_PRESSED);
		lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_set_event_bubble(t, true);
		lv_obj_add_event_cb(t, pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
		tile[i] = t;

		lv_obj_t *name = lv_label_create(t);
		lv_label_set_text(name, tr(presets[i].name));
		lv_obj_set_style_text_font(name, &font_ui_24, 0);
		lv_obj_set_style_text_color(name, lv_color_white(), 0);
		lv_obj_align(name, LV_ALIGN_BOTTOM_LEFT, 16, -14);

		check[i] = lv_image_create(t);
		lv_image_set_src(check[i], &icon_check);
		lv_obj_set_style_image_recolor(check[i], lv_color_white(), 0);
		lv_obj_set_style_image_recolor_opa(check[i], LV_OPA_COVER, 0);
		lv_obj_align(check[i], LV_ALIGN_TOP_RIGHT, -14, 14);
	}

	// The last tile is for the person's own picture: it opens Photos to choose one.
	{
		lv_obj_t *t = lv_obj_create(grid);
		lv_obj_remove_style_all(t);
		lv_obj_set_size(t, tile_w_px, 220);
		lv_obj_set_style_radius(t, 24, 0);
		lv_obj_set_style_bg_color(t, lv_color_make(70, 72, 82), 0);
		lv_obj_set_style_bg_grad_color(t, lv_color_make(22, 22, 28), 0);
		lv_obj_set_style_bg_grad_dir(t, LV_GRAD_DIR_VER, 0);
		lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
		lv_obj_set_style_opa(t, LV_OPA_70, LV_STATE_PRESSED);
		lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_set_event_bubble(t, true);
		lv_obj_add_event_cb(t, choose_photo_cb, LV_EVENT_CLICKED, NULL);
		tile[PRESET_COUNT] = t;

		lv_obj_t *glyph = lv_image_create(t);
		lv_image_set_src(glyph, &icon_image);
		lv_obj_set_style_image_recolor(glyph, lv_color_white(), 0);
		lv_obj_set_style_image_recolor_opa(glyph, LV_OPA_COVER, 0);
		lv_obj_align(glyph, LV_ALIGN_CENTER, 0, -14);

		lv_obj_t *name = lv_label_create(t);
		lv_label_set_text(name, tr("Photo"));
		lv_obj_set_style_text_font(name, &font_ui_24, 0);
		lv_obj_set_style_text_color(name, lv_color_white(), 0);
		lv_obj_align(name, LV_ALIGN_BOTTOM_LEFT, 16, -14);

		check[PRESET_COUNT] = lv_image_create(t);
		lv_image_set_src(check[PRESET_COUNT], &icon_check);
		lv_obj_set_style_image_recolor(check[PRESET_COUNT], lv_color_white(), 0);
		lv_obj_set_style_image_recolor_opa(check[PRESET_COUNT], LV_OPA_COVER, 0);
		lv_obj_align(check[PRESET_COUNT], LV_ALIGN_TOP_RIGHT, -14, 14);
	}
	refresh_checks();

	lv_obj_add_event_cb(wallpaper_screen, page_shown_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(wallpaper_screen, page_left_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
}
