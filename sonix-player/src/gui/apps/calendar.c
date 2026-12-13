#include "calendar.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <time.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"

lv_obj_t *calendar_screen;
lv_obj_t *calendar_add_screen;

// ---- Events: one line each in the Calendar folder on the card, "date|text" ----

#define MAX_EVENTS 500
#define KEYBOARD_H 330

typedef struct {
	int year;
	int month; // 0-11
	int day;
	char text[96];
} event_t;

static event_t events[MAX_EVENTS];
static int event_count;
static char events_path[300];
static gui_config_t *config;
static lv_obj_t *events_group;
static lv_obj_t *add_field;
static keyboard_t *add_keyboard;
static bool coming_back;

static void load_events(void) {
	event_count = 0;
	FILE *f = fopen(events_path, "r");
	if (!f) {
		return;
	}
	char line[160];
	while (event_count < MAX_EVENTS && fgets(line, sizeof(line), f)) {
		int y, m, d;
		char *bar = strchr(line, '|');
		if (!bar || sscanf(line, "%d-%d-%d", &y, &m, &d) != 3) {
			continue;
		}
		size_t n = strlen(bar + 1);
		while (n > 0 && (bar[n] == '\n' || bar[n] == '\r')) {
			bar[n--] = '\0';
		}
		event_t *e = &events[event_count++];
		e->year = y;
		e->month = m - 1;
		e->day = d;
		snprintf(e->text, sizeof(e->text), "%s", bar + 1);
	}
	fclose(f);
}

static void save_events(void) {
	FILE *f = fopen(events_path, "w");
	if (!f) {
		return;
	}
	for (int i = 0; i < event_count; i++) {
		fprintf(f, "%04d-%02d-%02d|%s\n", events[i].year, events[i].month + 1, events[i].day, events[i].text);
	}
	fclose(f);
}

static bool has_event(int year, int month, int day) {
	for (int i = 0; i < event_count; i++) {
		if (events[i].year == year && events[i].month == month && events[i].day == day) {
			return true;
		}
	}
	return false;
}

static lv_obj_t *month_label;
static lv_obj_t *grid;
static int shown_year;
static int shown_month; // 0-11
static int selected_day;
static int cell_w;
static lv_obj_t *day_circle[32]; // 1..31: the ring that marks the chosen day
static lv_obj_t *day_label[32];
static bool day_is_today[32];
static int styled_selected;

static const char *const MONTHS[12] = {"January", "February", "March", "April", "May", "June",
									   "July", "August", "September", "October", "November", "December"};
static const char *const WEEKDAYS[7] = {"S", "M", "T", "W", "T", "F", "S"};

static int days_in_month(int year, int month) {
	static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
	return days[month] + (month == 1 && leap ? 1 : 0);
}

// 0 = Sunday, for the first of the month.
static int first_weekday(int year, int month) {
	struct tm t;
	memset(&t, 0, sizeof(t));
	t.tm_year = year - 1900;
	t.tm_mon = month;
	t.tm_mday = 1;
	t.tm_hour = 12;
	mktime(&t);
	return t.tm_wday;
}

static void today_parts(int *year, int *month, int *day) {
	time_t now = time(NULL);
	struct tm local;
	localtime_r(&now, &local);
	*year = local.tm_year + 1900;
	*month = local.tm_mon;
	*day = local.tm_mday;
}

// Colours of one day's ring: red for today, a soft ring for the chosen day.
static void style_day(int day) {
	if (day < 1 || day > 31 || !day_circle[day]) {
		return;
	}
	bool selected = day == selected_day;
	if (day_is_today[day]) {
		lv_obj_set_style_bg_color(day_circle[day], lv_color_make(255, 59, 48), 0);
		lv_obj_set_style_bg_opa(day_circle[day], LV_OPA_COVER, 0);
		lv_obj_set_style_text_color(day_label[day], lv_color_white(), 0);
	} else {
		lv_obj_set_style_bg_color(day_circle[day], theme()->text_primary, 0);
		lv_obj_set_style_bg_opa(day_circle[day], selected ? LV_OPA_20 : LV_OPA_TRANSP, 0);
		lv_obj_set_style_text_color(day_label[day], theme()->text_primary, 0);
	}
}

// Moving the choice touches two days, not the whole month.
static void select_day(int day) {
	int previous = styled_selected;
	selected_day = day;
	styled_selected = day;
	style_day(previous);
	style_day(day);
}

// The month's grid, made once per month: 42 cells is a lot of objects to throw
// away and make again at every tap, which is what made the page slow.
static void rebuild(void) {
	char text[48];
	snprintf(text, sizeof(text), "%s %d", tr(MONTHS[shown_month]), shown_year);
	lv_label_set_text(month_label, text);
	lv_obj_clean(grid);
	memset(day_circle, 0, sizeof(day_circle));
	memset(day_label, 0, sizeof(day_label));
	memset(day_is_today, 0, sizeof(day_is_today));

	int ty, tm, td;
	today_parts(&ty, &tm, &td);
	bool this_month = ty == shown_year && tm == shown_month;

	for (int i = 0; i < 7; i++) {
		lv_obj_t *head = lv_label_create(grid);
		lv_label_set_text(head, WEEKDAYS[i]);
		lv_obj_set_width(head, cell_w);
		lv_obj_set_style_text_align(head, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_font(head, &font_ui_20, 0);
		lv_obj_add_style(head, &theme_style_text_dim, 0);
	}

	int offset = first_weekday(shown_year, shown_month);
	int days = days_in_month(shown_year, shown_month);
	for (int cell = 0; cell < 42; cell++) {
		int day = cell - offset + 1;
		lv_obj_t *box = lv_obj_create(grid);
		lv_obj_remove_style_all(box);
		lv_obj_set_size(box, cell_w, 64);
		lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
		if (day < 1 || day > days) {
			lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
			continue;
		}
		lv_obj_t *circle = lv_obj_create(box);
		lv_obj_remove_style_all(circle);
		lv_obj_set_size(circle, 52, 52);
		lv_obj_center(circle);
		lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
		lv_obj_remove_flag(circle, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_remove_flag(circle, LV_OBJ_FLAG_CLICKABLE); // a tap lands on the cell, always

		lv_obj_t *label = lv_label_create(circle);
		snprintf(text, sizeof(text), "%d", day);
		lv_label_set_text(label, text);
		lv_obj_set_style_text_font(label, &font_ui_26, 0);
		lv_obj_center(label);

		if (has_event(shown_year, shown_month, day)) {
			lv_obj_t *dot = lv_obj_create(box);
			lv_obj_remove_style_all(dot);
			lv_obj_set_size(dot, 7, 7);
			lv_obj_align(dot, LV_ALIGN_BOTTOM_MID, 0, 0);
			lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
			lv_obj_set_style_bg_color(dot, theme()->accent, 0);
			lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
			lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE);
		}

		lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_event_bubble(box, true);
		lv_obj_set_user_data(box, (void *)(intptr_t)day);

		day_circle[day] = circle;
		day_label[day] = label;
		day_is_today[day] = this_month && day == td;
		style_day(day);
	}
	styled_selected = selected_day;
	style_day(selected_day);
}

static void rebuild_events(void);

static void day_cb(lv_event_t *e) {
	lv_obj_t *target = lv_event_get_target_obj(e);
	while (target && lv_obj_get_parent(target) != grid) {
		target = lv_obj_get_parent(target);
	}
	if (!target) {
		return;
	}
	int day = (int)(intptr_t)lv_obj_get_user_data(target);
	if (day >= 1 && day != selected_day) {
		select_day(day);
		rebuild_events();
	}
}

static void step(int delta) {
	shown_month += delta;
	if (shown_month < 0) {
		shown_month = 11;
		shown_year--;
	} else if (shown_month > 11) {
		shown_month = 0;
		shown_year++;
	}
	selected_day = 0;
	rebuild();
	rebuild_events();
}

static void prev_cb(lv_event_t *e) {
	(void)e;
	step(-1);
}

static void next_cb(lv_event_t *e) {
	(void)e;
	step(1);
}

static void go_today(void) {
	int d;
	today_parts(&shown_year, &shown_month, &d);
	selected_day = d;
	rebuild();
	rebuild_events();
}

static void today_cb(lv_event_t *e) {
	(void)e;
	go_today();
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	load_events();
	if (coming_back) {
		coming_back = false; // back from adding an event: stay on the day
		rebuild();
		rebuild_events();
		return;
	}
	go_today();
}

static lv_obj_t *nav_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb) {
	lv_obj_t *button = lv_obj_create(parent);
	lv_obj_remove_style_all(button);
	lv_obj_set_size(button, 64, 56);
	lv_obj_set_style_opa(button, LV_OPA_50, LV_STATE_PRESSED);
	lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t *label = lv_label_create(button);
	lv_label_set_text(label, text);
	lv_obj_set_style_text_font(label, &font_ui_36_bold, 0);
	lv_obj_set_style_text_color(label, theme()->accent, 0);
	lv_obj_center(label);
	lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, NULL);
	return button;
}

static void delete_event_cb(lv_event_t *e) {
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (index < 0 || index >= event_count) {
		return;
	}
	memmove(&events[index], &events[index + 1], (size_t)(event_count - index - 1) * sizeof(event_t));
	event_count--;
	save_events();
	rebuild();
	rebuild_events();
}

static void add_event_cb(lv_event_t *e) {
	(void)e;
	lv_textarea_set_text(add_field, "");
	keyboard_reset(add_keyboard);
	switch_screen(calendar_add_screen);
}

static lv_obj_t *event_row(lv_obj_t *group, const char *text, int index, bool last) {
	lv_obj_t *row = lv_obj_create(group);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), 72);
	lv_obj_set_style_pad_hor(row, 20, 0);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *label = lv_label_create(row);
	lv_label_set_text(label, text);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_width(label, lv_pct(78));
	lv_obj_set_style_text_font(label, &font_ui_26, 0);
	if (index < 0) {
		lv_obj_set_style_text_color(label, theme()->accent, 0);
	} else {
		lv_obj_add_style(label, &theme_style_text, 0);
	}
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

	if (index >= 0) {
		lv_obj_t *bin = lv_obj_create(row);
		lv_obj_remove_style_all(bin);
		lv_obj_set_size(bin, 56, 56);
		lv_obj_align(bin, LV_ALIGN_RIGHT_MID, 12, 0);
		lv_obj_set_style_opa(bin, LV_OPA_50, LV_STATE_PRESSED);
		lv_obj_remove_flag(bin, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_t *icon = lv_image_create(bin);
		lv_image_set_src(icon, &icon_trash);
		lv_obj_set_style_image_recolor(icon, lv_color_make(255, 69, 58), 0);
		lv_obj_set_style_image_recolor_opa(icon, LV_OPA_COVER, 0);
		lv_obj_center(icon);
		lv_obj_add_event_cb(bin, delete_event_cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
	} else {
		lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_style_opa(row, LV_OPA_60, LV_STATE_PRESSED);
		lv_obj_add_event_cb(row, add_event_cb, LV_EVENT_CLICKED, NULL);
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
	return row;
}

// What is on the chosen day, and a row to add something.
static void rebuild_events(void) {
	if (!events_group) {
		return;
	}
	lv_obj_clean(events_group);
	if (selected_day < 1) {
		lv_obj_set_hidden(events_group, true);
		return;
	}
	lv_obj_set_hidden(events_group, false);
	for (int i = 0; i < event_count; i++) {
		if (events[i].year == shown_year && events[i].month == shown_month && events[i].day == selected_day) {
			event_row(events_group, events[i].text, i, false);
		}
	}
	event_row(events_group, tr("Add event"), -1, true);
}

// ---- The page where an event is typed ----

static void add_done_cb(lv_event_t *e) {
	(void)e;
	const char *text = lv_textarea_get_text(add_field);
	bool empty = true;
	for (const char *c = text; *c; c++) {
		if (*c != ' ') {
			empty = false;
			break;
		}
	}
	if (!empty && event_count < MAX_EVENTS && selected_day >= 1) {
		event_t *ev = &events[event_count++];
		ev->year = shown_year;
		ev->month = shown_month;
		ev->day = selected_day;
		snprintf(ev->text, sizeof(ev->text), "%s", text);
		save_events();
	}
	coming_back = true;
	switch_screen_return_to(calendar_screen);
}

static void build_add_page(gui_config_t *cfg) {
	lv_obj_add_style(calendar_add_screen, &theme_style_screen, 0);

	lv_obj_t *title = lv_label_create(calendar_add_screen);
	lv_label_set_text(title, tr("New event"));
	lv_obj_add_style(title, &theme_style_text, 0);
	lv_obj_set_style_text_font(title, &font_ui_36_bold, 0);
	lv_obj_align(title, LV_ALIGN_TOP_LEFT, cfg->padding + 6, cfg->top_bar_height + cfg->padding + 52);

	add_field = lv_textarea_create(calendar_add_screen);
	lv_textarea_set_one_line(add_field, true);
	lv_textarea_set_max_length(add_field, 90);
	lv_textarea_set_placeholder_text(add_field, tr("Event"));
	lv_obj_set_size(add_field, cfg->screen_width - 2 * cfg->padding, 68);
	lv_obj_align(add_field, LV_ALIGN_TOP_LEFT, cfg->padding, cfg->top_bar_height + cfg->padding + 130);
	lv_obj_add_style(add_field, &theme_style_card, 0);
	lv_obj_set_style_radius(add_field, 16, 0);
	lv_obj_set_style_border_width(add_field, 0, 0);
	lv_obj_set_style_text_font(add_field, &font_ui_28, 0);
	lv_obj_add_style(add_field, &theme_style_text, 0);
	lv_obj_add_style(add_field, &theme_style_text_dim, LV_PART_TEXTAREA_PLACEHOLDER);
	keyboard_style_caret(add_field);

	add_keyboard = keyboard_create(calendar_add_screen, cfg->screen_width, KEYBOARD_H, add_field, NULL, tr("Done"), add_done_cb, NULL);
	lv_obj_align(keyboard_obj(add_keyboard), LV_ALIGN_BOTTOM_MID, 0, 0);
	keyboard_set_visible(add_keyboard, true);
}

void calendar_init(gui_config_t *cfg) {
	config = cfg;
	char folder[300];
	snprintf(folder, sizeof(folder), "%s/Calendar", cfg->sd_root_path ? cfg->sd_root_path : ".");
	mkdir(folder, 0755);
	snprintf(events_path, sizeof(events_path), "%s/events.txt", folder);
	load_events();

	lv_obj_t *container = settingsrow_page(calendar_screen, cfg, "Calendar");
	lv_obj_add_flag(container, LV_OBJ_FLAG_USER_4);

	int width = cfg->screen_width - 2 * cfg->padding;
	cell_w = width / 7;

	lv_obj_t *bar = lv_obj_create(container);
	lv_obj_remove_style_all(bar);
	lv_obj_set_size(bar, width, 60);
	lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	nav_button(bar, "‹", prev_cb);
	month_label = lv_label_create(bar);
	lv_obj_set_style_text_font(month_label, &font_ui_28, 0);
	lv_obj_add_style(month_label, &theme_style_text, 0);
	nav_button(bar, "›", next_cb);

	grid = lv_obj_create(container);
	lv_obj_remove_style_all(grid);
	lv_obj_set_size(grid, width, LV_SIZE_CONTENT);
	lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_row(grid, 0, 0);
	lv_obj_set_style_pad_column(grid, 0, 0);
	lv_obj_add_event_cb(grid, day_cb, LV_EVENT_CLICKED, NULL);

	events_group = lv_obj_create(container);
	lv_obj_remove_style_all(events_group);
	lv_obj_set_width(events_group, width);
	lv_obj_set_height(events_group, LV_SIZE_CONTENT);
	lv_obj_add_style(events_group, &theme_style_card, 0);
	lv_obj_set_style_radius(events_group, 16, 0);
	lv_obj_set_style_clip_corner(events_group, true, 0);
	lv_obj_add_flag(events_group, LV_OBJ_FLAG_USER_3);
	lv_obj_set_flex_flow(events_group, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(events_group, LV_OBJ_FLAG_SCROLLABLE);

	lv_obj_t *today = nav_button(container, "Today", today_cb);
	lv_obj_set_width(today, 140);
	lv_obj_t *today_label = lv_obj_get_child(today, 0);
	lv_obj_set_style_text_font(today_label, &font_ui_26, 0);
	lv_label_set_text(today_label, tr("Today"));

	lv_obj_add_event_cb(calendar_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	build_add_page(cfg);
	go_today();
}