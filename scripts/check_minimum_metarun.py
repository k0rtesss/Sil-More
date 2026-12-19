"""Compare full and Minimum Story exits using the offscreen SDL fixture.

Run after a standard build. Input, score data and persistence are isolated.
The chooser, outcome rolls, Tale updates and SDL screens are production code.
"""
import os

import check_chronicle_scroll as base


CHECKS = r'''
#include "metarun.h"
extern metarun *metaruns;
extern s16b metarun_max, current_run;
static int screens, panes, touch, menus, scenes, stories, delays, saves;
static char summary[4096], notice[1024];
static errr term_extra(int action, int value)
{
    if (action == TERM_XTRA_DELAY) delays += value;
    return 0;
}
void __wrap_screen_save(void) { screens++; }
void __wrap_screen_load(void) { fixture_assert(--screens >= 0); }
void __wrap_screen_push_supporting_panes_hidden(void) { panes++; }
void __wrap_screen_pop_supporting_panes_hidden(void) { fixture_assert(--panes >= 0); }
void __wrap_screen_push_touch_pane_hidden(void) { touch++; }
void __wrap_screen_pop_touch_pane_hidden(void) { fixture_assert(--touch >= 0); }
void __wrap_sdl_music_play_main(void) {}
void __wrap_metarun_save_persistent_settings(void) {}
errr __wrap_save_metaruns(void) { saves++; return 0; }
void __wrap_refresh_current_metar_score(void) {}
u32b __wrap_compute_blessing_pool(void) {
    metar.alive_characters = 25 - metar.deaths;
    if (metar.silmarils) metar.blessing_points = 2;
    return 0;
}
const char *__wrap_kinslayer_try_kill(uint8_t n, bool roll) {
    fixture_assert(n >= 1 && n <= 3 && !roll);
    return "Fallen hero";
}
void __wrap_print_story(int parts, bool fade) {
    fixture_assert(parts == 3 && fade);
    stories++;
}
void __wrap_msg_format(cptr fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(notice, sizeof(notice), fmt, ap);
    va_end(ap);
}
char __wrap_inkey(void)
{
    sdl_poetry_screen_state *s = &g_sdl_poetry_screen;
    fixture_assert(s->active && screens > 0 && s->prompt_visible);
    if (minimum_text_mode) {
        SDL_Rect canvas = {0, 0, fixture_width, fixture_height};
        sdl_poetry_screen_render_canvas(&canvas);
        fixture_assert(s->title_alpha == 255 && s->prompt_alpha == 255);
    }
    if (s->choice_count) {
        fixture_assert(s->choice_count == 3 && panes > 0);
        for (int i = 0; i < s->choice_count; ++i) {
            const sdl_poetry_choice_state *row = &s->choices[i];
            fixture_assert(row->visible && row->alpha == 255);
            bool seen = run_mode_is_blitz() || metar.curses_seen;
            fixture_assert(!!row->effect[0] == seen);
            fixture_assert(!!row->body[0] == (!minimum_text_mode || !seen));
        }
        ++menus;
    } else {
        ++scenes;
        if (minimum_text_mode) {
            if (!run_mode_is_blitz()) fixture_assert(panes > 0 && touch > 0);
            fixture_assert(s->block_count > 0);
            SDL_strlcpy(summary, s->title, sizeof(summary));
            for (int i = 0; i < s->block_count; ++i) {
                fixture_assert(s->blocks[i].visible && s->blocks[i].alpha == 255);
                SDL_strlcat(summary, s->blocks[i].text, sizeof(summary));
            }
        }
    }
    return '\r';
}
static void reset_tale(bool compact, u32b flags)
{
    minimum_text_mode = compact;
    c_info[0].flags = flags;
    p_ptr->morgoth_slain = false;
    memset(&metar, 0, sizeof(metar));
    metar.id = 1;
    metar.curses_seen = 15;
    menus = scenes = stories = delays = saves = 0;
    notice[0] = summary[0] = 0;
    Rand_state_init(42);
}
static void check_balanced(void)
{
    fixture_assert(!screens && !panes && !touch);
    fixture_assert(!sdl_poetry_screen_active());
    if (minimum_text_mode) fixture_assert(!delays);
}
static void compare_exit(bool death, bool morgoth, u32b flags)
{
    metarun full;
    u64b rng = 0;
    int writes = 0;
    for (int compact = 0; compact < 2; ++compact) {
        reset_tale(compact, flags);
        p_ptr->morgoth_slain = morgoth;
        bool escape = !death && !morgoth;
        metarun_update_on_exit(death, escape, escape ? 3 : 0, 0);
        check_balanced();
        fixture_assert(menus == (escape ? 4 : 0));
        fixture_assert(stories == (escape && !compact));
        if (!compact) {
            fixture_assert(scenes >= (escape ? 5 : 1));
            full = metar;
            rng = Rand_state_export();
            writes = saves;
            continue;
        }
        fixture_assert(rng == Rand_state_export() && writes == saves);
        fixture_assert(memcmp(&metar, &full, sizeof(metar)) == 0);
        fixture_assert(scenes == !death);
        if (death) {
            fixture_assert(metar.deaths == !(flags & RHF_GIFTERU));
        } else {
            fixture_assert(strstr(summary, "Living heroes:"));
            char text[96];
            snprintf(text, sizeof(text), "Silmarils kept: %d. Stolen: %d.",
                metar.silmarils, 3 - metar.silmarils);
            fixture_assert(strstr(summary, text));
            if (metar.silmarils)
                fixture_assert(strstr(summary, "You gain 2 blessing points.") && !notice[0]);
            if (escape) {
                fixture_assert(strstr(summary, "Curses:"));
                fixture_assert(strstr(summary, "Kinslaying: Fallen hero") && metar.deaths == 1);
            } else fixture_assert(metar.silmarils == 3);
        }
    }
}
''' + base.INIT + r'''
    static curse_type curses[4];
    static story_type deaths[3];
    static oath_type oaths[2];
    static player_race race;
    static character_profile hero;
    static metarun tale;
    p_info = &race; c_info = &hero; z_info->c_max = 1;
    oath_info = oaths; z_info->oath_max = 2;
    oath_name_text = "\0Oath of Mercy"; oaths[1].name = 1;
    cu_info = curses; z_info->cu_max = 4;
    cu_name = "\0Smoke\0Flame\0Water\0Stone"; cu_text = "\0Hint\0Power";
    for (int i = 0; i < 4; ++i)
        curses[i] = (curse_type){.name = 1 + 6*i, .text = 1, .power = 6, .weight = 1};
    st_info = deaths; z_info->st_max = 3; st_name = st_text = "\0Death";
    for (int i = 0; i < 3; ++i)
        deaths[i] = (story_type){.name = 1, .text = 1, .st_type = 1};
    metaruns = &tale; metarun_max = 1; current_run = 0;
    view->t.xtra_hook = term_extra;
    ANGBAND_DIR_HELP = SDL_getenv("SIL_MINIMUM_HELP");
    log_set_language("ru");
    fixture_assert(!streq(log_text("Broken oath"), ui_text("Broken oath")));
    run_mode_set_current(RUN_MODE_STORY);
    compare_exit(true, false, 0);
    compare_exit(true, false, RHF_GIFTERU);
    compare_exit(false, true, 0);
    compare_exit(false, false, RHF_TREACHERY | RHF_KINSLAYER);
    reset_tale(true, 0);
    metarun_debug_show_run_result(true, 5, 0, 1);
    fixture_assert(scenes == 1 && strstr(summary, "Tale victory") && strstr(summary, "Silmarils: 5/5"));
    fixture_assert(strstr(summary, "final trial is yet to be implemented"));
    metarun_debug_show_run_result(false, 0, 1, 3);
    fixture_assert(scenes == 2 && strstr(summary, "Tale defeat") && strstr(summary, "1 (need 3)"));
    fixture_assert(strstr(summary, "Silmarils: 0/"));
    check_balanced();
    reset_tale(true, 0);
    metar.curses_seen = 0;
    fixture_assert(choose_oath_breaking_curse_ui(1) >= 0 && menus == 1 && !scenes);
    fixture_assert(strstr(notice, log_story_text("Oath of Mercy")));
    fixture_assert(strstr(notice, log_text(" (Banned in this tale)")));
    fixture_assert(strstr(notice, log_text("Curse")));
    curses[0].flags_u = CUR_NOCHOICE;
    metar.curse_stacks[0] = 1;
    fixture_assert(choose_oath_breaking_curse_ui(1) >= 0 && menus == 1 && !scenes);
    check_balanced();
    log_set_language("ui");
    run_mode_set_current(RUN_MODE_BLITZ);
    metarun original = metar;
    fixture_assert(choose_oath_breaking_curse_ui(1) >= 0 && menus == 2 && !scenes);
    fixture_assert(strstr(notice, "Oath of Mercy") && !strstr(notice, "Banned in this tale"));
    metarun_update_on_exit(false, true, 2, 0);
    metarun_update_on_exit(false, true, 2, 0);
    fixture_assert(scenes == 1 && strstr(summary, "2 Silmarils were stolen."));
    fixture_assert(memcmp(&metar, &original, sizeof(metar)) == 0 && !saves);
    check_balanced();
    printf("Minimum %dx%d: choices, RNG, death, escape, Morgoth, oath, Blitz PASS\n",
        fixture_width, fixture_height);
    ui_language_cleanup();
    sdl_ui_text_cache_clear(); sdl_story_font_cache_clear(); term_nuke(&view->t);
    SDL_DestroyRenderer(g_state.renderer); SDL_DestroyWindow(g_state.window); TTF_Quit(); SDL_Quit();
}
'''


if __name__ == "__main__":
    os.environ["SIL_MINIMUM_HELP"] = str(base.ROOT / "lib/help")
    base.OUT = base.ROOT / "scripts/output/minimum-metarun"
    base.HARNESS = base.PREFIX + CHECKS
    base.EXTRA_WRAPS = (
        "screen_save", "screen_load", "screen_push_supporting_panes_hidden",
        "screen_pop_supporting_panes_hidden", "screen_push_touch_pane_hidden",
        "screen_pop_touch_pane_hidden", "sdl_music_play_main", "metarun_save_persistent_settings",
        "save_metaruns", "refresh_current_metar_score", "compute_blessing_pool",
        "kinslayer_try_kill", "print_story", "msg_format", "inkey",
    )
    base.main()
