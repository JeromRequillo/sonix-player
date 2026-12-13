#ifndef GAME2048_H
#define GAME2048_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// 2048: slide the tiles with a swipe, join equal ones, reach 2048.

extern lv_obj_t *game2048_screen;

void game2048_init(gui_config_t *cfg);

#endif
