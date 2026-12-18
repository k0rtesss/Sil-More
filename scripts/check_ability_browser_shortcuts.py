#!/usr/bin/env python3
"""Check desktop shortcuts and localized touch Abilities with real templates."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

from check_monster_scent_save import ENGINE_FIXTURE

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/ability-browser-shortcuts"

HIGHLIGHTS = r'''
#include "cmd/ui/cmd-ui-abilities.c"
#include <assert.h>

/* Exercise the same phrase matcher used when the SDL grid is drawn.
 * The plain terminal fixture stores bytes and cannot check grid colours. */
void check_ability_highlights(void)
{
    const char* locales[] = {"en", "ja", "ko", "zh"};
    for (size_t i = 0; i < N_ELEMENTS(locales); ++i) {
        ui_set_language(locales[i]);
        byte attr = TERM_SLATE;
        char line[256];
        for (int locked = 0; locked < 2; locked++) {
            cptr status = ui_text(locked ? "Locked" : "Available");
            strnfmt(line, sizeof(line), ui_text("%s. Price %d XP."), status, 1000);
            cptr at = strstr(line, status);
            assert(at);
            assert(ability_browser_highlight_match(line, (int)(at - line),
                &attr, true) == (int)strlen(status));
            assert(attr == (locked ? TERM_RED : TERM_L_GREEN));
        }
        cptr melee = ui_text(skill_names_full[S_MEL]);
        strnfmt(line, sizeof(line), ui_text("Skill: %d %s base (%d now)"),
            2, melee, 20);
        cptr at = strstr(line, melee);
        assert(at);
        assert(ability_browser_highlight_match(line, (int)(at - line),
            &attr, true) == (int)strlen(melee));
        assert(attr == ability_skill_color(S_MEL));
        cptr bonus = ui_text("bonus");
        strnfmt(line, sizeof(line), ui_text("  %d slain, giving a %+d bonus"), 6, 3);
        at = strstr(line, bonus);
        assert(at);
        assert(ability_browser_highlight_match(line, (int)(at - line),
            &attr, true) == (int)strlen(bonus));
        assert(attr == TERM_L_GREEN);
    }
    byte attr;
    ui_set_language("ja");
    assert(!ability_browser_highlight_match("注意", 3, &attr, true));
    ui_set_language("ko");
    assert(ability_browser_highlight_match("근접 전투를", 0, &attr, true)
        == (int)strlen("근접 전투"));
    ui_set_language("en");
    assert(!ability_browser_highlight_match("Willow", 0, &attr, true));
    puts("Ability status, skill and bonus colours in English, Japanese, Korean and Chinese PASS.");
}
'''

CHECKS = r'''
#include "sdl-config.h"
#include "tutorial/tutorial.h"
#include "ui/ui-language.h"
#include "ui/menu-click.h"
#undef assert
#define assert(expr) do { if (!(expr)) { fprintf(stderr, "%s (%d)\n", #expr, __LINE__); exit(1); } } while (0)
static const char *input_sequence, *expected_name, *expected_status;
static bool saw_expected, saw_status;
static bool checking_language;
static bool touch, portrait;
static cptr active_locale;
static int toggle_count;
void check_ability_highlights(void);

bool fixture_touch_only(void) { return touch; }
bool fixture_portrait(void) { return portrait; }
int fixture_reserved_rows(void) { return touch ? 3 : 0; }

static bool screen_contains(cptr expected)
{
    char row[256];

    for (int y = 0; y < Term->hgt; y++) {
        memcpy(row, Term->scr->c[y], Term->wid);
        row[Term->wid] = '\0';
        if (strstr(row, expected)) return true;
    }
    return false;
}

static int touch_button(cptr expected)
{
    for (int index = 0; index < ui_menu_click_touch_button_count(); index++) {
        int choice;
        cptr label;
        assert(ui_menu_click_touch_button_get(index, &choice, &label, NULL));
        if (streq(label, expected)) return choice;
    }
    fprintf(stderr, "%s missing touch button %s\n", active_locale, expected);
    exit(1);
}

static void check_utf8_rows(void)
{
    char row[256];

    for (int y = 0; y < Term->hgt; y++) {
        memcpy(row, Term->scr->c[y], Term->wid);
        row[Term->wid] = '\0';
        for (int i = 0; i < Term->wid; ) {
            int bytes = utf8_sequence_len_n(row + i, Term->wid - i);
            assert((unsigned char)row[i] < 128 || bytes > 1);
            i += MAX(1, bytes);
        }
    }
}

static int handle_fixture_touch(int operation)
{
    assert(ui_menu_click_touch_exit_button_active());
    assert(touch_button("Train") != touch_button("Skills"));

    if (operation == 't') {
        /* Open the real Train confirmation, then cancel from the hook. */
        assert(ui_menu_click_handle_choice_action(touch_button("Train"),
            UI_MENU_CLICK_PRIMARY, NULL));
    } else if (operation == 'o') {
        /* Verify that the previous touch really changed the ability state. */
        assert(p_ptr->active_ability[S_MEL][MEL_POWER] == (toggle_count == 0));
        toggle_count++;
        assert(ui_menu_click_handle_choice_action(touch_button("Toggle"),
            UI_MENU_CLICK_PRIMARY, NULL));
    } else if (operation == 'a') {
        assert(touch_button("Learn") != touch_button("Train"));
        /* In the phone layout, the Bulgarian name for Knock Back used to
         * leave just its final letter on a separate line. */
        if (portrait && streq(active_locale, "bg") && !get_sdl_menu_bigger_font())
            assert(screen_contains(ability_display_name(
                &b_info[ability_index(S_MEL, MEL_KNOCK_BACK)])));
        /* Tapping the already selected ability should keep browsing. */
        for (int y = 0; y < Term->hgt; y++) {
            char row[256];
            memcpy(row, Term->scr->c[y], Term->wid);
            row[Term->wid] = '\0';
            if (strstr(row, ability_display_name(&b_info[ability_index(S_MEL, MEL_POWER)]))
                && ui_menu_click_handle_cell(0, y))
                return UI_MENU_CLICK_WAKE_KEY;
        }
        assert(false);
    } else if (operation == 'g') {
        int left, right, top, bottom, offset, maximum;
        if (ui_scroll_area_get_indicator(1, &left, &right, &top, &bottom,
                &offset, &maximum)) {
            assert(ui_scroll_area_select_index(1));
            assert(ui_scroll_area_offset_scroll(maximum));
        } else {
            assert(Term->hgt > 20);
        }
    } else {
        assert(false);
    }
    return UI_MENU_CLICK_WAKE_KEY;
}

static errr terminal_extra(int action, int value)
{
    (void)value;
    if (action != TERM_XTRA_EVENT) return 0;
    assert(input_sequence && *input_sequence);
    if (touch && *input_sequence != 'n') {
        int operation = *input_sequence++;

        if (operation != ESCAPE)
            Term_keypress(handle_fixture_touch(operation));
        else {
            char title[128];
            strnfmt(title, sizeof(title), ui_text("Abilities - %s"),
                ui_text("Melee"));
            assert(!strncmp(Term->scr->c[0], title, strlen(title))
                || !strncmp(Term->scr->c[0], ui_text("Abilities"),
                    strlen(ui_text("Abilities"))));
            if (!screen_contains(ui_text("Information")))
                fprintf(stderr, "%s missing heading %s\n", active_locale,
                    ui_text("Information"));
            assert(screen_contains(ui_text("Information")));
            if (Term->hgt > 20)
                assert(screen_contains(ui_text("Requirements")));
            check_utf8_rows();
            Term_keypress(ESCAPE);
        }
        return 0;
    }
    if (*input_sequence == ESCAPE && (expected_name || expected_status)) {
        char row[256], heading[160];
        if (checking_language && Term->wid == 80) {
            check_utf8_rows();
            if (streq(ui_language(), "uk")) {
                /* The first entry also appears in the description. Check
                 * the next two names in the side-by-side list itself. */
                assert(screen_contains(ability_display_name(
                    &b_info[ability_index(S_MEL, MEL_FINESSE)])));
                assert(screen_contains(ability_display_name(
                    &b_info[ability_index(S_MEL, MEL_KNOCK_BACK)])));
            }
        }
        if (expected_name)
            strnfmt(heading, sizeof(heading), checking_language ? "%s" : "%s:", expected_name);
        for (int y = 0; y < Term->hgt; y++) {
            assert(Term->wid < sizeof(row));
            memcpy(row, Term->scr->c[y], Term->wid);
            row[Term->wid] = '\0';
            if (expected_name && strstr(row, heading)) saw_expected = true;
            if (expected_status && strstr(row, "Follow-Through")) {
                cptr status = strstr(row, expected_status);
                if (status && status + strlen(expected_status) <= row + 43)
                    saw_status = true;
            }
            assert(strncmp(row, "i) ", 3) && strncmp(row, "q) ", 3));
        }
    }
    Term_keypress(*input_sequence++);
    return 0;
}

static void browse(cptr keys, cptr name)
{
    player_type before = *p_ptr;
    input_sequence = keys;
    expected_name = name;
    saw_expected = false;
    saw_status = false;
    Term_flush();
    do_cmd_ability_screen();
    if (name && !saw_expected)
        fprintf(stderr, "Missing %s (UI %s, abilities %s)\n", name, ui_language(), ability_language());
    assert(!*input_sequence && (!name || saw_expected));
    assert(p_ptr->new_exp == before.new_exp);
    assert(p_ptr->energy_use == before.energy_use);
    assert(!memcmp(p_ptr->have_ability, before.have_ability, sizeof(before.have_ability)));
    assert(!memcmp(p_ptr->active_ability, before.active_ability, sizeof(before.active_ability)));
}

static void check_shortcuts(void)
{
    sdl_config_set_defaults(&config);
    assert(Term_resize(96, 36) == 0);
    p_ptr->new_exp = 10000;
    for (int skill = 0; skill < S_MAX; skill++) p_ptr->skill_base[skill] = 20;
    character_generated = false;
    character_icky = 0;
    browse("j\033", "Warden");
    browse("s\033", "Strength");
    browse("i\033\033", "Power");
    browse("q", NULL);
    puts("Classic ability shortcuts: j/s dispatch, i Skills, q exit, reserved labels and unchanged XP/abilities PASS.");
}

static void check_localized_status(void)
{
    const char* locales[] = {"ja", "ko", "zh", "ru", "it"};
    int long_labels = 0;
    /* Check localized status text alongside explicitly English ability names. */
    ability_set_language("en");
    p_ptr->skill_base[S_MEL] = 0;
    for (size_t i = 0; i < N_ELEMENTS(locales); ++i) {
        ui_set_language(locales[i]);
        expected_status = ui_text("locked");
        assert(*expected_status && !streq(expected_status, "locked"));
        if (strlen(expected_status) > 8) ++long_labels;
        browse("\033", NULL);
        assert(saw_status);
    }
    assert(long_labels >= 2);
    puts("Japanese, Korean, Chinese, Russian, and Italian locked labels fit in their ability rows PASS.");
    expected_status = NULL;
    ability_set_language("ui");
}

static void check_ability_languages(void)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    const ability_type *power = &b_info[ability_index(S_MEL, MEL_POWER)];
    cptr english = b_name + power->name;
    checking_language = true;
    ui_set_language("fr");
    assert(streq(ability_display_name(power), "Puissance"));
    ability_set_language("en");
    assert(streq(ability_display_name(power), english));
    assert(streq(ability_display_effect(power), b_text + power->effect));
    assert(streq(ability_display_lore(power), b_text + power->text));
    browse("\033", english);
    ui_set_language("en");
    for (size_t i = 1; i < count; ++i) {
        ability_set_language(locales[i].code);
        assert(streq(ui_language(), "en"));
        assert(!streq(ability_display_name(power), english));
        for (int id = 0; id < z_info->b_max; ++id) {
            const ability_type *ability = &b_info[id];
            if (!ability->name) continue;
            assert(ability_display_name(ability) != b_name + ability->name);
            assert(ability_display_effect(ability) != b_text + ability->effect);
            cptr lore = ability_display_lore(ability);
            assert(lore && *lore && !streq(lore, b_text + ability->text));
            op_ptr->opt[OPT_generic] = true;
            cptr alternate = ability_display_lore(ability);
            assert(alternate && *alternate && !streq(alternate, lore));
            assert(!streq(alternate, b_text + ability->text));
            op_ptr->opt[OPT_generic] = false;
        }
        browse("\033", ability_display_name(power));
    }
    assert(streq(english, "Power"));
    ability_set_language("ja");
    cptr japanese = ability_display_name(power);
    ui_preview_language("ru");
    assert(streq(ability_language(), "ja") && ability_display_name(power) == japanese);
    /* A missing pack must preserve the template even with a non-English UI. */
    ui_language_cleanup();
    cptr help = ANGBAND_DIR_HELP;
    ANGBAND_DIR_HELP = ANGBAND_DIR_DATA;
    assert(ability_display_name(power) == english);
    assert(ability_display_effect(power) == b_text + power->effect);
    assert(ability_display_lore(power) == b_text + power->text);
    ANGBAND_DIR_HELP = help;
    ui_language_cleanup();
    ui_preview_language("en");
    checking_language = false;
    ability_set_language("ui");
    puts("Ability names and effects from real templates, independent UI and English override PASS.");
}

static void check_touch_localization(void)
{
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);

    p_ptr->skill_base[S_MEL] = 20;
    checking_language = true;
    assert(Term_resize(80, 24) == 0);
    for (size_t i = 0; i < locale_count; ++i) {
        ui_set_language(locales[i].code);
        for (int big = 0; big < 2; ++big) {
            config.menu_bigger_font[SDL_MENU_FONT_ABILITIES] = big;
            browse("\033", ability_display_name(&b_info[ability_index(S_MEL, MEL_POWER)]));
        }
    }
    checking_language = false;
    printf("Desktop Abilities: %zu locales, 80x24, both font modes PASS.\n", locale_count);

    touch = true;
    for (size_t i = 0; i < locale_count; ++i) {
        active_locale = locales[i].code;
        ui_set_language(active_locale);

        for (int big = 0; big < 2; big++) {
            config.menu_bigger_font[SDL_MENU_FONT_ABILITIES] = big;
            portrait = true;
            assert(Term_resize(45, 50) == 0);
            browse("atng\033", NULL);

            portrait = false;
            assert(Term_resize(30, 16) == 0);
            browse("g\033", NULL);
        }
    }
    ui_set_language("en");
    p_ptr->have_ability[S_MEL][MEL_POWER] = true;
    p_ptr->innate_ability[S_MEL][MEL_POWER] = true;
    p_ptr->active_ability[S_MEL][MEL_POWER] = true;
    toggle_count = 0;
    browse("oo\033", NULL);
    assert(toggle_count == 2);
    puts("Touch Toggle changes the selected ability without spending XP PASS.");
    ui_language_cleanup();
    printf("Touch Abilities: %zu locales, 45x50 and 30x16, both font modes PASS.\n",
        locale_count);
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = ENGINE_FIXTURE[:ENGINE_FIXTURE.index("static const char* guids[]")]
    setup = ENGINE_FIXTURE[ENGINE_FIXTURE.index("int main(int argc,char** argv)"):]
    setup = setup[:setup.index("    check_templates();")].replace(
        "assert(argc==3);", "assert(argc==4); ANGBAND_DIR_HELP=argv[3];")
    source = OUT / "check.c"
    source.write_text(prefix + CHECKS + setup +
                      "    check_shortcuts(); check_ability_languages(); check_localized_status(); check_ability_highlights(); check_touch_localization(); SDL_Quit(); return 0;\n}\n", encoding="utf-8")
    cmake = BUILD / "CMakeFiles/sil-more.dir"
    objects = shlex.split((cmake / "objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + obj + '"' for obj in objects
                                  if not obj.endswith(("/src/main.c.obj",
                                                       "/cmd-ui-abilities.c.obj"))),
                        encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    exe = OUT / "check.exe"
    compiler = ["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0",
                "@CMakeFiles/sil-more.dir/includes_C.rsp"]
    abilities = OUT / "abilities.obj"
    highlight_source = OUT / "highlights.c"
    highlight_source.write_text(HIGHLIGHTS, encoding="utf-8")
    subprocess.run([*compiler, "-Dsdl_touch_only_device_active=fixture_touch_only",
                    "-Dsdl_mobile_portrait_layout_active=fixture_portrait",
                    "-Dsdl_touch_menu_button_reserved_rows=fixture_reserved_rows", "-c",
                    str(highlight_source), "-o", str(abilities)],
                   cwd=BUILD, env=env, check=True)
    subprocess.run([*compiler, str(source), str(abilities), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="fixture-", dir=OUT) as state:
        subprocess.run([str(exe), str(ROOT / "lib/edit"), state, str(ROOT / "lib/help")], cwd=state,
                       env=env, check=True, timeout=15)


if __name__ == "__main__":
    main()
