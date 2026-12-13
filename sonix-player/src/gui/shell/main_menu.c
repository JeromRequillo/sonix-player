#include "main_menu.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "src/gui/apps/calculator.h"
#include "src/gui/apps/calendar.h"
#include "src/gui/apps/gallery.h"
#include "src/gui/apps/game2048.h"
#include "src/gui/apps/snake.h"
#include "src/gui/apps/notes.h"
#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/metronomepage.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/ebook/ebookpage.h"
#include "src/gui/flappybird/flappybird.h"
#include "src/gui/gearboy/gearboypage.h"
#include "src/gui/library/audiobooks.h"
#include "src/gui/library/filespage.h"
#include "src/gui/library/music.h"
#include "src/gui/settings/settings.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/shell/gui.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/topbar.h"
#include "src/gui/shell/wallpaper.h"
#include "src/gui/streaming/podcastpage.h"
#include "src/gui/streaming/qobuzpage.h"
#include "src/gui/streaming/radiopage.h"
#include "src/gui/streaming/tidalpage.h"
#include "src/gui/wireless/airplay.h"
#include "src/gui/wireless/dlna.h"
#include "src/gui/wireless/sonixlink.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/wireless/wifitransfer.h"

#include "src/system/core/config.h"
#include "src/system/core/lang.h"

#include "lvgl/lvgl.h"

lv_obj_t *main_menu_screen;

// ---- The home screen's layout, kept in the config ----

#define HOME_DOCK_SLOTS 4
#define HOME_PAGE_SLOTS 16
#define HOME_PAGE1_SLOTS_WITH_WIDGET 8 // the Now Playing card takes two of the four rows
#define HOME_PAGES 2

// Every app that can sit on the home screen. The label is the app's tag, and
// is also what the config uses to say where it is.
static const grid_entry_t apps[] = {
	{"music", &icon_home_music, &music_screen},
	{"radio", &icon_home_radio, &radiopage_screen},
	{"bluetooth", &icon_home_bluetooth, &btsettings_screen},
	{"settings", &icon_home_settings, &settings_screen},
	{"Photos", &icon_home_photos, &gallery_screen},
	{"Notes", &icon_home_notes, &notes_screen},
	{"Calculator", &icon_home_calculator, &calculator_screen},
	{"Calendar", &icon_home_calendar_app, &calendar_screen},
	{"2048", &icon_home_game2048, &game2048_screen},
	{"Snake", &icon_home_snake, &snake_screen},
	{"audiobooks", &icon_home_audiobooks, &audiobooks_screen},
	{"podcasts", &icon_home_podcast, &podcast_screen},
	{"tidal", &icon_home_tidal, &tidal_screen},
	{"qobuz", &icon_home_qobuz, &qobuz_screen},
	{"wi_fi", &icon_home_wifi_settings, &wifisettings_screen},
	{"airplay", &icon_home_airplay, &airplay_screen},
	{"transfer", &icon_home_wifi_transfer, &wifitransfer_screen},
	{"sonixlink", &icon_home_sonixlink, &sonixlink_screen},
	{"dlna", &icon_home_dlna, &dlna_screen},
	{"dac", &icon_home_dac, &dacpage_screen},
	{"books", &icon_home_books, NULL, ebookpage_open},
	{"file_explorer", &icon_home_file_explorer, NULL, filespage_open},
	{"metronome", &icon_home_metronome, &metronomepage_screen},
	{"flappy_bird", &icon_home_flappy_bird, NULL, flappybird_open},
#if GB_CORE
	{"gearboy", &icon_home_gearboy, &gearboypage_screen},
#endif
};
#define APP_COUNT ((int)(sizeof(apps) / sizeof(apps[0])))

// Where everything goes until the person moves something.
static const char *const DEFAULT_DOCK = "music,radio,bluetooth,settings";
static const char *const DEFAULT_PAGES[HOME_PAGES] = {
	"audiobooks,podcasts,tidal,qobuz,wi_fi,airplay,transfer,sonixlink",
	"dlna,dac,books,file_explorer,metronome,flappy_bird,gearboy,Notes,Calculator,Calendar,2048,Snake,Photos",
};

static const grid_entry_t *find_app(const char *tag, size_t length) {
	for (int i = 0; i < APP_COUNT; i++) {
		if (strlen(apps[i].label) == length && strncmp(apps[i].label, tag, length) == 0) {
			return &apps[i];
		}
	}
	return NULL;
}

static bool placed[APP_COUNT];

// Apps whose name contains `query`, any case, for the search page.
int main_menu_find_apps(const char *query, const grid_entry_t **out, int max) {
	char lowered[64];
	size_t n = 0;
	for (; query[n] && n < sizeof(lowered) - 1; n++) {
		char ch = query[n];
		lowered[n] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch;
	}
	lowered[n] = '\0';
	int found = 0;
	for (int i = 0; i < APP_COUNT && found < max; i++) {
		char name[64];
		snprintf(name, sizeof(name), "%s", tr(apps[i].label));
		for (char *c = name; *c; c++) {
			if (*c >= 'A' && *c <= 'Z') {
				*c = (char)(*c + 32);
			}
		}
		if (strstr(name, lowered)) {
			out[found++] = &apps[i];
		}
	}
	return found;
}

// Reads "a,b,c" into `out`: unknown tags, repeats and anything past `capacity`
// are dropped, so a hand-edited or out-of-date list can never break the page.
static int parse_list(const char *csv, const grid_entry_t **out, int capacity) {
	int count = 0;
	while (csv && *csv && count < capacity) {
		const char *end = strchr(csv, ',');
		size_t length = end ? (size_t)(end - csv) : strlen(csv);
		const grid_entry_t *app = find_app(csv, length);
		if (app && !placed[app - apps]) {
			placed[app - apps] = true;
			out[count++] = app;
		}
		csv = end ? end + 1 : NULL;
	}
	return count;
}

static void save_layout(const char *dock, const char *const *pages, int page_count) {
	config_set("home", "dock", dock);
	for (int p = 0; p < page_count && p < HOME_PAGES; p++) {
		char key[16];
		lv_snprintf(key, sizeof(key), "page%d", p + 1);
		config_set("home", key, pages[p]);
	}
	config_save();
}

void main_menu_init(gui_config_t *cfg) {
	static const grid_entry_t *dock[HOME_DOCK_SLOTS];
	static const grid_entry_t *page_items[HOME_PAGES][HOME_PAGE_SLOTS];
	static const grid_entry_t *const *page_ptrs[HOME_PAGES];
	static int page_counts[HOME_PAGES];

	bool widget = config_get_bool("home", "now_playing", true);
	int page_caps[HOME_PAGES] = {widget ? HOME_PAGE1_SLOTS_WITH_WIDGET : HOME_PAGE_SLOTS, HOME_PAGE_SLOTS};

	memset(placed, 0, sizeof(placed));
	int dock_count = parse_list(config_get("home", "dock", DEFAULT_DOCK), dock, HOME_DOCK_SLOTS);
	for (int p = 0; p < HOME_PAGES; p++) {
		char key[16];
		lv_snprintf(key, sizeof(key), "page%d", p + 1);
		page_counts[p] = parse_list(config_get("home", key, DEFAULT_PAGES[p]), page_items[p], page_caps[p]);
		page_ptrs[p] = page_items[p];
	}

	// Anything the lists do not mention (an app added by an update) goes on the
	// last page that has room, so nothing is ever left without an icon.
	for (int i = 0; i < APP_COUNT; i++) {
		if (placed[i]) {
			continue;
		}
		for (int p = HOME_PAGES - 1; p >= 0; p--) {
			if (page_counts[p] < page_caps[p]) {
				page_items[p][page_counts[p]++] = &apps[i];
				placed[i] = true;
				break;
			}
		}
	}

	gridpage_build_home(main_menu_screen, cfg, dock, dock_count, page_ptrs, page_counts, HOME_PAGES, 4, save_layout, widget);

	// The status bar takes the wallpaper's top colour so the two read as one.
	topbar_tint_on_screen(main_menu_screen, true, wallpaper_top(), lv_color_white());
}
