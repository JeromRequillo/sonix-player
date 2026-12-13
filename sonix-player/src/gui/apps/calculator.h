#ifndef CALCULATOR_H
#define CALCULATOR_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// A pocket calculator in the phone's own layout: round keys, orange operators.

extern lv_obj_t *calculator_screen;

void calculator_init(gui_config_t *cfg);

#endif
