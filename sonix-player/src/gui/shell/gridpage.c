#include "gridpage.h"

#include <stdlib.h>
#include <string.h>

#include "lvgl/lvgl.h"

#include "src/gui/nowplaying/coverflow.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/homesearch.h"
#include "src/gui/shell/homewidget.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/wallpaper.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/device/usb.h"

#define GRID_GAP 14
#define TILE_RADIUS 22 // iOS app-icon corner radius

static void unavailable_cb(lv_event_t *e) {
	if (player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active()) {
		return; // this was a swipe across the tile, not a tap on it
	}

	const char *label = lv_event_get_user_data(e);
	char message[160];

	// tr() on the way in as well: what is stored on the tile is the tag, and
	// the message has to name the tile the way the tile does.
	lv_snprintf(message, sizeof(message), tr("grid_not_yet_available"), tr(label));
	gui_notify_popup(message);
}

static void action_cb(lv_event_t *e) {
	if (player_sheet_drag_active() || switcher_back_drag_active() || coverflow_drag_active()) {
		return; // a swipe, not a tap
	}

	void (*action)(void) = (void (*)(void))lv_event_get_user_data(e);
	action();
}

// The two children add_tile() puts on every tile, in the order it makes them.
#define TILE_ICON_CHILD 0
#define TILE_LABEL_CHILD 1

void gridpage_set_tile(lv_obj_t *grid, int index, const lv_image_dsc_t *icon, const char *label) {
	if (!grid || index < 0 || lv_obj_get_child_count(grid) == 0 ||
		index >= (int)lv_obj_get_child_count(lv_obj_get_child(grid, 0))) {
		return;
	}
	lv_obj_t *group = lv_obj_get_child(grid, 0);
	lv_obj_t *tile = group ? lv_obj_get_child(group, index) : NULL;
	if (!tile) {
		return;
	}
	if (icon) {
		lv_image_set_src(lv_obj_get_child(tile, TILE_ICON_CHILD), icon);
	}
	if (label) {
		lv_label_set_text(lv_obj_get_child(tile, TILE_LABEL_CHILD), tr(label));
	}
}

#define ROW_H 78
#define ROW_ICON 48
#define ROW_INSET 78 // where the hairline between two rows starts: past the icon

// One entry as a row of an inset list, as on a phone: the coloured icon, the
// name, and a chevron. `width` is the list's width; the last row has no line
// under it.
static void add_tile(lv_obj_t *list, const grid_entry_t *entry, int width, bool last) {
	lv_obj_t *tile = lv_btn_create(list);
	lv_obj_remove_style_all(tile);
	lv_obj_set_size(tile, lv_pct(100), ROW_H);
	lv_obj_add_style(tile, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_set_style_pad_hor(tile, 16, 0);
	lv_obj_set_style_pad_column(tile, 16, 0);
	lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_scrollable(tile, false);

	// Presses bubble up to the page so a swipe can start on a row: the whole
	// page has to be draggable, not just the gaps between the rows.
	lv_obj_set_event_bubble(tile, true);

	// The artwork keeps its own colours, so unlike the interface glyphs it is
	// not run through the theme's recolour.
	lv_obj_t *icon = lv_image_create(tile);
	lv_image_set_src(icon, entry->icon);
	lv_obj_set_size(icon, ROW_ICON, ROW_ICON);
	lv_image_set_inner_align(icon, LV_IMAGE_ALIGN_STRETCH);
	lv_image_set_antialias(icon, true);

	lv_obj_t *label = lv_label_create(tile);
	lv_label_set_text(label, tr(entry->label));
	lv_obj_add_style(label, &theme_style_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_26, 0);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_flex_grow(label, 1);

	lv_obj_t *chevron = lv_image_create(tile);
	lv_image_set_src(chevron, &icon_chevron_right);
	lv_obj_set_style_image_recolor(chevron, theme()->text_secondary, 0);
	lv_obj_set_style_image_recolor_opa(chevron, LV_OPA_COVER, 0);

	if (!last) {
		lv_obj_t *line = lv_obj_create(tile);
		lv_obj_remove_style_all(line);
		lv_obj_add_flag(line, LV_OBJ_FLAG_FLOATING);
		lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_size(line, width - ROW_INSET, 1);
		lv_obj_add_style(line, &theme_style_hairline, 0);
		lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, ROW_INSET - 16, 0);
	}

	if (entry->target) {
		lv_obj_add_event_cb(tile, switch_screen_cb, LV_EVENT_CLICKED, *entry->target);
	} else if (entry->action) {
		lv_obj_add_event_cb(tile, action_cb, LV_EVENT_CLICKED, (void *)entry->action);
	} else {
		lv_obj_add_event_cb(tile, unavailable_cb, LV_EVENT_CLICKED, (void *)entry->label);
		lv_obj_set_style_opa(icon, LV_OPA_40, 0);
		lv_obj_add_style(label, &theme_style_text_dim, 0);
	}
}

// ---- Home screen (iOS springboard) ----

#define HOME_ICON 92 // app icon size in px (the icons are made at exactly this size)
#define HOME_LABEL_GAP 6
#define HOME_ROW_GAP 14
#define HOME_PAGE_TOP 6
#define HOME_DOCK_H 112
#define HOME_DOCK_MARGIN 14
#define HOME_DOTS_H 10
#define HOME_PILL_H 40
#define HOME_MAX_PAGES 4
#define HOME_SNAP_MS 120
#define HOME_EDGE_PX 40
#define HOME_EDGE_HOLD_MS 450

static lv_obj_t *home_screen;
static lv_obj_t *home_pager;
static lv_obj_t *home_dots;
static lv_obj_t *home_dock;
static lv_obj_t *home_pages[HOME_MAX_PAGES];
static int home_page_total;
static int home_cols = 4;
static int home_rows = 4;
static int home_side;
static int home_cell_w;
static int home_dock_cap;
static int home_page_cap[HOME_MAX_PAGES];
static int home_start_page;
static bool home_snapping;
static home_layout_cb_t home_on_change;

static struct {
	bool active;
	lv_obj_t *cell;
	lv_obj_t *origin;
	int origin_index;
	uint32_t edge_since;
} home_drag;

static int home_current_page(void) {
	int w = lv_obj_get_width(home_pager);
	int page = w > 0 ? (lv_obj_get_scroll_x(home_pager) + w / 2) / w : 0;
	if (page < 0) {
		page = 0;
	}
	if (page >= home_page_total) {
		page = home_page_total - 1;
	}
	return page;
}

static void home_update_dots(void) {
	if (!home_pager || !home_dots) {
		return;
	}
	int page = home_current_page();
	uint32_t n = lv_obj_get_child_count(home_dots);
	for (uint32_t i = 0; i < n; i++) {
		lv_obj_set_style_bg_opa(lv_obj_get_child(home_dots, i), (int)i == page ? LV_OPA_COVER : LV_OPA_40, 0);
	}
}

// ---- Paging: one page per swipe, settled by a short animation of our own ----

static void home_scroll_exec_cb(void *var, int32_t v) { lv_obj_scroll_to_x(var, v, LV_ANIM_OFF); }

static void home_snap_done_cb(lv_anim_t *a) {
	(void)a;
	home_snapping = false;
	home_update_dots();
}

// A finger down again ends any settling still going and takes over from the
// page it is on.
static void home_pressed_cb(lv_event_t *e) {
	(void)e;
	lv_anim_delete(home_pager, home_scroll_exec_cb);
	home_snapping = false;
	home_start_page = home_current_page();
}

static void home_goto_page(int page) {
	if (page < 0) {
		page = 0;
	}
	if (page >= home_page_total) {
		page = home_page_total - 1;
	}
	int w = lv_obj_get_width(home_pager);
	int from = lv_obj_get_scroll_x(home_pager);
	lv_anim_delete(home_pager, home_scroll_exec_cb);
	if (from == page * w) {
		home_snapping = false;
		return;
	}
	home_snapping = true;
	lv_anim_t a;
	lv_anim_init(&a);
	lv_anim_set_var(&a, home_pager);
	lv_anim_set_exec_cb(&a, home_scroll_exec_cb);
	lv_anim_set_values(&a, from, page * w);
	lv_anim_set_duration(&a, HOME_SNAP_MS);
	lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
	lv_anim_set_completed_cb(&a, home_snap_done_cb);
	lv_anim_start(&a);
}

static void home_scroll_begin_cb(lv_event_t *e) {
	(void)e;
	if (home_snapping) {
		return;
	}
	lv_anim_delete(home_pager, home_scroll_exec_cb);
	home_start_page = home_current_page();
}

static void home_scroll_end_cb(lv_event_t *e) {
	(void)e;
	if (home_snapping) {
		return; // scroll_to sends these too; only a finger's scroll counts
	}
	int w = lv_obj_get_width(home_pager);
	int moved = lv_obj_get_scroll_x(home_pager) - home_start_page * w;
	int target = home_start_page;
	if (moved > w / 8) {
		target++;
	} else if (moved < -w / 8) {
		target--;
	}
	home_goto_page(target);
}

static void home_scroll_cb(lv_event_t *e) {
	(void)e;
	home_update_dots();
}

// ---- Icons ----

static void home_style_cell(lv_obj_t *cell, bool in_dock) {
	lv_obj_set_width(cell, in_dock ? HOME_ICON + 8 : home_cell_w);
	if (lv_obj_get_child_count(cell) > 1) {
		lv_obj_set_hidden(lv_obj_get_child(cell, 1), in_dock);
	}
}

static void home_open(lv_obj_t *cell) {
	const grid_entry_t *entry = lv_obj_get_user_data(cell);
	if (entry->target) {
		switch_screen(*entry->target);
	} else if (entry->action) {
		entry->action();
	} else {
		char message[160];
		lv_snprintf(message, sizeof(message), tr("grid_not_yet_available"), tr(entry->label));
		gui_notify_popup(message);
	}
}

// Every app tag on the dock and on each page, as the config keeps them.
static void home_report_layout(void) {
	if (!home_on_change) {
		return;
	}
	static char dock_csv[256];
	static char page_csv[HOME_MAX_PAGES][256];
	const char *pages[HOME_MAX_PAGES];

	dock_csv[0] = '\0';
	for (uint32_t i = 0; i < lv_obj_get_child_count(home_dock); i++) {
		const grid_entry_t *entry = lv_obj_get_user_data(lv_obj_get_child(home_dock, i));
		size_t used = strlen(dock_csv);
		lv_snprintf(dock_csv + used, sizeof(dock_csv) - used, "%s%s", i ? "," : "", entry->label);
	}
	for (int p = 0; p < home_page_total; p++) {
		page_csv[p][0] = '\0';
		for (uint32_t i = 0; i < lv_obj_get_child_count(home_pages[p]); i++) {
			const grid_entry_t *entry = lv_obj_get_user_data(lv_obj_get_child(home_pages[p], i));
			size_t used = strlen(page_csv[p]);
			lv_snprintf(page_csv[p] + used, sizeof(page_csv[p]) - used, "%s%s", i ? "," : "", entry->label);
		}
		pages[p] = page_csv[p];
	}
	home_on_change(dock_csv, pages, home_page_total);
}

// ---- Picking an icon up and putting it down ----

static void home_drag_follow(lv_obj_t *cell) {
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	lv_obj_set_pos(cell, p.x - lv_obj_get_width(cell) / 2, p.y - HOME_ICON / 2 - 10);

	// Held against a side edge, the page turns so the icon can cross over.
	int sw = lv_obj_get_width(home_pager);
	int dir = p.x < HOME_EDGE_PX ? -1 : (p.x > sw - HOME_EDGE_PX ? 1 : 0);
	if (dir == 0) {
		home_drag.edge_since = 0;
		return;
	}
	uint32_t now = lv_tick_get();
	if (home_drag.edge_since == 0) {
		home_drag.edge_since = now;
	} else if (now - home_drag.edge_since > HOME_EDGE_HOLD_MS) {
		home_goto_page(home_current_page() + dir);
		home_drag.edge_since = 0;
	}
}

static void home_drag_begin(lv_obj_t *cell) {
	home_drag.active = true;
	home_drag.cell = cell;
	home_drag.origin = lv_obj_get_parent(cell);
	home_drag.origin_index = (int)lv_obj_get_index(cell);
	home_drag.edge_since = 0;

	lv_obj_remove_flag(home_pager, LV_OBJ_FLAG_SCROLLABLE); // this press is not a swipe
	lv_obj_set_parent(cell, home_screen);
	lv_obj_add_flag(cell, LV_OBJ_FLAG_FLOATING);
	lv_obj_set_style_opa(cell, LV_OPA_80, 0);
	lv_obj_move_foreground(cell);
	home_style_cell(cell, false);
	home_drag_follow(cell);
}

static void home_put(lv_obj_t *cell, lv_obj_t *container, int index) {
	lv_obj_set_parent(cell, container);
	lv_obj_remove_flag(cell, LV_OBJ_FLAG_FLOATING);
	int count = (int)lv_obj_get_child_count(container);
	if (index < 0 || index > count - 1) {
		index = count - 1;
	}
	lv_obj_move_to_index(cell, index);
	home_style_cell(cell, container == home_dock);
}

static void home_drag_end(void) {
	lv_obj_t *cell = home_drag.cell;
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);

	lv_obj_t *container;
	int cap;
	int index;
	lv_area_t dock_area;
	lv_obj_get_coords(home_dock, &dock_area);

	if (p.y > dock_area.y1 - 24) {
		container = home_dock;
		cap = home_dock_cap;
		int w = lv_area_get_width(&dock_area);
		index = (p.x - dock_area.x1) * home_dock_cap / (w > 0 ? w : 1);
	} else {
		int page = home_current_page();
		container = home_pages[page];
		cap = home_page_cap[page];
		lv_area_t grid_area;
		lv_obj_get_coords(container, &grid_area);
		int cell_h = HOME_ICON + HOME_LABEL_GAP + 26 + HOME_ROW_GAP;
		int rows = cap / home_cols;
		int col = (p.x - grid_area.x1) / (home_cell_w > 0 ? home_cell_w : 1);
		int row = (p.y - grid_area.y1) / cell_h;
		col = col < 0 ? 0 : (col >= home_cols ? home_cols - 1 : col);
		row = row < 0 ? 0 : (row >= rows ? rows - 1 : row);
		index = row * home_cols + col;
	}

	// The picked-up icon left its old place when it was lifted, so a place that
	// is still full is a swap: whoever sat on the drop spot goes to the old one.
	int count = (int)lv_obj_get_child_count(container);
	if (index > count) {
		index = count;
	}
	lv_obj_t *displaced = NULL;
	if (container != home_drag.origin && count >= cap && count > 0) {
		displaced = lv_obj_get_child(container, index < count ? index : count - 1);
	}

	lv_obj_set_style_opa(cell, LV_OPA_COVER, 0);
	lv_obj_remove_local_style_prop(cell, LV_STYLE_OPA, 0);
	home_put(cell, container, index);
	if (displaced) {
		home_put(displaced, home_drag.origin, home_drag.origin_index);
	}

	lv_obj_add_flag(home_pager, LV_OBJ_FLAG_SCROLLABLE);
	home_drag.active = false;
	home_drag.cell = NULL;
	home_report_layout();
}

// If the page is left while an icon is held up (the screen going off, say), it
// goes back where it came from, so it is not left floating over the next visit.
static void home_screen_left_cb(lv_event_t *e) {
	(void)e;
	if (!home_drag.active) {
		return;
	}
	lv_obj_t *cell = home_drag.cell;
	lv_obj_set_style_opa(cell, LV_OPA_COVER, 0);
	lv_obj_remove_local_style_prop(cell, LV_STYLE_OPA, 0);
	home_put(cell, home_drag.origin, home_drag.origin_index);
	lv_obj_add_flag(home_pager, LV_OBJ_FLAG_SCROLLABLE);
	home_drag.active = false;
	home_drag.cell = NULL;
}

static void home_cell_event_cb(lv_event_t *e) {
	lv_obj_t *cell = lv_event_get_target_obj(e);
	switch (lv_event_get_code(e)) {
	case LV_EVENT_SHORT_CLICKED:
		if (!player_sheet_drag_active() && !switcher_back_drag_active() && !coverflow_drag_active() && !home_drag.active) {
			home_open(cell);
		}
		break;
	case LV_EVENT_LONG_PRESSED:
		if (!home_drag.active && !player_sheet_drag_active() && !switcher_back_drag_active()) {
			home_drag_begin(cell);
		}
		break;
	case LV_EVENT_PRESSING:
		if (home_drag.active && home_drag.cell == cell) {
			home_drag_follow(cell);
		}
		break;
	case LV_EVENT_RELEASED:
	case LV_EVENT_PRESS_LOST:
		if (home_drag.active && home_drag.cell == cell) {
			home_drag_end();
		}
		break;
	default:
		break;
	}
}

static lv_obj_t *add_home_icon(lv_obj_t *parent, const grid_entry_t *entry, bool in_dock) {
	lv_obj_t *cell = lv_btn_create(parent);
	lv_obj_remove_style_all(cell);
	lv_obj_set_height(cell, LV_SIZE_CONTENT);
	lv_obj_set_style_opa(cell, LV_OPA_70, LV_STATE_PRESSED);
	lv_obj_set_event_bubble(cell, true);
	lv_obj_set_flex_flow(cell, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_gap(cell, HOME_LABEL_GAP, 0);
	lv_obj_set_scrollable(cell, false);
	lv_obj_set_user_data(cell, (void *)entry);

	lv_obj_t *icon = lv_image_create(cell);
	lv_image_set_src(icon, entry->icon);
	if (!entry->target && !entry->action) {
		lv_obj_set_style_opa(icon, LV_OPA_40, 0);
	}

	lv_obj_t *label = lv_label_create(cell);
	lv_label_set_text(label, tr(entry->label));
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_style_text_font(label, &font_ui_18, 0);
	lv_obj_set_style_text_color(label, lv_color_white(), 0);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);

	lv_obj_add_event_cb(cell, home_cell_event_cb, LV_EVENT_ALL, NULL);
	home_style_cell(cell, in_dock);
	return cell;
}

lv_obj_t *gridpage_build_home(lv_obj_t *screen, gui_config_t *cfg, const grid_entry_t *const *dock, int dock_count,
							  const grid_entry_t *const *const *pages, const int *page_counts, int page_count, int columns,
							  home_layout_cb_t on_change, bool now_playing_widget) {
	lv_obj_add_style(screen, &theme_style_screen, 0);

	// The wallpaper: a deep indigo fading to near-black, whatever the theme.
	wallpaper_apply(screen);

	int top = cfg->top_bar_height;
	int sw = cfg->screen_width;
	home_screen = screen;
	home_cols = columns;
	home_side = cfg->padding + 6;
	home_cell_w = (sw - 2 * home_side) / columns;
	home_dock_cap = 4;
	home_on_change = on_change;
	home_page_total = page_count > HOME_MAX_PAGES ? HOME_MAX_PAGES : page_count;
	int dock_y = (int)cfg->screen_height - HOME_DOCK_MARGIN - HOME_DOCK_H;
	int pill_y = dock_y - 12 - HOME_PILL_H;
	int dots_y = pill_y - 10 - HOME_DOTS_H;
	int pager_h = dots_y - 4 - top;
	int cell_h = HOME_ICON + HOME_LABEL_GAP + 26 + HOME_ROW_GAP;
	home_rows = (pager_h - HOME_PAGE_TOP + HOME_ROW_GAP) / cell_h;

	// The pages, side by side. One page per swipe, no flinging past it.
	lv_obj_t *pager = lv_obj_create(screen);
	lv_obj_remove_style_all(pager);
	lv_obj_set_size(pager, sw, pager_h);
	lv_obj_align(pager, LV_ALIGN_TOP_LEFT, 0, top);
	lv_obj_set_flex_flow(pager, LV_FLEX_FLOW_ROW);
	lv_obj_set_scroll_dir(pager, LV_DIR_HOR);
	lv_obj_set_scrollbar_mode(pager, LV_SCROLLBAR_MODE_OFF);
	lv_obj_remove_flag(pager, LV_OBJ_FLAG_SCROLL_MOMENTUM);
	lv_obj_remove_flag(pager, LV_OBJ_FLAG_SCROLL_ELASTIC);
	lv_obj_set_style_pad_gap(pager, 0, 0);

	int icons_w = sw - 2 * home_side;
	int widget_h = 2 * cell_h - HOME_ROW_GAP; // two rows of icons tall
	for (int p = 0; p < home_page_total; p++) {
		bool with_widget = p == 0 && now_playing_widget;
		lv_obj_t *page = lv_obj_create(pager);
		lv_obj_remove_style_all(page);
		lv_obj_set_size(page, sw, pager_h);
		lv_obj_set_scrollable(page, false);
		lv_obj_set_event_bubble(page, true);
		lv_obj_set_style_pad_hor(page, home_side, 0);
		lv_obj_set_style_pad_top(page, HOME_PAGE_TOP, 0);
		lv_obj_set_style_pad_row(page, HOME_ROW_GAP, 0);
		lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
		lv_obj_set_flex_align(page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

		int grid_h = pager_h - HOME_PAGE_TOP;
		if (with_widget) {
			homewidget_create(page, icons_w, widget_h);
			grid_h -= widget_h + HOME_ROW_GAP;
		}

		// The icons themselves: a grid of their own, so the widget above is
		// never mistaken for a place to drop one.
		lv_obj_t *grid = lv_obj_create(page);
		lv_obj_remove_style_all(grid);
		lv_obj_set_size(grid, icons_w, grid_h);
		lv_obj_set_scrollable(grid, false);
		lv_obj_set_event_bubble(grid, true);
		lv_obj_set_style_pad_row(grid, HOME_ROW_GAP, 0);
		lv_obj_set_style_pad_column(grid, 0, 0);
		lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
		lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
		home_pages[p] = grid;
		home_page_cap[p] = columns * ((grid_h + HOME_ROW_GAP) / cell_h);
		for (int i = 0; i < page_counts[p]; i++) {
			add_home_icon(grid, pages[p][i], false);
		}
	}

	// One dot per page, the current one lit.
	home_dots = lv_obj_create(screen);
	lv_obj_remove_style_all(home_dots);
	lv_obj_set_size(home_dots, LV_SIZE_CONTENT, HOME_DOTS_H);
	lv_obj_align(home_dots, LV_ALIGN_TOP_MID, 0, dots_y);
	lv_obj_set_flex_flow(home_dots, LV_FLEX_FLOW_ROW);
	lv_obj_set_style_pad_column(home_dots, 12, 0);
	lv_obj_remove_flag(home_dots, LV_OBJ_FLAG_CLICKABLE);
	for (int p = 0; p < home_page_total; p++) {
		lv_obj_t *dot = lv_obj_create(home_dots);
		lv_obj_remove_style_all(dot);
		lv_obj_set_size(dot, HOME_DOTS_H, HOME_DOTS_H);
		lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_color(dot, lv_color_white(), 0);
		lv_obj_set_style_bg_opa(dot, p == 0 ? LV_OPA_COVER : LV_OPA_40, 0);
	}
	if (home_page_total < 2) {
		lv_obj_set_hidden(home_dots, true);
	}

	// The Search pill, between the dots and the dock: opens the search page.
	lv_obj_t *pill = lv_obj_create(screen);
	lv_obj_remove_style_all(pill);
	lv_obj_set_size(pill, 220, HOME_PILL_H);
	lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, pill_y);
	lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(pill, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(pill, LV_OPA_20, 0);
	lv_obj_set_style_opa(pill, LV_OPA_60, LV_STATE_PRESSED);
	lv_obj_remove_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(pill, 8, 0);
	lv_obj_t *pill_icon = lv_image_create(pill);
	lv_image_set_src(pill_icon, &icon_search);
	lv_obj_set_style_image_recolor(pill_icon, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(pill_icon, LV_OPA_COVER, 0);
	lv_obj_t *pill_label = lv_label_create(pill);
	lv_label_set_text(pill_label, tr("Search"));
	lv_obj_set_style_text_font(pill_label, &font_ui_20, 0);
	lv_obj_set_style_text_color(pill_label, lv_color_white(), 0);
	lv_obj_add_event_cb(pill, switch_screen_cb, LV_EVENT_SHORT_CLICKED, homesearch_screen);

	// The dock: a translucent rounded bar that stays put while the pages move.
	home_dock = lv_obj_create(screen);
	lv_obj_remove_style_all(home_dock);
	lv_obj_set_size(home_dock, sw - 2 * HOME_DOCK_MARGIN, HOME_DOCK_H);
	lv_obj_align(home_dock, LV_ALIGN_TOP_MID, 0, dock_y);
	lv_obj_set_style_radius(home_dock, 40, 0);
	lv_obj_set_style_bg_color(home_dock, lv_color_white(), 0);
	lv_obj_set_style_bg_opa(home_dock, LV_OPA_20, 0);
	lv_obj_set_style_border_width(home_dock, 1, 0);
	lv_obj_set_style_border_color(home_dock, lv_color_white(), 0);
	lv_obj_set_style_border_opa(home_dock, LV_OPA_20, 0);
	lv_obj_set_scrollable(home_dock, false);
	lv_obj_set_flex_flow(home_dock, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(home_dock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_hor(home_dock, 6, 0);
	for (int i = 0; i < dock_count; i++) {
		add_home_icon(home_dock, dock[i], true);
	}

	home_pager = pager;
	lv_obj_add_event_cb(screen, home_screen_left_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);
	lv_obj_add_event_cb(pager, home_pressed_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(pager, home_scroll_begin_cb, LV_EVENT_SCROLL_BEGIN, NULL);
	lv_obj_add_event_cb(pager, home_scroll_end_cb, LV_EVENT_SCROLL_END, NULL);
	lv_obj_add_event_cb(pager, home_scroll_cb, LV_EVENT_SCROLL, NULL);
	player_sheet_attach_drag(pager, true);
	switcher_attach_back_gesture(pager);
	return pager;
}

void gridpage_set_entries(lv_obj_t *grid, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns,
						  int rows, bool clear_corner_buttons) {
	(void)columns;
	(void)rows;
	(void)clear_corner_buttons;
	if (!grid) {
		return;
	}
	lv_obj_clean(grid);

	// The page is one list now: the rows run down it in a single rounded group
	// and the page scrolls when there are more of them than fit.
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
	lv_obj_set_style_pad_gap(grid, 0, 0);
	gridpage_set_scrolling(grid);

	int width = cfg->screen_width - 2 * cfg->padding;
	lv_obj_t *group = lv_obj_create(grid);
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
	lv_obj_set_scrollable(group, false);
	lv_obj_set_event_bubble(group, true);

	for (int i = 0; i < count; i++) {
		add_tile(group, &entries[i], width, i == count - 1);
	}
}

lv_obj_t *gridpage_build(lv_obj_t *screen, gui_config_t *cfg, const grid_entry_t *entries, int count, int columns,
						 int rows, bool clear_corner_buttons) {
	lv_obj_add_style(screen, &theme_style_screen, 0);

	int top = clear_corner_buttons ? settingsrow_content_top(cfg) : cfg->top_bar_height;

	lv_obj_t *grid = lv_obj_create(screen);
	lv_obj_set_size(grid, lv_pct(100), cfg->screen_height - top);
	lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, top);
	lv_obj_set_style_bg_opa(grid, 0, 0);
	lv_obj_set_style_border_width(grid, 0, 0);
	lv_obj_set_style_radius(grid, 0, 0);
	lv_obj_set_style_pad_all(grid, cfg->padding, 0);
	lv_obj_set_style_pad_gap(grid, GRID_GAP, 0);
	lv_obj_set_scrollable(grid, false);

	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	// START on the main axis, not CENTER: the tile size is computed for a full
	// `columns` x `rows` grid, so a page with fewer entries reads as that grid
	// with empty places. Centring would drift an odd tile into the middle of
	// its row, giving that page a shape no other one has.
	lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

	gridpage_set_entries(grid, cfg, entries, count, columns, rows, clear_corner_buttons);

	// The player can be pulled in from any tiled page.
	player_sheet_attach_drag(grid, true);
	// Presses die here (the tiles bubble only one level up), so the grid must
	// carry the swipe-back drag itself, like the lists do.
	switcher_attach_back_gesture(grid);

	// Handed back for the same reason: a caller that wants a gesture of its own
	// on the page has to put it on this object, because nothing below it
	// bubbles any further.
	return grid;
}

void gridpage_set_scrolling(lv_obj_t *grid) {
	if (!grid) {
		return;
	}
	lv_obj_set_scrollable(grid, true);
	lv_obj_set_scroll_dir(grid, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ACTIVE);
	// No give past either end, so the page does not bounce under a pull from
	// the bottom edge, which belongs to the album carousel
	// (coverflow_attach_edge).
	lv_obj_set_scroll_elastic(grid, false);
}

// How long the scrollbar stays up when a page that scrolls is shown: long
// enough to be seen, short enough not to sit over the tiles.
#define SCROLL_HINT_MS 1500

static lv_timer_t *scroll_hint_timer;
static lv_obj_t *scroll_hint_grid;

static void scroll_hint_end_cb(lv_timer_t *timer) {
	(void)timer;
	scroll_hint_timer = NULL; // a repeat count of one deletes the timer after this call
	if (scroll_hint_grid) {
		lv_obj_set_scrollbar_mode(scroll_hint_grid, LV_SCROLLBAR_MODE_ACTIVE);
		scroll_hint_grid = NULL;
	}
}

void gridpage_hint_scroll(lv_obj_t *grid) {
	if (!grid || !lv_obj_is_scrollable(grid)) {
		return;
	}
	// The page's real size: on its first showing nothing has laid it out yet.
	lv_obj_update_layout(grid);
	if (lv_obj_get_scroll_top(grid) + lv_obj_get_scroll_bottom(grid) <= 0) {
		return; // everything fits, nothing to hint at
	}
	if (scroll_hint_timer) {
		lv_timer_delete(scroll_hint_timer);
		scroll_hint_timer = NULL;
		if (scroll_hint_grid && scroll_hint_grid != grid) {
			lv_obj_set_scrollbar_mode(scroll_hint_grid, LV_SCROLLBAR_MODE_ACTIVE);
		}
	}
	scroll_hint_grid = grid;
	lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ON);
	scroll_hint_timer = lv_timer_create(scroll_hint_end_cb, SCROLL_HINT_MS, NULL);
	lv_timer_set_repeat_count(scroll_hint_timer, 1);
}

// What the empty panel was built with, so it can go back to saying "scan"
// after it has said "no card", and the check that waits for the card.
typedef struct {
	const lv_image_dsc_t *icon;
	const char *text;
	lv_timer_t *card_timer;
	void (*card_back)(void);
} empty_panel_t;

// How often a panel saying "no card" looks for the card again.
#define CARD_CHECK_MS 1000

lv_obj_t *gridpage_empty_panel(lv_obj_t *screen, gui_config_t *cfg, const lv_image_dsc_t *icon, const char *text,
							   lv_event_cb_t scan_cb) {
	int top = settingsrow_content_top(cfg);

	lv_obj_t *panel = lv_obj_create(screen);
	lv_obj_remove_style_all(panel);
	lv_obj_set_size(panel, lv_pct(100), cfg->screen_height - top);
	lv_obj_align(panel, LV_ALIGN_TOP_LEFT, 0, top);
	lv_obj_set_style_pad_hor(panel, cfg->padding * 2, 0);
	lv_obj_set_style_pad_bottom(panel, cfg->padding * 2, 0);
	lv_obj_set_style_pad_row(panel, 22, 0);
	lv_obj_set_scrollable(panel, false);
	lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(panel, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_hidden(panel, true);

	lv_obj_t *picture = lv_image_create(panel);
	lv_image_set_src(picture, icon);
	lv_obj_add_style(picture, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(picture, LV_OPA_COVER, 0);

	lv_obj_t *label = lv_label_create(panel);
	lv_label_set_text(label, tr(text));
	lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(label, lv_pct(100));
	lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(label, &font_ui_24, 0);

	lv_obj_t *button = lv_btn_create(panel);
	lv_obj_set_size(button, 240, 68);
	lv_obj_add_style(button, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_bg_color(button, theme()->accent, 0);
	lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_add_event_cb(button, scan_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *button_label = lv_label_create(button);
	lv_label_set_text(button_label, tr("scan"));
	lv_obj_set_style_text_font(button_label, &font_ui_24, 0);
	lv_obj_set_style_text_color(button_label, lv_color_white(), 0);
	lv_obj_center(button_label);

	empty_panel_t *state = calloc(1, sizeof(*state));
	if (state) {
		state->icon = icon;
		state->text = text;
	}
	lv_obj_set_user_data(panel, state);

	return panel;
}

// The panel's picture, line and button, in the order gridpage_empty_panel()
// creates them.
static void empty_panel_say(lv_obj_t *panel, const lv_image_dsc_t *icon, const char *text, bool button) {
	lv_image_set_src(lv_obj_get_child(panel, 0), icon);
	lv_label_set_text(lv_obj_get_child(panel, 1), tr(text));
	lv_obj_set_hidden(lv_obj_get_child(panel, 2), !button);
}

static void stop_card_check(empty_panel_t *state) {
	if (state && state->card_timer) {
		lv_timer_pause(state->card_timer);
	}
}

static void card_check_cb(lv_timer_t *timer) {
	lv_obj_t *panel = lv_timer_get_user_data(timer);
	empty_panel_t *state = lv_obj_get_user_data(panel);
	// Only while the panel is up on the page on show; a page left behind looks
	// again when it is opened.
	if (!state || lv_obj_is_hidden(panel) || lv_obj_get_screen(panel) != lv_screen_active()) {
		lv_timer_pause(timer);
		return;
	}
	if (gui_card_available()) {
		lv_timer_pause(timer);
		if (state->card_back) {
			state->card_back();
		}
	}
}

void gridpage_show_no_card(lv_obj_t *grid, lv_obj_t *panel, void (*card_back)(void)) {
	if (grid) {
		lv_obj_set_hidden(grid, true);
	}
	if (!panel) {
		return;
	}
	empty_panel_say(panel, &icon_sd_card, usb_storage_active() ? "usb_storage_shared" : "sd_card_missing", false);
	lv_obj_set_hidden(panel, false);

	empty_panel_t *state = lv_obj_get_user_data(panel);
	if (!state) {
		return;
	}
	state->card_back = card_back;
	if (!state->card_timer) {
		state->card_timer = lv_timer_create(card_check_cb, CARD_CHECK_MS, panel);
	}
	lv_timer_resume(state->card_timer);
}

void gridpage_show_empty(lv_obj_t *grid, lv_obj_t *panel, bool empty) {
	if (grid) {
		if (empty) {
			lv_obj_set_hidden(grid, true);
		} else {
			lv_obj_set_hidden(grid, false);
		}
	}
	if (panel) {
		empty_panel_t *state = lv_obj_get_user_data(panel);
		stop_card_check(state);
		if (state) {
			empty_panel_say(panel, state->icon, state->text, true);
		}
		if (empty) {
			// The accent may have changed since the panel was built.
			lv_obj_set_style_bg_color(lv_obj_get_child(panel, 2), theme()->accent, 0);
			lv_obj_set_hidden(panel, false);
		} else {
			lv_obj_set_hidden(panel, true);
		}
	}
}
