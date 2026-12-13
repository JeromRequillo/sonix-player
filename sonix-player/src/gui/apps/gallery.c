#include "gallery.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/cover.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/wallpaper.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/device/power.h"

lv_obj_t *gallery_screen;
lv_obj_t *gallery_view_screen;
lv_obj_t *gallery_albums_screen;

#define MAX_PHOTOS 400
#define COLUMNS 3
#define GAP 4
#define LOADED_MAX 36  // thumbnails held at once: memory follows the screen, not the folder
#define TICK_MS 60

typedef struct {
	char path[300];
	time_t modified;
} photo_t;

static photo_t photos[MAX_PHOTOS];     // what the grid and the viewer work on: the chosen album
static int photo_count;
static photo_t all_photos[MAX_PHOTOS]; // everything found on the card
static int all_count;
static char album_filter[300];        // the folder chosen as an album, "" for all
static bool filter_dirty;
static long signature;

static gui_config_t *config;
static lv_obj_t *grid;
static lv_obj_t *empty_label;
static lv_obj_t *album_label;
static lv_obj_t *tiles[MAX_PHOTOS];
static lv_obj_t *tile_images[MAX_PHOTOS];
static cover_image_t thumbs[MAX_PHOTOS];
static int loaded_count;
static int tile_px;
static lv_timer_t *loader;

static lv_obj_t *view_image;
static lv_obj_t *view_counter;
static int view_index;
static int view_w; // the size of the picture on screen, for zooming it
static int view_h;
static lv_obj_t *zoom_image;
static cover_image_t zoom_picture;
static bool zoomed;
static int pan_x;
static int pan_y;
static uint32_t last_tap_ms;
static lv_point_t last_tap_point;
static lv_point_t drag_from;

// ---- Finding the pictures ----

static bool is_picture(const char *name) {
	const char *dot = strrchr(name, '.');
	if (!dot) {
		return false;
	}
	char ext[8];
	size_t i = 0;
	for (dot++; *dot && i < sizeof(ext) - 1; dot++, i++) {
		ext[i] = (char)tolower((unsigned char)*dot);
	}
	ext[i] = '\0';
	return strcmp(ext, "jpg") == 0 || strcmp(ext, "jpeg") == 0 || strcmp(ext, "png") == 0;
}

static void scan_dir(const char *dir, int depth) {
	DIR *d = opendir(dir);
	if (!d) {
		return;
	}
	struct dirent *entry;
	while ((entry = readdir(d)) != NULL && all_count < MAX_PHOTOS) {
		if (entry->d_name[0] == '.') {
			continue;
		}
		char path[300];
		snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
		struct stat st;
		if (stat(path, &st) != 0) {
			continue;
		}
		if (S_ISDIR(st.st_mode)) {
			if (depth < 2) {
				scan_dir(path, depth + 1);
			}
		} else if (is_picture(entry->d_name)) {
			snprintf(all_photos[all_count].path, sizeof(all_photos[all_count].path), "%s", path);
			all_photos[all_count].modified = st.st_mtime;
			all_count++;
		}
	}
	closedir(d);
}

static int newest_first(const void *a, const void *b) {
	const photo_t *x = a;
	const photo_t *y = b;
	return (y->modified > x->modified) - (y->modified < x->modified);
}

// The working list: everything, or only what is in the chosen album's folder.
static void apply_album(void) {
	photo_count = 0;
	size_t length = strlen(album_filter);
	for (int i = 0; i < all_count; i++) {
		if (length == 0 || (strncmp(all_photos[i].path, album_filter, length) == 0 && all_photos[i].path[length] == '/')) {
			photos[photo_count++] = all_photos[i];
		}
	}
}

static void scan_all(void) {
	all_count = 0;
	char dir[300];
	const char *root = config->sd_root_path ? config->sd_root_path : ".";
	snprintf(dir, sizeof(dir), "%s/Pictures", root);
	scan_dir(dir, 0);
	snprintf(dir, sizeof(dir), "%s/DCIM", root);
	scan_dir(dir, 0);
	qsort(all_photos, (size_t)all_count, sizeof(photo_t), newest_first);
	apply_album();
}

// ---- A worker for the decoding ----
//
// Opening a picture takes a decode, and a decode on the player's processor is
// long enough to be felt: done in the page's own thread it stops the swipe dead.
// So decodes happen on a thread of their own, below the interface in priority, and
// the page only picks up what is finished. Nothing of the toolkit is touched from
// there.

typedef enum { ST_NONE, ST_QUEUED, ST_READY, ST_SHOWN, ST_FAILED } state_t;
typedef enum { JOB_THUMB, JOB_VIEW } job_kind_t;

typedef struct {
	job_kind_t kind;
	int index;
	int generation;
	int width;
	int height;
	cover_fit_t fit;
	char path[300];
} job_t;

#define QUEUE_MAX 24
static pthread_t worker;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static job_t queue[QUEUE_MAX];
static int queue_len;
static int generation; // bumped when the list of pictures changes: older results are dropped

static state_t thumb_state[MAX_PHOTOS];

// The full-screen pictures: the one on screen and its two neighbours.
#define VIEW_SLOTS 3
static struct {
	int index; // -1 free
	state_t state;
	cover_image_t image;
} views[VIEW_SLOTS];

static bool queue_job(const job_t *job, bool front) {
	bool ok = true;
	pthread_mutex_lock(&lock);
	if (queue_len >= QUEUE_MAX) {
		ok = false;
	} else {
		if (front) {
			memmove(&queue[1], &queue[0], (size_t)queue_len * sizeof(job_t));
			queue[0] = *job;
		} else {
			queue[queue_len] = *job;
		}
		queue_len++;
		pthread_cond_signal(&wake);
	}
	pthread_mutex_unlock(&lock);
	return ok;
}

static void deliver(const job_t *job, bool ok, cover_image_t *image) {
	// Called with the lock held.
	if (job->kind == JOB_THUMB) {
		if (job->generation != generation) {
			if (ok) {
				cover_free(image);
			}
			return;
		}
		if (ok) {
			thumbs[job->index] = *image;
			thumb_state[job->index] = ST_READY;
		} else {
			thumb_state[job->index] = ST_FAILED;
		}
		return;
	}
	for (int i = 0; i < VIEW_SLOTS; i++) {
		if (views[i].index == job->index && views[i].state == ST_QUEUED) {
			if (ok) {
				views[i].image = *image;
				views[i].state = ST_READY;
			} else {
				views[i].index = -1;
				views[i].state = ST_NONE;
			}
			return;
		}
	}
	if (ok) {
		cover_free(image); // nobody wants it any more
	}
}

static void *worker_main(void *arg) {
	(void)arg;
	// One core: the thread stays below the interface and below playback, as the
	// player's other background threads do, and drops to the bottom of the pile
	// when the screen is off.
	thread_be_low_priority("gallery");
	for (;;) {
		thread_set_background_level(power_screen_is_on());
		pthread_mutex_lock(&lock);
		while (queue_len == 0) {
			pthread_cond_wait(&wake, &lock);
		}
		job_t job = queue[0];
		memmove(&queue[0], &queue[1], (size_t)(queue_len - 1) * sizeof(job_t));
		queue_len--;
		pthread_mutex_unlock(&lock);

		cover_image_t image;
		memset(&image, 0, sizeof(image));
		bool ok = cover_load_image_file(job.path, job.width, job.height, job.fit, &image);

		pthread_mutex_lock(&lock);
		deliver(&job, ok, &image);
		pthread_mutex_unlock(&lock);
	}
	return NULL;
}

// ---- The grid ----

static void drop_thumb(int i) {
	pthread_mutex_lock(&lock);
	state_t st = thumb_state[i];
	if (st == ST_READY || st == ST_SHOWN) {
		if (st == ST_SHOWN && tile_images[i]) {
			lv_image_set_src(tile_images[i], NULL); // nothing draws from the pixels once they go
			lv_obj_set_hidden(tile_images[i], true);
		}
		cover_free(&thumbs[i]);
		thumb_state[i] = ST_NONE;
		loaded_count--;
	}
	pthread_mutex_unlock(&lock);
}

static void drop_all_thumbs(void) {
	for (int i = 0; i < photo_count; i++) {
		drop_thumb(i);
	}
}

// How far a tile is from the screen, in screens: 0 on it, 1 a screen away...
static int distance_of(int i) {
	lv_area_t a;
	lv_obj_get_coords(tiles[i], &a);
	int screen_h = (int)config->screen_height;
	if (a.y2 < 0) {
		return (-a.y2) / screen_h + 1;
	}
	if (a.y1 > screen_h) {
		return (a.y1 - screen_h) / screen_h + 1;
	}
	return 0;
}

static void request_thumb(int i) {
	job_t job;
	memset(&job, 0, sizeof(job));
	job.kind = JOB_THUMB;
	job.index = i;
	job.generation = generation;
	job.width = job.height = tile_px;
	job.fit = COVER_FIT_COVER;
	snprintf(job.path, sizeof(job.path), "%s", photos[i].path);
	pthread_mutex_lock(&lock);
	thumb_state[i] = ST_QUEUED;
	pthread_mutex_unlock(&lock);
	if (!queue_job(&job, false)) {
		pthread_mutex_lock(&lock);
		thumb_state[i] = ST_NONE;
		pthread_mutex_unlock(&lock);
	}
}

static int built_tiles; // how many of the tiles exist so far

static void make_tiles(int count);

// What happens on every tick: finished thumbnails go onto their tiles, the
// remaining tiles get made, and the nearest unloaded ones are asked for.
static void load_tick_cb(lv_timer_t *timer) {
	(void)timer;
	if (lv_screen_active() != gallery_screen || photo_count == 0) {
		return;
	}
	if (built_tiles < photo_count) {
		make_tiles(24);
	}

	int in_flight = 0;
	int best = -1;
	int best_distance = 99;
	pthread_mutex_lock(&lock);
	for (int i = 0; i < built_tiles; i++) {
		if (thumb_state[i] == ST_READY) {
			lv_image_set_src(tile_images[i], &thumbs[i].dsc);
			lv_obj_center(tile_images[i]);
			lv_obj_set_hidden(tile_images[i], false);
			thumb_state[i] = ST_SHOWN;
			loaded_count++;
		} else if (thumb_state[i] == ST_QUEUED) {
			in_flight++;
		}
	}
	pthread_mutex_unlock(&lock);

	if (in_flight < 3) {
		for (int i = 0; i < built_tiles; i++) {
			pthread_mutex_lock(&lock);
			state_t st = thumb_state[i];
			pthread_mutex_unlock(&lock);
			if (st != ST_NONE) {
				continue;
			}
			int d = distance_of(i);
			if (d < best_distance) {
				best_distance = d;
				best = i;
				if (d == 0) {
					break;
				}
			}
		}
		if (best >= 0 && best_distance <= 1) {
			request_thumb(best);
		}
	}

	// Over the limit: let go of the ones furthest from the screen.
	while (loaded_count > LOADED_MAX) {
		int far = -1;
		int far_distance = -1;
		for (int i = 0; i < built_tiles; i++) {
			pthread_mutex_lock(&lock);
			state_t st = thumb_state[i];
			pthread_mutex_unlock(&lock);
			if (st == ST_SHOWN) {
				int d = distance_of(i);
				if (d > far_distance) {
					far_distance = d;
					far = i;
				}
			}
		}
		if (far < 0) {
			break;
		}
		drop_thumb(far);
	}
}

static void show_photo(int index);
static void leave_zoom(void);
static bool back_from_viewer;
static bool going_to_child; // leaving for the viewer or the albums, and coming straight back
static void (*pick_callback)(const char *path);
static lv_obj_t *pick_return_screen;

void gallery_pick(void (*on_pick)(const char *path), lv_obj_t *return_to) {
	pick_callback = on_pick;
	pick_return_screen = return_to;
	switch_screen(gallery_screen);
}

static void tile_cb(lv_event_t *e) {
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	if (pick_callback) {
		// Choosing, not looking: hand the picture over and go back.
		void (*callback)(const char *) = pick_callback;
		lv_obj_t *back_to = pick_return_screen;
		pick_callback = NULL;
		pick_return_screen = NULL;
		back_from_viewer = true; // the list is as it was when the page is left to come back
		callback(photos[index].path);
		switch_screen_return_to(back_to);
		return;
	}
	show_photo(index);
	back_from_viewer = true;
	going_to_child = true;
	switch_screen(gallery_view_screen);
}

// Square tiles with no rounding: rounding every one of hundreds of them means a
// mask on each at every redraw, which is exactly what makes a long grid scroll
// badly on this processor.
static void make_tiles(int count) {
	int end = built_tiles + count;
	if (end > photo_count) {
		end = photo_count;
	}
	for (int i = built_tiles; i < end; i++) {
		lv_obj_t *tile = lv_obj_create(grid);
		lv_obj_remove_style_all(tile);
		lv_obj_set_size(tile, tile_px, tile_px);
		lv_obj_add_style(tile, &theme_style_card, 0);
		lv_obj_set_style_radius(tile, 0, 0);
		lv_obj_set_style_opa(tile, LV_OPA_70, LV_STATE_PRESSED);
		lv_obj_remove_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
		lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_event_bubble(tile, true);
		lv_obj_add_event_cb(tile, tile_cb, LV_EVENT_SHORT_CLICKED, (void *)(intptr_t)i);
		tiles[i] = tile;

		lv_obj_t *image = lv_image_create(tile);
		lv_obj_set_hidden(image, true);
		lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
		tile_images[i] = image;
	}
	built_tiles = end;
}

static void rebuild_grid(void) {
	pthread_mutex_lock(&lock);
	generation++; // results still on their way for the old list are dropped on arrival
	pthread_mutex_unlock(&lock);
	for (int i = 0; i < MAX_PHOTOS; i++) {
		if (thumb_state[i] == ST_READY || thumb_state[i] == ST_SHOWN) {
			drop_thumb(i);
		}
		thumb_state[i] = ST_NONE;
	}
	loaded_count = 0;
	lv_obj_clean(grid);
	memset(tiles, 0, sizeof(tiles));
	memset(tile_images, 0, sizeof(tile_images));
	built_tiles = 0;
	make_tiles(30); // enough to fill the first screen at once; the rest follow
	lv_obj_set_hidden(empty_label, photo_count > 0);
}

static void shown_cb(lv_event_t *e) {
	(void)e;
	if (back_from_viewer && tiles[0]) {
		// Coming back from a picture: the list has not changed, and looking
		// again would only be the card being read for nothing.
		back_from_viewer = false;
		lv_timer_resume(loader);
		return;
	}
	back_from_viewer = false;
	int old_count = photo_count;
	long old_signature = signature;
	scan_all();
	signature = photo_count > 0 ? (long)photos[0].modified + photo_count : 0;
	if (photo_count != old_count || signature != old_signature || !tiles[0] || filter_dirty) {
		rebuild_grid();
		filter_dirty = false;
	}
	const char *name = strrchr(album_filter, '/');
	lv_label_set_text(album_label, album_filter[0] ? (name ? name + 1 : album_filter) : tr("All Photos"));
	lv_timer_resume(loader);
}

static void left_cb(lv_event_t *e) {
	(void)e;
	lv_timer_pause(loader);
	if (!going_to_child) {
		drop_all_thumbs(); // leaving Photos: its pictures are not kept in memory in the meantime
	}
	going_to_child = false;
	pick_callback = NULL; // leaving without choosing ends the choosing
	pick_return_screen = NULL;
}

// ---- Albums: the folders the pictures are in ----

static lv_obj_t *albums_container;

typedef struct {
	char dir[300];
	int count;
} album_t;

static album_t albums[64];
static int album_count;

static void choose_album_cb(lv_event_t *e) {
	int index = (int)(intptr_t)lv_event_get_user_data(e);
	snprintf(album_filter, sizeof(album_filter), "%s", index < 0 ? "" : albums[index].dir);
	filter_dirty = true;
	back_from_viewer = false;
	switch_screen_return_to(gallery_screen);
}

static lv_obj_t *album_row(lv_obj_t *group, const char *name, int count, int index, bool last) {
	lv_obj_t *row = lv_obj_create(group);
	lv_obj_remove_style_all(row);
	lv_obj_set_size(row, lv_pct(100), 80);
	lv_obj_set_style_pad_hor(row, 20, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
	lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_event_bubble(row, true);

	lv_obj_t *label = lv_label_create(row);
	lv_label_set_text(label, name);
	lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
	lv_obj_set_width(label, lv_pct(70));
	lv_obj_add_style(label, &theme_style_text, 0);
	lv_obj_set_style_text_font(label, &font_ui_26, 0);
	lv_obj_align(label, LV_ALIGN_LEFT_MID, 0, 0);

	char text[16];
	snprintf(text, sizeof(text), "%d", count);
	lv_obj_t *number = lv_label_create(row);
	lv_label_set_text(number, text);
	lv_obj_add_style(number, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(number, &font_ui_24, 0);
	lv_obj_align(number, LV_ALIGN_RIGHT_MID, 0, 0);

	if (!last) {
		lv_obj_t *line = lv_obj_create(row);
		lv_obj_remove_style_all(line);
		lv_obj_add_flag(line, LV_OBJ_FLAG_FLOATING);
		lv_obj_remove_flag(line, LV_OBJ_FLAG_CLICKABLE);
		lv_obj_set_size(line, lv_pct(100), 1);
		lv_obj_add_style(line, &theme_style_hairline, 0);
		lv_obj_align(line, LV_ALIGN_BOTTOM_LEFT, 20, 0);
	}
	lv_obj_add_event_cb(row, choose_album_cb, LV_EVENT_CLICKED, (void *)(intptr_t)index);
	return row;
}

static void albums_shown_cb(lv_event_t *e) {
	(void)e;
	// Count the pictures in each folder they are found in.
	album_count = 0;
	for (int i = 0; i < all_count; i++) {
		char dir[300];
		snprintf(dir, sizeof(dir), "%s", all_photos[i].path);
		char *slash = strrchr(dir, '/');
		if (slash) {
			*slash = '\0';
		}
		int found = -1;
		for (int a = 0; a < album_count; a++) {
			if (strcmp(albums[a].dir, dir) == 0) {
				found = a;
				break;
			}
		}
		if (found < 0 && album_count < 64) {
			found = album_count++;
			snprintf(albums[found].dir, sizeof(albums[found].dir), "%s", dir);
			albums[found].count = 0;
		}
		if (found >= 0) {
			albums[found].count++;
		}
	}

	lv_obj_clean(albums_container);
	lv_obj_t *group = lv_obj_create(albums_container);
	lv_obj_remove_style_all(group);
	lv_obj_set_width(group, lv_pct(100));
	lv_obj_set_height(group, LV_SIZE_CONTENT);
	lv_obj_add_style(group, &theme_style_card, 0);
	lv_obj_set_style_radius(group, 16, 0);
	lv_obj_set_style_clip_corner(group, true, 0);
	lv_obj_add_flag(group, LV_OBJ_FLAG_USER_3);
	lv_obj_set_flex_flow(group, LV_FLEX_FLOW_COLUMN);
	lv_obj_remove_flag(group, LV_OBJ_FLAG_SCROLLABLE);

	album_row(group, tr("All Photos"), all_count, -1, album_count == 0);
	for (int a = 0; a < album_count; a++) {
		const char *name = strrchr(albums[a].dir, '/');
		album_row(group, name ? name + 1 : albums[a].dir, albums[a].count, a, a == album_count - 1);
	}
}

static void open_albums_cb(lv_event_t *e) {
	(void)e;
	going_to_child = true;
	back_from_viewer = false;
	switch_screen(gallery_albums_screen);
}

// ---- One photo full screen ----

static lv_point_t press_point;
static bool pressing;

static void press_cb(lv_event_t *e) {
	(void)e;
	lv_indev_get_point(lv_indev_active(), &press_point);
	drag_from = press_point;
	pressing = true;
}

static int find_view(int index) {
	for (int i = 0; i < VIEW_SLOTS; i++) {
		if (views[i].index == index) {
			return i;
		}
	}
	return -1;
}

static void free_view_slot(int i) {
	if (views[i].state == ST_READY || views[i].state == ST_SHOWN) {
		cover_free(&views[i].image);
	}
	views[i].index = -1;
	views[i].state = ST_NONE;
}

static void request_view(int index) {
	if (index < 0 || index >= photo_count) {
		return;
	}
	pthread_mutex_lock(&lock);
	bool have = find_view(index) >= 0;
	int slot = -1;
	if (!have) {
		for (int i = 0; i < VIEW_SLOTS; i++) {
			if (views[i].index == -1) {
				slot = i;
				break;
			}
		}
	}
	if (slot >= 0) {
		views[slot].index = index;
		views[slot].state = ST_QUEUED;
	}
	pthread_mutex_unlock(&lock);
	if (slot < 0) {
		return;
	}
	job_t job;
	memset(&job, 0, sizeof(job));
	job.kind = JOB_VIEW;
	job.index = index;
	job.width = (int)config->screen_width;
	job.height = (int)config->screen_height;
	job.fit = COVER_FIT_CONTAIN;
	snprintf(job.path, sizeof(job.path), "%s", photos[index].path);
	queue_job(&job, true); // a picture about to be looked at goes before any thumbnail
}

static void show_photo(int index) {
	if (index < 0 || index >= photo_count) {
		return;
	}
	leave_zoom();
	view_index = index;

	pthread_mutex_lock(&lock);
	int slot = find_view(index);
	bool ready = slot >= 0 && (views[slot].state == ST_READY || views[slot].state == ST_SHOWN);
	pthread_mutex_unlock(&lock);

	if (!ready) {
		// Not decoded yet (the first one, or a swipe faster than the worker): do
		// it here, once, and keep the result for next time.
		cover_image_t next;
		memset(&next, 0, sizeof(next));
		if (cover_load_image_file(photos[index].path, (int)config->screen_width, (int)config->screen_height,
								  COVER_FIT_CONTAIN, &next)) {
			pthread_mutex_lock(&lock);
			slot = find_view(index);
			if (slot >= 0 && views[slot].state == ST_QUEUED) {
				// The worker is on it too; ours is as good, so take the slot.
				views[slot].image = next;
				views[slot].state = ST_READY;
			} else if (slot < 0) {
				for (int i = 0; i < VIEW_SLOTS; i++) {
					if (views[i].index == -1) {
						slot = i;
						break;
					}
				}
				if (slot < 0) { // all taken: evict one that is not this picture's neighbour
					for (int i = 0; i < VIEW_SLOTS; i++) {
						if (abs(views[i].index - index) > 1 && views[i].state != ST_QUEUED) {
							slot = i;
							break;
						}
					}
					if (slot >= 0) {
						free_view_slot(slot);
					}
				}
				if (slot >= 0) {
					views[slot].index = index;
					views[slot].image = next;
					views[slot].state = ST_READY;
				} else {
					cover_free(&next);
				}
			} else {
				cover_free(&next);
			}
			pthread_mutex_unlock(&lock);
		}
		pthread_mutex_lock(&lock);
		slot = find_view(index);
		ready = slot >= 0 && (views[slot].state == ST_READY || views[slot].state == ST_SHOWN);
		pthread_mutex_unlock(&lock);
	}

	if (ready) {
		pthread_mutex_lock(&lock);
		views[slot].state = ST_SHOWN;
		lv_image_set_src(view_image, &views[slot].image.dsc);
		view_w = (int)views[slot].image.dsc.header.w;
		view_h = (int)views[slot].image.dsc.header.h;
		pthread_mutex_unlock(&lock);
		lv_image_set_pivot(view_image, view_w / 2, view_h / 2);
		lv_obj_center(view_image);
	}

	// Let go of any that are no longer a step away, then ask for the neighbours.
	pthread_mutex_lock(&lock);
	for (int i = 0; i < VIEW_SLOTS; i++) {
		if (views[i].index >= 0 && abs(views[i].index - index) > 1 && views[i].state != ST_QUEUED) {
			free_view_slot(i);
		}
	}
	pthread_mutex_unlock(&lock);
	request_view(index + 1);
	request_view(index - 1);

	char text[48];
	snprintf(text, sizeof(text), "%d / %d", index + 1, photo_count);
	lv_label_set_text(view_counter, text);
}

static void leave_zoom(void) {
	if (!zoomed) {
		return;
	}
	zoomed = false;
	lv_image_set_scale(view_image, 256);
	lv_obj_align(view_image, LV_ALIGN_CENTER, 0, 0);
}

// Double-tapping shows the picture at twice the size and a finger then moves it
// about; double-tapping again puts it back. It is the picture already decoded for
// the screen, enlarged: another decode at twice the size would hold the page up
// for seconds on a big photo.
static void enter_zoom(void) {
	if (zoomed || view_w <= 0 || view_index < 0 || view_index >= photo_count) {
		return;
	}
	zoomed = true;
	pan_x = pan_y = 0;
	lv_image_set_pivot(view_image, view_w / 2, view_h / 2);
	lv_image_set_scale(view_image, 512);
	lv_obj_align(view_image, LV_ALIGN_CENTER, 0, 0);
}

static void pan_by(int dx, int dy) {
	int max_x = (2 * view_w - (int)config->screen_width) / 2;
	int max_y = (2 * view_h - (int)config->screen_height) / 2;
	if (max_x < 0) {
		max_x = 0;
	}
	if (max_y < 0) {
		max_y = 0;
	}
	pan_x += dx;
	pan_y += dy;
	pan_x = pan_x > max_x ? max_x : (pan_x < -max_x ? -max_x : pan_x);
	pan_y = pan_y > max_y ? max_y : (pan_y < -max_y ? -max_y : pan_y);
	lv_obj_align(view_image, LV_ALIGN_CENTER, pan_x, pan_y);
}

static void pressing_cb(lv_event_t *e) {
	(void)e;
	if (!zoomed || !pressing) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	pan_by(p.x - drag_from.x, p.y - drag_from.y);
	drag_from = p;
}

static void release_cb(lv_event_t *e) {
	(void)e;
	if (!pressing) {
		return;
	}
	pressing = false;
	lv_point_t p;
	lv_indev_get_point(lv_indev_active(), &p);
	int dx = p.x - press_point.x;
	int dy = p.y - press_point.y;

	if (abs(dx) < 20 && abs(dy) < 20) {
		// A tap: two close together make a double tap.
		uint32_t now = lv_tick_get();
		if (now - last_tap_ms < 400 && abs(p.x - last_tap_point.x) < 40 && abs(p.y - last_tap_point.y) < 40) {
			last_tap_ms = 0;
			if (zoomed) {
				leave_zoom();
			} else {
				enter_zoom();
			}
		} else {
			last_tap_ms = now;
			last_tap_point = p;
		}
		return;
	}
	if (zoomed) {
		return; // a drag while zoomed moves the picture; it does not turn the page
	}
	if (abs(dx) > 60 && abs(dx) > abs(dy)) {
		show_photo(view_index + (dx < 0 ? 1 : -1)); // left goes on, right comes back
	}
}

static char pending_delete[300];

static void delete_confirmed_cb(void *user) {
	(void)user;
	unlink(pending_delete);
	int keep = view_index;
	leave_zoom();
	scan_all();
	pthread_mutex_lock(&lock);
	for (int i = 0; i < VIEW_SLOTS; i++) {
		if (views[i].state != ST_QUEUED) {
			free_view_slot(i);
		}
	}
	pthread_mutex_unlock(&lock);
	rebuild_grid();
	signature = photo_count > 0 ? (long)photos[0].modified + photo_count : 0;
	if (photo_count == 0) {
		lv_image_set_src(view_image, NULL);
		back_from_viewer = false;
		switch_screen_return_to(gallery_screen);
	} else {
		show_photo(keep >= photo_count ? photo_count - 1 : keep);
	}
}

static void delete_photo_cb(lv_event_t *e) {
	(void)e;
	if (view_index < 0 || view_index >= photo_count) {
		return;
	}
	snprintf(pending_delete, sizeof(pending_delete), "%s", photos[view_index].path);
	confirm_show(tr("Delete photo"), tr("This picture will be removed from the card."), tr("Delete"), delete_confirmed_cb, NULL);
}

static void use_wallpaper_cb(lv_event_t *e) {
	(void)e;
	if (view_index < 0 || view_index >= photo_count) {
		return;
	}
	if (wallpaper_set_photo(photos[view_index].path)) {
		gui_notify_popup(tr("Wallpaper set"));
	} else {
		gui_notify_popup(tr("This picture could not be used"));
	}
}

static void view_left_cb(lv_event_t *e) {
	(void)e;
	leave_zoom();
	lv_image_set_src(view_image, NULL);
	pthread_mutex_lock(&lock);
	for (int i = 0; i < VIEW_SLOTS; i++) {
		if (views[i].state != ST_QUEUED) {
			free_view_slot(i);
		}
	}
	pthread_mutex_unlock(&lock);
}

void gallery_init(gui_config_t *cfg) {
	config = cfg;
	for (int i = 0; i < VIEW_SLOTS; i++) {
		views[i].index = -1;
	}
	pthread_create(&worker, NULL, worker_main, NULL);
	pthread_detach(worker);

	lv_obj_t *container = settingsrow_page(gallery_screen, cfg, "Photos");
	lv_obj_add_flag(container, LV_OBJ_FLAG_USER_4); // not rows to be grouped

	int width = cfg->screen_width - 2 * cfg->padding;
	tile_px = (width - (COLUMNS - 1) * GAP) / COLUMNS;

	// Which album is showing, and the way to change it.
	lv_obj_t *header = lv_obj_create(container);
	lv_obj_remove_style_all(header);
	lv_obj_set_size(header, width, 48);
	lv_obj_remove_flag(header, LV_OBJ_FLAG_SCROLLABLE);
	album_label = lv_label_create(header);
	lv_label_set_text(album_label, tr("All Photos"));
	lv_obj_add_style(album_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(album_label, &font_ui_24, 0);
	lv_obj_align(album_label, LV_ALIGN_LEFT_MID, 4, 0);
	lv_obj_t *albums_button = lv_obj_create(header);
	lv_obj_remove_style_all(albums_button);
	lv_obj_set_size(albums_button, 140, 48);
	lv_obj_align(albums_button, LV_ALIGN_RIGHT_MID, 0, 0);
	lv_obj_set_style_opa(albums_button, LV_OPA_50, LV_STATE_PRESSED);
	lv_obj_remove_flag(albums_button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t *albums_label = lv_label_create(albums_button);
	lv_label_set_text(albums_label, tr("Albums"));
	lv_obj_set_style_text_font(albums_label, &font_ui_26, 0);
	lv_obj_set_style_text_color(albums_label, theme()->accent, 0);
	lv_obj_align(albums_label, LV_ALIGN_RIGHT_MID, -4, 0);
	lv_obj_add_event_cb(albums_button, open_albums_cb, LV_EVENT_CLICKED, NULL);

	grid = lv_obj_create(container);
	lv_obj_remove_style_all(grid);
	lv_obj_set_size(grid, width, LV_SIZE_CONTENT);
	lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
	lv_obj_set_style_pad_row(grid, GAP, 0);
	lv_obj_set_style_pad_column(grid, GAP, 0);
	lv_obj_set_event_bubble(grid, true);

	empty_label = lv_label_create(container);
	lv_label_set_text(empty_label, tr("No photos found. Put pictures in the Pictures folder on the card."));
	lv_label_set_long_mode(empty_label, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(empty_label, width);
	lv_obj_add_style(empty_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(empty_label, &font_ui_24, 0);
	lv_obj_set_style_text_align(empty_label, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_set_style_pad_top(empty_label, 60, 0);
	lv_obj_set_hidden(empty_label, true);

	albums_container = settingsrow_page(gallery_albums_screen, cfg, "Albums");
	lv_obj_add_flag(albums_container, LV_OBJ_FLAG_USER_4);
	lv_obj_add_event_cb(gallery_albums_screen, albums_shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);

	loader = lv_timer_create(load_tick_cb, TICK_MS, NULL);
	lv_timer_pause(loader);
	lv_obj_add_event_cb(gallery_screen, shown_cb, LV_EVENT_SCREEN_LOAD_START, NULL);
	lv_obj_add_event_cb(gallery_screen, left_cb, LV_EVENT_SCREEN_UNLOAD_START, NULL);

	// The full-screen page: black, the picture, and where in the folder it is.
	lv_obj_add_style(gallery_view_screen, &theme_style_screen, 0); // light or dark with the rest
	view_image = lv_image_create(gallery_view_screen);
	lv_obj_center(view_image);
	zoom_image = lv_image_create(gallery_view_screen);
	lv_obj_set_hidden(zoom_image, true);
	lv_obj_remove_flag(zoom_image, LV_OBJ_FLAG_CLICKABLE);
	view_counter = lv_label_create(gallery_view_screen);
	lv_obj_set_style_text_font(view_counter, &font_ui_24, 0);
	lv_obj_add_style(view_counter, &theme_style_text_dim, 0);
	lv_obj_align(view_counter, LV_ALIGN_BOTTOM_MID, 0, -24);
	lv_obj_t *wallpaper_button = lv_obj_create(gallery_view_screen);
	lv_obj_remove_style_all(wallpaper_button);
	lv_obj_set_size(wallpaper_button, 300, 56);
	lv_obj_align(wallpaper_button, LV_ALIGN_BOTTOM_MID, 0, -64);
	lv_obj_set_style_radius(wallpaper_button, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_style_bg_color(wallpaper_button, theme()->accent, 0);
	lv_obj_set_style_bg_opa(wallpaper_button, LV_OPA_COVER, 0);
	lv_obj_set_style_opa(wallpaper_button, LV_OPA_70, LV_STATE_PRESSED);
	lv_obj_remove_flag(wallpaper_button, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t *wallpaper_label = lv_label_create(wallpaper_button);
	lv_label_set_text(wallpaper_label, tr("Use as wallpaper"));
	lv_obj_set_style_text_font(wallpaper_label, &font_ui_24, 0);
	lv_obj_set_style_text_color(wallpaper_label, lv_color_white(), 0);
	lv_obj_center(wallpaper_label);
	lv_obj_add_event_cb(wallpaper_button, use_wallpaper_cb, LV_EVENT_CLICKED, NULL);

	// The bin, top right: asks first, then removes the picture from the card.
	lv_obj_t *trash = lv_obj_create(gallery_view_screen);
	lv_obj_remove_style_all(trash);
	lv_obj_set_size(trash, 64, 64);
	lv_obj_align(trash, LV_ALIGN_TOP_RIGHT, -cfg->padding, cfg->top_bar_height + cfg->padding - 4);
	lv_obj_set_style_opa(trash, LV_OPA_50, LV_STATE_PRESSED);
	lv_obj_remove_flag(trash, LV_OBJ_FLAG_SCROLLABLE);
	lv_obj_t *trash_icon = lv_image_create(trash);
	lv_image_set_src(trash_icon, &icon_trash);
	lv_obj_set_style_image_recolor(trash_icon, lv_color_make(255, 69, 58), 0);
	lv_obj_set_style_image_recolor_opa(trash_icon, LV_OPA_COVER, 0);
	lv_obj_center(trash_icon);
	lv_obj_add_event_cb(trash, delete_photo_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_add_flag(gallery_view_screen, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_remove_flag(gallery_view_screen, LV_OBJ_FLAG_SCROLLABLE); // a drag pans the picture; the page stays put
	lv_obj_add_event_cb(gallery_view_screen, pressing_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(gallery_view_screen, press_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(gallery_view_screen, release_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(gallery_view_screen, view_left_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
}
