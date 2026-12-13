#ifndef HOMESEARCH_H
#define HOMESEARCH_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// Search from the home screen: type, and the apps and notes that match come up
// to be opened.

extern lv_obj_t *homesearch_screen;

void homesearch_init(gui_config_t *cfg);

#endif
