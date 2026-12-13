#ifndef MAIN_MENU_H
#define MAIN_MENU_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

#include "src/gui/shell/gridpage.h"

extern lv_obj_t *main_menu_screen;

// Apps on the home screen whose name contains `query`; for the search page.
int main_menu_find_apps(const char *query, const grid_entry_t **out, int max);

void main_menu_init(gui_config_t *cfg);

#endif
