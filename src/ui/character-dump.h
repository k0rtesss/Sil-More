#ifndef INCLUDED_UI_CHARACTER_DUMP_H
#define INCLUDED_UI_CHARACTER_DUMP_H

#include "h-basic.h"

errr file_character(cptr name, bool full);
/* Caller owns the presentation copy and releases it with SDL_free. */
char* character_notes_display(void);
void character_note_format(char* out, size_t size, cptr note);
void character_death_cause(char* out, size_t size, cptr cause);
bool character_note_date(char* out, size_t size, cptr date);
void mini_screenshot(void);
void prt_mini_screenshot(int col, int row);

#endif /* INCLUDED_UI_CHARACTER_DUMP_H */
