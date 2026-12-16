#ifndef INCLUDED_UI_CHARACTER_SCREEN_H
#define INCLUDED_UI_CHARACTER_SCREEN_H

#include "h-basic.h"

enum {
    DISPLAY_PLAYER_MODE_STANDARD = 0,
    DISPLAY_PLAYER_MODE_FLAGS = 1,
    DISPLAY_PLAYER_MODE_COMPACT_DESC_FLAGS = 100,
    DISPLAY_PLAYER_MODE_COMPACT_STATS_SKILLS = 101,
    DISPLAY_PLAYER_MODE_COMPACT_SKILLS = 102,
    DISPLAY_PLAYER_MODE_COMPACT_HISTORY = 103,
};

typedef enum {
    CHARACTER_SHEET_ITEM_SKILL,
    CHARACTER_SHEET_ITEM_TRAIT,
    CHARACTER_SHEET_ITEM_VALUE,
} character_sheet_item_kind;

cptr character_sheet_song_name(byte song);
void format_active_songs(char *full, size_t size, char *brief, size_t brief_size);
cptr character_sheet_trait_suffix(int score);
void display_player_stat_info(int row, int col);
void display_player_xtra_info(int mode);
void display_player_standard_layout_set(int skill_row, int history_row);
void display_player_standard_layout_clear(void);
void display_player(int mode);
struct SDL_IOStream;
void character_sheet_export(struct SDL_IOStream* file);
void display_player_compact_set_scroll(int scroll);
int display_player_compact_get_max_scroll(void);
void display_player_compact_stats_skills_highlighted(int selected_skill);
void display_player_compact_stats_skills_highlighted_stat(int selected_stat);
void display_character_tutorial(void);
bool get_name(void);

#endif /* INCLUDED_UI_CHARACTER_SCREEN_H */
