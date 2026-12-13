#ifndef HOMEWIDGET_H
#define HOMEWIDGET_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The card at the top of the home screen. Which one is up -- Now Playing, the
// Clock, or the latest Note -- is picked on its own page, which holding the card
// also opens. The choice is kept in the config ([home] widget).

extern lv_obj_t *widget_screen;

void homewidget_init(gui_config_t *cfg);

// Builds the card inside `parent`, `width` by `height`.
lv_obj_t *homewidget_create(lv_obj_t *parent, int width, int height);

#endif
