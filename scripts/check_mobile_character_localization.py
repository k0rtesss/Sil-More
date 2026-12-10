#!/usr/bin/env python3
"""Render the production character sheet in every locale at phone densities."""

import os

import check_phone_screens_layout as fixture


TRACE = r'''
#include "ui/ui-language.h"
#include "tutorial/tutorial.h"

static bool record_character;
static cptr character_locale;
static char character_text[32768];

static void record_character_text(cptr text, int width, int height,
    const SDL_FRect* source)
{
    if (!record_character) return;
    if (source->w + 1 < width || source->h + 1 < height) {
        fprintf(stderr, "%s %dx%d Big Font %d cropped '%s': %dx%d -> %.1fx%.1f\n",
            character_locale, fixture_width, fixture_height, config.bigger_font,
            text, width, height, source->w, source->h);
        fixture_assert(false);
    }
    SDL_strlcat(character_text, text, sizeof(character_text));
    SDL_strlcat(character_text, "\n", sizeof(character_text));
}
'''

CHECK = r'''
/* Ignore layout separators, so wrapped words and space-delimited phrases
 * compare the same way as they do on a single rendered line. */
static void normalize_character_text(cptr source, char* result, size_t size)
{
    size_t cursor = 0;
    for (size_t i = 0; source[i] && cursor + 1 < size; i++) {
        unsigned char ch = (unsigned char)source[i];
        if (ch >= 128 || isalnum(ch))
            result[cursor++] = (char)ch;
    }
    result[cursor] = '\0';
}

static void check_character_localization(void)
{
    static const cptr normal[] = {"Vitals", "Turn", "Health", "Voice",
        "Depth timer", "Attributes", "Skills", "Melee", "Perception", "Traits",
        "Abilities", "Increase", "Help", "Back"};
    static const cptr big_font[] = {"Character sheet", "Overview", "Turn",
        "Health", "Voice", "Depth timer", "Attributes", "Skills", "Melee",
        "Perception", "Traits", "Background", "Powers", "Story", "Help", "Back"};
    static player_race race;
    static character_profile hero;
    static char hero_titles[] = " the Fixture";
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);

    p_info = &race;
    c_info = &hero;
    c_name = hero_titles;
    race.flags = RHF_MEL_AFFINITY | RHF_PER_AFFINITY | RHF_BOW_PROFICIENCY;
    SDL_strlcpy(op_ptr->full_name, "Hero", sizeof(op_ptr->full_name));
    SDL_strlcpy(p_ptr->history, "Authored biography.", sizeof(p_ptr->history));
    turn = 5;
    playerturn = 3;
    p_ptr->depth = 1;
    p_ptr->chp = 36;
    p_ptr->mhp = 40;
    p_ptr->csp = 29;
    p_ptr->msp = 30;
    ANGBAND_DIR_HELP = SDL_getenv("SIL_CHARACTER_HELP");
    ANGBAND_DIR_XTRA = SDL_getenv("SIL_CHARACTER_XTRA");
    tutorial_set_language("en");

    for (size_t i = 0; i < locale_count; i++) {
        character_locale = locales[i].code;
        ui_set_language(character_locale);
        for (int big = 0; big < 2; big++) {
            fixture_set_all_fonts(big);
            ui_menu_click_begin();
            sdl_character_sheet_screen_begin_live(-1);
            g_sdl_character_sheet_screen.debug_page = 0;
            character_text[0] = '\0';
            record_character = true;
            fixture_assert(sdl_render_current_window_frame());
            if (streq(character_locale, "ru")) capture("character-ru");
            if (big) {
                for (int page = 1; page < g_sdl_character_sheet_screen.debug_page_count; page++) {
                    g_sdl_character_sheet_screen.debug_page = page;
                    fixture_assert(sdl_render_current_window_frame());
                }
            }
            record_character = false;
            char text[sizeof(character_text)];
            normalize_character_text(character_text, text, sizeof(text));
            const cptr* expected = big ? big_font : normal;
            int count = big ? N_ELEMENTS(big_font) : N_ELEMENTS(normal);
            for (int j = 0; j < count; j++) {
                char label[256];
                normalize_character_text(ui_text(expected[j]), label, sizeof(label));
                if (!strstr(text, label))
                    fprintf(stderr, "%s missing '%s'\n", character_locale, ui_text(expected[j]));
                fixture_assert(strstr(text, label));
            }
            fixture_assert(strstr(text, "Authoredbiography"));
            fixture_assert(strstr(text, "HerotheFixture"));
            sdl_character_sheet_screen_hide();
            ui_menu_click_clear();
        }
    }
    printf("%dx%d character sheet in %zu locales, both fonts: PASS\n",
        fixture_width, fixture_height, locale_count);
}
'''


def main():
    fixture.OUT = fixture.ROOT / "scripts/output/localized-character-check"
    screens = (fixture.ROOT / "src/sdl/ui/sdl-screens.c").read_text(encoding="utf-8")
    start = screens.index("static SDL_FRect sdl_char_sheet_draw_text_aligned(")
    render = "sdl_ui_render_text_texture(texture, &src, &dst);"
    index = screens.index(render, start)
    screens = (screens[:index]
               + "record_character_text(text, text_w, text_h, &src);\n    "
               + screens[index:])
    fixture.HARNESS = fixture.HARNESS.replace(
        '#include "sdl/ui/sdl-screens.c"', TRACE + screens, 1)
    fixture.HARNESS = fixture.HARNESS.replace(
        "static void check(int width,int height)",
        CHECK + "\nstatic void check(int width,int height)", 1)
    marker = '    if(SDL_getenv("SIL_MAIN_MENU_TEST_ONLY")) {'
    assert marker in fixture.HARNESS
    fixture.HARNESS = fixture.HARNESS.replace(
        marker, "    check_character_localization(); goto cleanup;\n" + marker, 1)
    os.environ["SIL_CHARACTER_HELP"] = str(fixture.ROOT / "lib/help")
    os.environ["SIL_CHARACTER_XTRA"] = str(fixture.ROOT / "lib/xtra")
    fixture.main()


if __name__ == "__main__":
    main()
