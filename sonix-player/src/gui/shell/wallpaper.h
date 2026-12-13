#ifndef WALLPAPER_H
#define WALLPAPER_H

#include "src/gui/shell/gui.h"

#include <stdbool.h>

#include "lvgl/lvgl.h"

// The wallpaper: one of a few gradients, shared by the home screen and the lock
// screen. The choice is kept in the config ([home] wallpaper).

extern lv_obj_t *wallpaper_screen; // the picker page, under Settings

void wallpaper_init(gui_config_t *cfg);

// The gradient in force, top and bottom.
lv_color_t wallpaper_top(void);
lv_color_t wallpaper_bottom(void);

// Uses a picture from the card as the wallpaper, for the home screen and the lock
// screen both. The picture is cropped to fill the screen. False if it cannot be
// read; the wallpaper is left as it was.
bool wallpaper_set_photo(const char *path);

// Paints `obj`'s background with the gradient in force.
void wallpaper_apply(lv_obj_t *obj);

#endif
