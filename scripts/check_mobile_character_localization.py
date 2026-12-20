#!/usr/bin/env python3
"""Render the production character sheet in every locale at phone densities."""

import os

import check_phone_screens_layout as fixture


TRACE = r'''
#include "ui/ui-language.h"
#include "tutorial/tutorial.h"

static bool record_character;
static bool check_character_command;
static cptr character_locale;
static char character_text[32768];
static SDL_FRect character_text_rects[512];
static int character_text_rect_count;
static SDL_FRect character_timer_bar;
static void check_character_frame(void);

static void record_character_text(cptr text, int width, int height,
    const SDL_FRect* source, const SDL_FRect* target)
{
    if (!record_character) return;
    if (source->w + 1 < width || source->h + 1 < height) {
        fprintf(stderr, "%s %dx%d Big Font %d cropped '%s': %dx%d -> %.1fx%.1f\n",
            character_locale, fixture_width, fixture_height, config.bigger_font,
            text, width, height, source->w, source->h);
        fixture_assert(false);
    }
    if (strstr(text, "Hero")) {
        SDL_FRect shortcut = sdl_menu_font_button_bounds();
        fixture_assert(!SDL_HasRectIntersectionFloat(target, &shortcut));
    }
    fixture_assert(character_text_rect_count < N_ELEMENTS(character_text_rects));
    character_text_rects[character_text_rect_count++] = *target;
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

static const struct {
    cptr label;
    int kind;
} inspected_rows[] = {
    { "Health", CHARACTER_SHEET_ITEM_VALUE },
    { "Minimum depth progress", CHARACTER_SHEET_ITEM_VALUE },
    { "Deep Call", CHARACTER_SHEET_ITEM_VALUE },
    { "Str", CHARACTER_SHEET_ITEM_VALUE },
    { "Melee", CHARACTER_SHEET_ITEM_SKILL },
    { "melee", CHARACTER_SHEET_ITEM_TRAIT },
    { "Master Artisan", CHARACTER_SHEET_ITEM_TRAIT },
    { "Theme", CHARACTER_SHEET_ITEM_VALUE },
};

static void check_character_tooltip(cptr text)
{
    const float max_width = 280.0f;
    TTF_Font* font = sdl_story_font_for_height_slot(28, SDL_STORY_FONT_SLOT_MENU);
    byte attrs[SDL_CHAR_SHEET_DETAIL_DESC_LEN];
    sdl_char_sheet_tooltip_run runs[SDL_CHAR_SHEET_TOOLTIP_MAX_RUNS];
    int lines;
    float width;

    fixture_assert(font);
    sdl_char_sheet_tooltip_attrs(text, TERM_L_BLUE, attrs, sizeof(attrs));
    int count = sdl_char_sheet_tooltip_layout(font, text, attrs, max_width,
        runs, N_ELEMENTS(runs), &lines, &width);
    fixture_assert(count > 0 && lines > 1 && width <= max_width + 1);
    fixture_assert(runs[count - 1].start + runs[count - 1].len == strlen(text));
}

static void check_character_hits(bool* seen)
{
    for (int i = 0; i < g_sdl_character_sheet_screen.hit_count; i++) {
        const sdl_character_sheet_hit* hit = &g_sdl_character_sheet_screen.hits[i];
        const sdl_character_sheet_live_item* item =
            sdl_char_sheet_live_item_by_choice(hit->choice);
        if (!item)
            continue;
        for (size_t j = 0; j < N_ELEMENTS(inspected_rows); j++) {
            if (item->kind != inspected_rows[j].kind
                || !streq(item->source_label, inspected_rows[j].label))
                continue;
            fixture_assert(hit->rect.w > 0 && hit->rect.h > 0 && hit->desc[0]);
            if (item->kind == CHARACTER_SHEET_ITEM_VALUE
                && !streq(item->source_label, "Str")) {
                char full[640];
                character_sheet_format_vital_description(item->source_label,
                    full, sizeof(full));
                fixture_assert(streq(hit->desc, full));
                if (streq(item->source_label, "Minimum depth progress")
                    && character_timer_bar.w > 0) {
                    SDL_FRect panel;
                    fixture_assert(sdl_char_sheet_panel_rect("Vitals", &panel));
                    float right = panel.x;
                    for (int k = 0; k < character_text_rect_count; k++) {
                        SDL_FRect r = character_text_rects[k];
                        /* Only compare the text in the other Vitals rows. */
                        if (r.x >= panel.x && r.x < panel.x + panel.w
                            && r.y >= panel.y + hit->rect.h - 1
                            && r.y < panel.y + panel.h
                            && fabsf(r.y - hit->rect.y) > 1)
                            right = MAX(right, r.x + r.w);
                    }
                    float bar_right = character_timer_bar.x + character_timer_bar.w;
                    if (bar_right > right + 1)
                        fprintf(stderr, "%s %dx%d timer ends at %.1f, widest row at %.1f\n",
                            character_locale, fixture_width, fixture_height,
                            bar_right, right);
                    fixture_assert(bar_right <= right + 1);
                    fixture_assert(fabsf(hit->rect.x + hit->rect.w - bar_right) < 1);
                }
                if (!seen[j] && language_is_cjk(character_locale)
                    && streq(item->source_label, "Health")) {
                    check_character_tooltip(hit->desc);
                    byte attrs[sizeof(full)];
                    sdl_char_sheet_tooltip_attrs(full, TERM_WHITE, attrs, sizeof(attrs));
                    fixture_assert(attrs[0] == TERM_L_BLUE);
                    fixture_assert(memchr(attrs, TERM_L_RED, strlen(full)));
                    fixture_assert(memchr(attrs, TERM_L_GREEN, strlen(full)));
                    for (int k = 1; full[k]; ++k)
                        if (((unsigned char)full[k] & 0xc0) == 0x80)
                            fixture_assert(attrs[k] == attrs[k-1]);
                }
            }
            seen[j] = true;
        }
    }
}

static void check_character_frame(void)
{
    static int english_body, english_history;
    bool seen[N_ELEMENTS(inspected_rows)] = {0};
    bool preview = g_sdl_character_sheet_screen.context
        == SDL_CHARACTER_SHEET_BIRTH_PREVIEW;
    bool big = get_sdl_menu_bigger_font() && !preview;
    bool suppressed = g_suppress_layout_refresh_present;

    fixture_assert(preview || g_sdl_character_sheet_screen.context
        == SDL_CHARACTER_SHEET_LIVE);
    g_suppress_layout_refresh_present = false;
    g_sdl_character_sheet_screen.debug_page = 0;
    character_text[0] = '\0';
    record_character = true;
    for (int page = 0; ; page++) {
        g_sdl_character_sheet_screen.debug_page = page;
        character_text_rect_count = 0;
        SDL_zero(character_timer_bar);
        fixture_assert(sdl_render_current_window_frame());
        if (!big)
            fixture_assert(character_timer_bar.w > 0);
        check_character_hits(seen);
        if (streq(ui_language(), "ru") && !preview && page == 0)
            capture("character-ru");
        if (!big || page + 1 >= g_sdl_character_sheet_screen.debug_page_count)
            break;
    }
    record_character = false;
    g_suppress_layout_refresh_present = suppressed;

    if (!preview && !big) {
        int body = g_sdl_character_sheet_screen.last_body_px;
        int history = g_sdl_character_sheet_screen.last_desc_px;
        if (streq(character_locale, "en")) {
            english_body = body;
            english_history = history;
        }
        /* A long label should fit in its cell without halving the size of
         * the other stats and the very same biography. */
        int minimum_percent = fixture_width < fixture_height ? 90 : 70;
        if (100 * body < minimum_percent * english_body
            || 100 * history < minimum_percent * english_history)
            fprintf(stderr, "%s %dx%d body %d/%d history %d/%d\n",
                character_locale, fixture_width, fixture_height, body,
                english_body, history, english_history);
        fixture_assert(english_body > 0 && english_history > 0);
        fixture_assert(100 * body >= minimum_percent * english_body);
        fixture_assert(100 * history >= minimum_percent * english_history);
    }

    for (size_t i = 0; i < N_ELEMENTS(inspected_rows); i++) {
        if (!seen[i])
            fprintf(stderr, "%s missing interactive row '%s' (big %d preview %d)\n",
                character_locale, inspected_rows[i].label, big, preview);
        fixture_assert(seen[i]);
    }
}

static void check_character_label(cptr text, cptr expected)
{
    char normalized[256];
    normalize_character_text(expected, normalized, sizeof(normalized));
    if (!strstr(text, normalized))
        fprintf(stderr, "%s missing '%s'\n", character_locale, expected);
    fixture_assert(strstr(text, normalized));
}

static void check_birth_details(void)
{
    birth_compact_flag_line traits[16];
    char label[128], hint[SDL_CHAR_SHEET_TOOLTIP_LEN], expected[128];
    if (language_is_cjk(character_locale)) {
        byte attrs[sizeof(hint)];
        strnfmt(hint, sizeof(hint),
            ui_text("%s Cost to raise now: %d. Tap to select; tap the selected row to increase, long tap the selected row to decrease."),
            ui_text("Strength"), 137);
        cptr number = strstr(hint, "137");
        fixture_assert(number);
        sdl_char_sheet_tooltip_attrs(hint, TERM_WHITE, attrs, sizeof(attrs));
        fixture_assert(attrs[number - hint] == TERM_ORANGE);
        fixture_assert(attrs[number - hint + 3] == TERM_WHITE);
        fixture_assert(memchr(attrs, TERM_UMBER, strlen(hint)));
        fixture_assert(memchr(attrs, TERM_L_GREEN, strlen(hint)));
    }
    g_sdl_character_sheet_screen.context = SDL_CHARACTER_SHEET_BIRTH_STATS;
    g_sdl_character_sheet_screen.points_left = 1;
    sdl_char_sheet_birth_balance(label, sizeof(label));
    strnfmt(expected, sizeof(expected), ui_text("Points Left: %d"), 1);
    fixture_assert(streq(label, expected));
    g_sdl_character_sheet_screen.context = SDL_CHARACTER_SHEET_BIRTH_SKILLS;
    g_sdl_character_sheet_screen.points_left = 500;
    sdl_char_sheet_birth_balance(label, sizeof(label));
    strnfmt(expected, sizeof(expected), ui_text("XP Left: %d"), 500);
    fixture_assert(streq(label, expected));
    sdl_character_sheet_screen_hide();

    if (!streq(character_locale, "en")) {
        char full[SDL_CHAR_SHEET_DETAIL_DESC_LEN];
        birth_format_ability_hint(S_MEL, MEL_THROWING, full, sizeof(full));
        fixture_assert(strstr(full, ability_display_effect(&b_info[3])));
        g_sdl_character_sheet_screen.context = SDL_CHARACTER_SHEET_BIRTH_SELECT;
        g_sdl_character_sheet_screen.select_detail_count = 0;
        sdl_character_sheet_screen_add_select_detail(
            ability_display_name(&b_info[3]), TERM_WHITE, full);
        g_sdl_character_sheet_screen.hover_choice = SDL_CHAR_SHEET_INFO_CHOICE_BASE;
        sdl_char_sheet_add_hit((SDL_FRect){10, 10, 200, 30},
            SDL_CHAR_SHEET_INFO_CHOICE_BASE, full, TERM_WHITE);
        fixture_assert(g_sdl_character_sheet_screen.hit_count > 0);
        const sdl_character_sheet_hit* hit = &g_sdl_character_sheet_screen.hits[
            g_sdl_character_sheet_screen.hit_count - 1];
        int kept = utf8_safe_prefix_len(full, sizeof(hit->desc) - 1);
        fixture_assert(strlen(hit->desc) == (size_t)kept);
        fixture_assert(!memcmp(hit->desc, full, kept));
        fixture_assert(streq(sdl_char_sheet_hover_desc(NULL, NULL), full));
        check_character_tooltip(full);
        sdl_char_sheet_render_hover_tooltip();
        fixture_assert(g_sdl_char_sheet_hover_tooltip_rect.h > 0);
        fixture_assert(g_sdl_char_sheet_hover_tooltip_rect.y >= 0);
        fixture_assert(g_sdl_char_sheet_hover_tooltip_rect.y
            + g_sdl_char_sheet_hover_tooltip_rect.h <= fixture_height + 1);
        sdl_character_sheet_screen_hide();
    }

    u32b saved_flags = c_info[0].flags_u;
    c_info[0].flags_u |= UNQ_WIL_FIN | UNQ_WIL_TURIN | UNQ_MEL_MAEDHROS;
    int count = collect_character_trait_lines(0, 0, false, traits,
        N_ELEMENTS(traits), NULL);
    c_info[0].flags_u = saved_flags;
    fixture_assert(count == 7);
    for (int i = 0; i < count; ++i) {
        const birth_compact_flag_line* trait = &traits[i];
        birth_format_trait_detail(trait, label, sizeof(label), hint, sizeof(hint));
        if (trait->trait_score) {
            if (streq(character_locale, "en"))
                fixture_assert(streq(label, trait->txt));
            else {
                strnfmt(expected, sizeof(expected), "%s+", ui_text(trait->desc_label));
                fixture_assert(streq(label, expected));
            }
        } else {
            cptr desc = character_sheet_trait_description(trait->txt);
            fixture_assert(streq(label, ui_text(trait->txt)));
            fixture_assert(desc[0] && strstr(hint, desc));
        }
        fixture_assert(strstr(hint, label));
    }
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
    static character_profile heroes[2];
    static char hero_titles[] = "Hero\0 the Fixture";
    static char biography[] = "Authored biography.";
    static byte terrain[1][MAX_DUNGEON_WID];
    /* ability.txt serials drive the localized title lookup. */
    static ability_type songs[153];
    static char song_names[] = "\0Song of Staying\0Song of Slaying\0Throwing";
    static char text[] = "\0English effect";
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);

    p_info = &race;
    c_info = heroes;
    z_info->c_max = N_ELEMENTS(heroes);
    heroes[0].alt_name = sizeof("Hero");
    c_name = hero_titles;
    c_text = biography;
    cave_feat = terrain;
    race.flags = RHF_MEL_AFFINITY | RHF_PER_AFFINITY | RHF_BOW_PROFICIENCY;
    heroes[0].flags_u = UNQ_SMT_FEANOR;
    heroes[1] = heroes[0];
    z_info->b_max = N_ELEMENTS(songs);
    b_info = songs;
    b_name = song_names;
    b_text = text;
    songs[3].name = sizeof("\0Song of Staying\0Song of Slaying");
    songs[3].skilltype = S_MEL;
    songs[3].abilitynum = MEL_THROWING;
    songs[3].effect = 1;
    songs[152].name = 1;
    songs[152].skilltype = S_SNG;
    songs[152].abilitynum = SNG_STAYING;
    songs[149].name = sizeof("\0Song of Staying");
    songs[149].skilltype = S_SNG;
    songs[149].abilitynum = SNG_SLAYING;
    SDL_strlcpy(op_ptr->full_name, "Hero", sizeof(op_ptr->full_name));
    SDL_strlcpy(p_ptr->history, "Authored biography.", sizeof(p_ptr->history));
    turn = 5;
    playerturn = 3;
    p_ptr->depth = 1;
    p_ptr->chp = 36;
    p_ptr->mhp = 40;
    p_ptr->csp = 29;
    p_ptr->msp = 30;
    p_ptr->song1 = SNG_STAYING;
    p_ptr->song2 = SNG_SLAYING;
    ANGBAND_DIR_HELP = SDL_getenv("SIL_CHARACTER_HELP");
    ANGBAND_DIR_XTRA = SDL_getenv("SIL_CHARACTER_XTRA");
    tutorial_set_language("en");
    set_sdl_gameplay_tutorial_mode(TUTORIAL_MODE_DISABLED);
    g_suppress_layout_refresh_present = true;

    for (size_t i = 0; i < locale_count; i++) {
        character_locale = locales[i].code;
        ui_set_language(character_locale);
        if (!streq(character_locale, "en"))
            fixture_assert(!streq(ui_text("Master Artisan"), "Master Artisan"));
        check_birth_details();
        for (int big = 0; big < 2; big++) {
            fixture_set_all_fonts(big);
            p_ptr->oaths_broken = 1;
            check_character_command = true;
            do_cmd_character_sheet();
            check_character_command = false;
            char text[sizeof(character_text)];
            normalize_character_text(character_text, text, sizeof(text));
            if (streq(character_locale, "tr")) {
                char grouped[32];
                ui_grouped_number(grouped, sizeof(grouped), 1234567);
                fixture_assert(streq(grouped, "1.234.567"));
                fixture_assert(strstr(character_text, "0,0 / 100,0"));
                fixture_assert(strstr(character_text, "%100"));
                if (big) fixture_assert(strstr(character_text, "%0"));
            }
            const cptr* expected = big ? big_font : normal;
            int count = big ? N_ELEMENTS(big_font) : N_ELEMENTS(normal);
            for (int j = 0; j < count; j++)
                check_character_label(text, ui_text(expected[j]));
            char title[128];
            strnfmt(title, sizeof(title), ui_text("%s the Oathbreaker"), "Hero");
            check_character_label(text, title);
            check_character_label(text, ui_text("Master Artisan"));
            check_character_label(text, streq(character_locale, "en")
                ? "Staying" : ui_text("Song of Staying"));
            check_character_label(text, streq(character_locale, "en")
                ? "Slaying" : ui_text("Song of Slaying"));
            fixture_assert(strstr(text, "Authoredbiography"));

            p_ptr->oaths_broken = 0;
            check_character_command = true;
            character_sheet_show_birth_preview();
            check_character_command = false;
            normalize_character_text(character_text, text, sizeof(text));
            check_character_label(text, "Hero the Fixture");
            check_character_label(text, ui_text("Master Artisan"));
            check_character_label(text, ui_text("Continue to Stats"));
        }
    }
    /* With English controls, exercise actual catalogue titles and long
     * biographies in both the regular and paged layouts. */
    ui_set_language("en");
    p_ptr->pcharacter = 1;
    const char* samples[] = { "ru", "ja", "zh", "ko", "tr" };
    for (size_t i = 0; i < N_ELEMENTS(samples); i++) {
        character_locale = samples[i];
        character_set_language(character_locale);
        cptr story = character_display_history();
        fixture_assert(strlen(story) > 160);
        char title[128];
        character_format_title(title, sizeof(title), 1, NULL);
        for (int big = 0; big < 2; big++) {
            fixture_set_all_fonts(big);
            check_character_command = true;
            do_cmd_character_sheet();
            check_character_command = false;
            char text[sizeof(character_text)];
            normalize_character_text(character_text, text, sizeof(text));
            check_character_label(text, title);
            /* A wrapped title may end with the first word of the story
             * (e.g. Fëanor above Fëanor’un). Start at the Background page
             * in the paged layout, then check every line through the end. */
            char* history = big ? strstr(character_text, "\nBackground\n")
                                : character_text;
            fixture_assert(history);
            cptr remaining = story;
            for (char* line = strtok(history, "\n"); line && *remaining;
                 line = strtok(NULL, "\n")) {
                while (*remaining == ' ') remaining++;
                size_t len = strlen(line);
                if (strncmp(remaining, line, len) == 0)
                    remaining += len;
            }
            if (*remaining)
                fprintf(stderr, "%s big %d missing history from %.80s\n",
                    character_locale, big, remaining);
            fixture_assert(!*remaining);
        }
    }
    printf("%dx%d live character sheet and birth preview in %zu locales, both fonts: PASS\n",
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
               + "record_character_text(text, text_w, text_h, &src, &dst);\n    "
               + screens[index:])
    start = screens.index("float sdl_char_sheet_draw_labeled_line(")
    index = screens.index("SDL_RenderFillRect(g_state.renderer, &bg);", start)
    screens = (screens[:index]
               + "if (record_character) character_timer_bar = bg;\n            "
               + screens[index:])
    # SDL already includes the unguarded externs.h declarations.
    birth = (fixture.ROOT / "src/birth/birth-internal.h").read_text(
        encoding="utf-8").replace('#include "externs.h"', '')
    fixture.HARNESS = fixture.HARNESS.replace(
        '#include "sdl/ui/sdl-screens.c"', TRACE + birth + "\n" + screens, 1)
    fixture.HARNESS = fixture.HARNESS.replace(
        "static void check(int width,int height)",
        CHECK + "\nstatic void check(int width,int height)", 1)
    fixture.HARNESS = fixture.HARNESS.replace(
        "char __wrap_inkey(void)\n{\n",
        "char __wrap_inkey(void)\n{\n"
        "    if (check_character_command) { check_character_frame(); return ESCAPE; }\n",
        1)
    marker = '    if(SDL_getenv("SIL_MAIN_MENU_TEST_ONLY")) {'
    assert marker in fixture.HARNESS
    fixture.HARNESS = fixture.HARNESS.replace(
        marker, "    check_character_localization(); goto cleanup;\n" + marker, 1)
    os.environ["SIL_CHARACTER_HELP"] = str(fixture.ROOT / "lib/help")
    os.environ["SIL_CHARACTER_XTRA"] = str(fixture.ROOT / "lib/xtra")
    fixture.main()


if __name__ == "__main__":
    main()
