#ifndef GALLERY_H
#define GALLERY_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// Photos: the pictures in the Pictures (and DCIM) folders of the card, as a grid
// of thumbnails, newest first. A tap opens one full screen; a swipe goes on to the
// next or back to the one before.

extern lv_obj_t *gallery_screen;
extern lv_obj_t *gallery_view_screen;
extern lv_obj_t *gallery_albums_screen;

void gallery_init(gui_config_t *cfg);

// Opens the grid to choose a picture: a tap on one calls `on_pick` with its path
// and returns to `return_to`, instead of opening the picture.
void gallery_pick(void (*on_pick)(const char *path), lv_obj_t *return_to);

#endif
