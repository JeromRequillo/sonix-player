#include "snake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"

lv_obj_t *snake_screen;

#define COLS 18
#define ROWS 22
#define CELL 24
#define TICK_MS 150
#define MAX_LEN (COLS * ROWS)

typedef struct {
	int x;
	int y;
} point_t;

static point_t body[MAX_LEN]; // body[0] is the head
static int length;
static int dir_x = 1;
static int dir_y;
static int next_x = 1;
static int next_y;
static point_t food;
static int score;
static int best;
static bool running;
static bool over;
static lv_obj_t *cells[ROWS][COLS];
static lv_obj_t *score_label;
static lv_obj_t *message;
static lv_obj_t *board_box;
static lv_timer_t *timer;

// An empty square: a faint light on the dark board, a faint dark on the light.
static void paint_empty(int x, int y) {
	lv_obj_set_style_bg_color(cells[y][x], theme()->dark ? lv_color_white() : lv_color_black(), 0);
	lv_obj_set_style_bg_opa(cells[y][x], theme()->dark ? LV_OPA_10 : LV_OPA_10, 0);
}

static void paint(int x, int y, lv_color_t color, lv_opa_t opa) {
	lv_obj_set_style_bg_color(cells[y][x], color, 0);
	lv_obj_set_style_bg_opa(cells[y][x], opa, 0);
}

static void paint_all(void) {
	for (int y = 0; y < ROWS; y++) {
		for (int x = 0; x < COLS; x++) {
			paint_empty(x, y);
		}
	}
	for (int i = 0; i < length; i++) {
		paint(body[i].x, body[i].y, i == 0 ? lv_color_make(120, 240, 130) : lv_color_make(52, 199, 89), LV_OPA_COVER);
	}
	paint(food.x, food.y, lv_color_make(255, 69, 58), LV_OPA_COVER);
}

static void show_score(void) {
	char text[40];
	snprintf(text, sizeof(text), "Score %d   Best %d", score, best);
	lv_label_set_text(score_label, text);
}

static void place_food(void) {
	for (int tries = 0; tries < 1000; tries++) {
		point_t p = {rand() % COLS, rand() % ROWS};
		bool free_cell = true;
		for (int i = 0; i < length; i++) {
			if (body[i].x == p.x && body[i].y == p.y) {
				free_cell = false;
				break;
			}
		}
		if (free_cell) {
			food = p;
			return;
		}
	}
}

static void reset(void) {
	length = 3;
	for (int i = 0; i < length; i++) {
		body[i].x = COLS / 2 - i;
		body[i].y = ROWS / 2;
	}
	dir_x = next_x = 1;
	dir_y = next_y = 0;
	score = 0;
	over = false;
	running = false;
	place_food();
	paint_all();
	show_score();
	lv_label_set_text(message, "Swipe to start");
	lv_obj_set_hidden(message, false);
}

static void end_game(void) {
	running = false;
	over = true;
	if (score > best) {
		best = score;
		config_set_int("games", "bestsnake", best);
		config_save();
	}
	show_score();
	lv_label_set_text(message, "Game over - swipe to retry");
	lv_obj_set_hidden(message, false);
}

static void tick_cb(lv_timer_t *t) {
	(void)t;
	if (!running) {
		return;
	}
	dir_x = next_x;
	dir_y = next_y;
	point_t head = {body[0].x + dir_x, body[0].y + dir_y};
	if (head.x < 0 || head.x >= COLS || head.y < 0 || head.y >= ROWS) {
		end_game();
		return;
	}
	bool eating = head.x == food.x && head.y == food.y;
	int check = eating ? length : length - 1; // the tail steps aside unless we grow
	for (int i = 0; i < check; i++) {
		if (body[i].x == head.x && body[i].y == head.y) {
			end_game();
			return;
		}
	}
	if (!eating) {
		paint_empty(body[length - 1].x, body[length - 1].y);
	} else if (length < MAX_LEN) {
		length++;
		score += 10;
		show_score();
	}
	memmove(&body[1], &body[0], (size_t)(length - 1) * sizeof(point_t));
	body[0] = head;
	paint(body[1].x, body[1].y, lv_color_make(52, 199, 89), LV_OPA_COVER);
	paint(head.x, head.y, lv_color_make(120, 240, 130), LV_OPA_COVER);
	if (eating) {
		place_food();
		paint(food.x, food.y, lv_color_make(255, 69, 58), LV_OPA_COVER);
	}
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
	if (dir == LV_DIR_NONE) {
		return;
	}
	int dx = 0;
	int dy = 0;
	if (dir == LV_DIR_LEFT) dx = -1;
	else if (dir == LV_DIR_RIGHT) dx = 1;
	else if (dir == LV_DIR_TOP) dy = -1;
	else if (dir == LV_DIR_BOTTOM) dy = 1;
	else return;

	if (over) {
		reset();
	}
	if (dx == -dir_x && dy == -dir_y && (dx != 0 || dy != 0)) {
		return; // cannot turn straight back on itself
	}
	next_x = dx;
	next_y = dy;
	if (!running) {
		running = true;
		lv_obj_set_hidden(message, true);
	}
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	best = config_get_int("games", "bestsnake", 0);
	lv_obj_set_style_bg_color(board_box, theme()->dark ? lv_color_make(22, 22, 25) : lv_color_make(226, 226, 232), 0);
	reset();
	lv_timer_resume(timer);
}

static void left_cb(lv_event_t *e) {
	(void)e;
	running = false;
	lv_timer_pause(timer); // nothing ticks while the game is not on screen
}

void snake_init(gui_config_t *cfg) {
	lv_obj_add_style(snake_screen, &theme_style_screen, 0);
	best = config_get_int("games", "bestsnake", 0);

	int board_w = COLS * CELL;
	int board_h = ROWS * CELL;
	int left = (cfg->screen_width - board_w) / 2;
	int top = cfg->top_bar_height + 150;

	lv_obj_t *title = lv_label_create(snake_screen);
	lv_label_set_text(title, "Snake");
	lv_obj_set_style_text_font(title, &font_ui_36_bold, 0);
	lv_obj_add_style(title, &theme_style_text, 0);
	lv_obj_align(title, LV_ALIGN_TOP_LEFT, cfg->padding + 6, cfg->top_bar_height + cfg->padding + 52);

	score_label = lv_label_create(snake_screen);
	lv_obj_set_style_text_font(score_label, &font_ui_24, 0);
	lv_obj_add_style(score_label, &theme_style_text_dim, 0);
	lv_obj_align(score_label, LV_ALIGN_TOP_LEFT, left, top - 40);

	lv_obj_t *board = lv_obj_create(snake_screen);
	lv_obj_remove_style_all(board);
	lv_obj_set_size(board, board_w, board_h);
	lv_obj_align(board, LV_ALIGN_TOP_LEFT, left, top);
	lv_obj_set_style_radius(board, 16, 0);
	lv_obj_set_style_clip_corner(board, true, 0);
	board_box = board;
	lv_obj_set_style_bg_color(board, lv_color_make(22, 22, 25), 0);
	lv_obj_set_style_bg_opa(board, LV_OPA_COVER, 0);
	lv_obj_remove_flag(board, LV_OBJ_FLAG_SCROLLABLE);
	for (int y = 0; y < ROWS; y++) {
		for (int x = 0; x < COLS; x++) {
			lv_obj_t *cell = lv_obj_create(board);
			lv_obj_remove_style_all(cell);
			lv_obj_set_size(cell, CELL - 2, CELL - 2);
			lv_obj_set_pos(cell, x * CELL + 1, y * CELL + 1);
			lv_obj_set_style_radius(cell, 6, 0);
			lv_obj_remove_flag(cell, LV_OBJ_FLAG_CLICKABLE);
			cells[y][x] = cell;
		}
	}

	message = lv_label_create(snake_screen);
	lv_obj_set_style_text_font(message, &font_ui_26, 0);
	lv_obj_add_style(message, &theme_style_text, 0);
	lv_obj_align(message, LV_ALIGN_TOP_MID, 0, top + board_h + 24);

	lv_obj_add_flag(snake_screen, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_flag(board, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_add_event_cb(snake_screen, press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(snake_screen, release_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(board, press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(board, release_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(snake_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	lv_obj_add_event_cb(snake_screen, left_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);
	srand((unsigned)time(NULL));
	timer = lv_timer_create(tick_cb, TICK_MS, NULL);
	lv_timer_pause(timer);
	reset();
}
