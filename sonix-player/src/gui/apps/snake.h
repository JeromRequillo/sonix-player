#ifndef SNAKE_H
#define SNAKE_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// Snake: steer with a swipe, eat, grow, do not hit a wall or yourself.

extern lv_obj_t *snake_screen;

void snake_init(gui_config_t *cfg);

#endif
