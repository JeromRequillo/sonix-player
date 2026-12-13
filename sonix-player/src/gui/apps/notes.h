#ifndef NOTES_H
#define NOTES_H

#include "src/gui/shell/gui.h"

#include <stdbool.h>
#include <stddef.h>

#include "lvgl/lvgl.h"

// Notes: plain text files in the Notes folder on the card, so they open on a
// computer as they are. The list (newest first) is one screen, the editor the
// other.

extern lv_obj_t *notes_screen;
extern lv_obj_t *note_edit_screen;
extern lv_obj_t *notes_search_screen;

void notes_init(gui_config_t *cfg);

// Notes whose text contains `query` (any case), as titles and paths, for the
// home screen's search. Returns how many were found, at most `max`.
int notes_find(const char *query, char (*titles)[96], char (*paths)[320], int max);

// Tells the search that the notes on the card may have changed since it last read them.
void notes_changed(void);

// Frees what the search read of the notes. It is read again the next time it is needed.
void notes_release_search_cache(void);

// Opens a note in the editor, by its path.
void notes_open_note(const char *path);

// The newest note, as a title and a run-together preview, for the home screen's
// Notes widget. False when there are none.
bool notes_latest(char *title, size_t title_size, char *preview, size_t preview_size);

#endif
