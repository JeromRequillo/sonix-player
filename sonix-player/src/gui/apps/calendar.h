#ifndef CALENDAR_APP_H
#define CALENDAR_APP_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// A month calendar: today ringed, any day selectable, a button to come back to
// today.

extern lv_obj_t *calendar_screen;
extern lv_obj_t *calendar_add_screen;

void calendar_init(gui_config_t *cfg);

#endif
