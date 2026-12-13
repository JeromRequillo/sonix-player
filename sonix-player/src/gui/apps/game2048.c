#include "game2048.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"

lv_obj_t *game2048_screen;

#define N 4
#define TILE 98
#define GAP 10

static int board[N][N];
static int score;
static int best;
static bool over;
static lv_obj_t *cells[N][N];
static lv_obj_t *cell_labels[N][N];
static lv_obj_t *score_label;
static lv_obj_t *board_box;
static lv_obj_t *message;

static lv_color_t tile_color(int v) {
	switch (v) {
	case 0: return theme()->dark ? lv_color_make(58, 58, 62) : lv_color_make(214, 214, 220);
	case 2: return lv_color_make(238, 228, 218);
	case 4: return lv_color_make(237, 224, 200);
	case 8: return lv_color_make(242, 177, 121);
	case 16: return lv_color_make(245, 149, 99);
	case 32: return lv_color_make(246, 124, 95);
	case 64: return lv_color_make(246, 94, 59);
	case 128: return lv_color_make(237, 207, 114);
	case 256: return lv_color_make(237, 204, 97);
	case 512: return lv_color_make(237, 200, 80);
	case 1024: return lv_color_make(237, 197, 63);
	default: return lv_color_make(237, 194, 46);
	}
}

static void draw(void) {
	char text[32];
	for (int r = 0; r < N; r++) {
		for (int c = 0; c < N; c++) {
			int v = board[r][c];
			lv_obj_set_style_bg_color(cells[r][c], tile_color(v), 0);
			if (v) {
				snprintf(text, sizeof(text), "%d", v);
				lv_label_set_text(cell_labels[r][c], text);
				lv_obj_set_style_text_font(cell_labels[r][c], v < 128 ? &font_ui_36_bold : (v < 1024 ? &font_ui_32 : &font_ui_26), 0);
				lv_obj_set_style_text_color(cell_labels[r][c], v <= 4 ? lv_color_make(80, 70, 60) : lv_color_white(), 0);
			} else {
				lv_label_set_text(cell_labels[r][c], "");
			}
		}
	}
	snprintf(text, sizeof(text), "Score %d   Best %d", score, best);
	lv_label_set_text(score_label, text);
	lv_obj_set_hidden(message, !over);
}

static void add_tile(void) {
	int free_cells[N * N][2];
	int n = 0;
	for (int r = 0; r < N; r++) {
		for (int c = 0; c < N; c++) {
			if (!board[r][c]) {
				free_cells[n][0] = r;
				free_cells[n][1] = c;
				n++;
			}
		}
	}
	if (n == 0) {
		return;
	}
	int pick = rand() % n;
	board[free_cells[pick][0]][free_cells[pick][1]] = (rand() % 10 == 0) ? 4 : 2;
}

static void new_game(void) {
	memset(board, 0, sizeof(board));
	score = 0;
	over = false;
	add_tile();
	add_tile();
	draw();
}

// Slides one line towards index 0, joining equal neighbours once. Returns true
// if anything moved.
static bool slide_line(int line[N]) {
	int out[N] = {0};
	int n = 0;
	bool joined_last = false;
	for (int i = 0; i < N; i++) {
		if (!line[i]) {
			continue;
		}
		if (n > 0 && out[n - 1] == line[i] && !joined_last) {
			out[n - 1] *= 2;
			score += out[n - 1];
			joined_last = true;
		} else {
			out[n++] = line[i];
			joined_last = false;
		}
	}
	bool moved = memcmp(out, line, sizeof(out)) != 0;
	memcpy(line, out, sizeof(out));
	return moved;
}

static bool can_move(void) {
	for (int r = 0; r < N; r++) {
		for (int c = 0; c < N; c++) {
			if (!board[r][c]) {
				return true;
			}
			if (c + 1 < N && board[r][c] == board[r][c + 1]) {
				return true;
			}
			if (r + 1 < N && board[r][c] == board[r + 1][c]) {
				return true;
			}
		}
	}
	return false;
}

static void move(lv_dir_t dir) {
	if (over) {
		return;
	}
	bool moved = false;
	for (int i = 0; i < N; i++) {
		int line[N];
		for (int j = 0; j < N; j++) {
			int r = (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ? i : j;
			int c = (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ? j : i;
			if (dir == LV_DIR_RIGHT) {
				c = N - 1 - j;
			}
			if (dir == LV_DIR_BOTTOM) {
				r = N - 1 - j;
			}
			line[j] = board[r][c];
		}
		if (slide_line(line)) {
			moved = true;
		}
		for (int j = 0; j < N; j++) {
			int r = (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ? i : j;
			int c = (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) ? j : i;
			if (dir == LV_DIR_RIGHT) {
				c = N - 1 - j;
			}
			if (dir == LV_DIR_BOTTOM) {
				r = N - 1 - j;
			}
			board[r][c] = line[j];
		}
	}
	if (moved) {
		add_tile();
		if (score > best) {
			best = score;
			config_set_int("games", "best2048", best);
			config_save();
		}
		over = !can_move();
	}
	draw();
}

static lv_point_t press_point;
static bool pressing;

static void press_cb(lv_event_t *e) {
	(void)e;
	lv_indev_get_point(lv_indev_active(), &press_point);
	pressing = true;
}

// A swipe is read from where the finger went down and where it came up, rather
// than from the toolkit's gesture event, which a short flick does not always
// raise.
static lv_dir_t swipe_of(void) {
	if (!pressing) {
		return LV_DIR_NONE;
	}
	pressing = false;
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	int dx = p.x - press_point.x;
	int dy = p.y - press_point.y;
	if (abs(dx) < 40 && abs(dy) < 40) {
		return LV_DIR_NONE;
	}
	if (abs(dx) > abs(dy)) {
		return dx > 0 ? LV_DIR_RIGHT : LV_DIR_LEFT;
	}
	return dy > 0 ? LV_DIR_BOTTOM : LV_DIR_TOP;
}

static void release_cb(lv_event_t *e) {
	(void)e;
	lv_dir_t dir = swipe_of();
	if (dir != LV_DIR_NONE) {
		move(dir);
	}
}

static void new_cb(lv_event_t *e) {
	(void)e;
	new_game();
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	best = config_get_int("games", "best2048", 0);
	// The board's own colours follow light and dark too.
	lv_obj_set_style_bg_color(board_box, theme()->dark ? lv_color_make(32, 32, 35) : lv_color_make(190, 190, 198), 0);
	draw();
}

void game2048_init(gui_config_t *cfg) {
	lv_obj_add_style(game2048_screen, &theme_style_screen, 0);
	best = config_get_int("games", "best2048", 0);

	int board_px = N * TILE + (N + 1) * GAP;
	int left = (cfg->screen_width - board_px) / 2;
	int top = cfg->top_bar_height + 150;

	lv_obj_t *title = lv_label_create(game2048_screen);
	lv_label_set_text(title, "2048");
	lv_obj_set_style_text_font(title, &font_ui_36_bold, 0);
	lv_obj_add_style(title, &theme_style_text, 0);
	lv_obj_align(title, LV_ALIGN_TOP_LEFT, cfg->padding + 6, cfg->top_bar_height + cfg->padding + 52);

	score_label = lv_label_create(game2048_screen);
	lv_obj_set_style_text_font(score_label, &font_ui_24, 0);
	lv_obj_add_style(score_label, &theme_style_text_dim, 0);
	lv_obj_align(score_label, LV_ALIGN_TOP_LEFT, left, top - 44);

	lv_obj_t *board_obj = lv_obj_create(game2048_screen);
	lv_obj_remove_style_all(board_obj);
	lv_obj_set_size(board_obj, board_px, board_px);
	lv_obj_align(board_obj, LV_ALIGN_TOP_LEFT, left, top);
	lv_obj_set_style_radius(board_obj, 22, 0);
	board_box = board_obj;
	lv_obj_set_style_bg_color(board_obj, lv_color_make(32, 32, 35), 0);
	lv_obj_set_style_bg_opa(board_obj, LV_OPA_COVER, 0);
	lv_obj_remove_flag(board_obj, LV_OBJ_FLAG_SCROLLABLE);
	for (int r = 0; r < N; r++) {
		for (int c = 0; c < N; c++) {
			lv_obj_t *cell = lv_obj_create(board_obj);
			lv_obj_remove_style_all(cell);
			lv_obj_set_size(cell, TILE, TILE);
			lv_obj_set_pos(cell, GAP + c * (TILE + GAP), GAP + r * (TILE + GAP));
			lv_obj_set_style_radius(cell, 14, 0);
			lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
			lv_obj_remove_flag(cell, LV_OBJ_FLAG_CLICKABLE);
			cells[r][c] = cell;
			cell_labels[r][c] = lv_label_create(cell);
			lv_obj_center(cell_labels[r][c]);
		}
	}

	message = lv_label_create(game2048_screen);
	lv_label_set_text(message, "Game over");
	lv_obj_set_style_text_font(message, &font_ui_36_bold, 0);
	lv_obj_set_style_text_color(message, lv_color_make(255, 69, 58), 0);
	lv_obj_align(message, LV_ALIGN_TOP_MID, 0, top + board_px + 24);

	lv_obj_t *button = lv_obj_create(game2048_screen);
	lv_obj_remove_style_all(button);
	lv_obj_set_size(button, 200, 60);
	lv_obj_align(button, LV_ALIGN_BOTTOM_MID, 0, -40);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(button, theme()->accent, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_opa(button, LV_OPA_70, LV_STATE_PRESSED);
	lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t *label = lv_label_create(button);
	lv_label_set_text(label, "New game");
	lv_obj_set_style_text_font(label, &font_ui_26, 0);
	lv_obj_set_style_text_color(label, lv_color_white(), 0);
	lv_obj_center(label);
	lv_obj_add_event_cb(button, new_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_add_flag(game2048_screen, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(board_obj, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(game2048_screen, press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(game2048_screen, release_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(board_obj, press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(board_obj, release_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(game2048_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	srand((unsigned)time(NULL));
	new_game();
}
