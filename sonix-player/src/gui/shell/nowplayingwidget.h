#ifndef NOWPLAYINGWIDGET_H
#define NOWPLAYINGWIDGET_H

#include "lvgl/lvgl.h"

// The Now Playing card on the home screen: the sleeve, what is playing, and
// previous / play-pause / next. Tapping anywhere else on it brings the player
// up. It follows the player by itself, once a second, and only while the home
// screen is the one showing.
lv_obj_t *nowplayingwidget_create(lv_obj_t *parent, int width, int height);

// Stops the card's updates and forgets its parts. Called before whatever holds
// it is emptied, when another widget takes its place.
void nowplayingwidget_destroy(void);

// Called by the player just before it frees the sleeve's pixels: the widget
// lets go of them at once, so nothing is drawn from a buffer that is gone. The
// next tick picks the new sleeve up.
void nowplayingwidget_cover_detach(void);

#endif
