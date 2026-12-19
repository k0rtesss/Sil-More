#!/usr/bin/env python3
"""Replay first-start choices with the Windows build and a disposable SDL config."""

import os
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
TARGET = "CMakeFiles/sil-more.dir"
SHELL = Path("C:/msys64")
WRAPS = (
    "ui_question_ask_language", "ui_question_ask_overlay", "save_pane_config_to_json",
    "screen_save", "screen_load", "screen_push_supporting_panes_hidden",
    "screen_pop_supporting_panes_hidden", "screen_push_touch_pane_hidden",
    "screen_pop_touch_pane_hidden",
)

HARNESS = r'''
#include "angband.h"
#include "externs.h"
#include "init/init-lifecycle.h"
#include "sdl-config.h"
#include "ui/question.h"
#include "ui/ui-language.h"

#include <assert.h>

enum page { LANGUAGE, TUTORIAL, TEXT, BLITZ };
struct step {
    enum page page;
    int highlighted;
    int choice;
    const char* language;
};

static const char* settings_path;
static const struct step* next_step;
static const struct step* last_step;
static cptr initial_ui, initial_tutorial;
static tutorial_mode initial_mode;
static bool initial_less;
static bool initial_blitz;
static int saves;
static int overlay_depth;

bool game_in_progress;

/* WELCOME_TRANSLATION_KEYS */

static int continue_choice(void)
{
    size_t count;
    tutorial_available_locales(&count);
    return (int)count;
}

static void check_translations(void)
{
    for (size_t i = 0; i < N_ELEMENTS(welcome_keys); ++i) {
        cptr translated = ui_text(welcome_keys[i]);
        assert(translated && translated[0]);
        if (!streq(ui_language(), "en")) {
            if (streq(translated, welcome_keys[i]))
                fprintf(stderr, "%s untranslated: %s\n", ui_language(), welcome_keys[i]);
            assert(!streq(translated, welcome_keys[i]));
        }
    }
}

void __wrap_screen_save(void) { assert(overlay_depth++ == 0); }
void __wrap_screen_push_supporting_panes_hidden(void) { assert(overlay_depth++ == 1); }
void __wrap_screen_push_touch_pane_hidden(void) { assert(overlay_depth++ == 2); }
void __wrap_screen_pop_touch_pane_hidden(void) { assert(overlay_depth-- == 3); }
void __wrap_screen_pop_supporting_panes_hidden(void) { assert(overlay_depth-- == 2); }
void __wrap_screen_load(void) { assert(overlay_depth-- == 1); }

bool __wrap_save_pane_config_to_json(void)
{
    ++saves;
    assert(sdl_config_welcome_complete());
    assert(sdl_config_save(settings_path, &config, NULL, 0));
    return true;
}

static int choose(enum page page, int highlighted)
{
    assert(overlay_depth == 3);
    assert(next_step != last_step);
    assert(!sdl_config_welcome_complete() && saves == 0);
    assert(get_sdl_gameplay_tutorial_mode() == initial_mode);
    assert(minimum_text_mode == initial_less && load_blitz_by_default == initial_blitz);
    assert(streq(ui_preferred_language(), initial_ui));
    assert(streq(tutorial_language(), initial_tutorial));
    const struct step* step = next_step++;
    assert(step->page == page && step->highlighted == highlighted);
    if (step->language)
        assert(streq(ui_language(), step->language));
    return step->choice;
}

int __wrap_ui_question_ask_language(cptr title, cptr desc,
    const ui_question_option* options, int count, int highlighted)
{
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);
    check_translations();
    assert(streq(title, ui_text("A word from the developer")));
    assert(strstr(desc, ui_text("Select a language to preview this message, then choose Continue.")));
    assert(count == (int)locale_count + 1);
    for (int i = 0; i < (int)locale_count; ++i) {
        assert(!options[i].disabled);
        if (streq(locales[i].code, "en"))
            assert(streq(options[i].label, ui_text("English (strongly recommended)")));
        else
            assert(streq(options[i].label, locales[i].name));
    }
    assert(streq(options[locale_count].label, ui_text("Continue")));
    return choose(LANGUAGE, highlighted);
}

int __wrap_ui_question_ask_overlay(cptr title, cptr desc,
    const ui_question_option* options, int count, int y, int x, int highlighted)
{
    check_translations();
    assert(desc[0] && y == UI_QUESTION_GLOBAL && x == UI_QUESTION_GLOBAL);
    assert(streq(options[count - 1].label, "Back"));
    if (streq(title, "Choose your tutorial")) {
        assert(count == 4);
        return choose(TUTORIAL, highlighted);
    }
    assert(count == 3);
    if (streq(title, "How much would you like to read?")) {
        assert(streq(desc, option_desc[OPT_minimum_text_mode]));
        if (!streq(ui_language(), "en")) assert(!streq(ui_text(desc), desc));
        return choose(TEXT, highlighted);
    }
    assert(streq(title, "Finally, a word about Blitz"));
    return choose(BLITZ, highlighted);
}

static int language_index(const char* code)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    for (size_t i = 0; i < count; ++i)
        if (streq(locales[i].code, code)) return (int)i;
    assert(false);
    return -1;
}

static void reset(void)
{
    remove(settings_path);
    saves = 0;
    sdl_config_load_app_options(settings_path);
    assert(!sdl_config_welcome_complete());
    initial_mode = get_sdl_gameplay_tutorial_mode();
    assert(initial_mode == TUTORIAL_MODE_EXTENDED);
    initial_less = minimum_text_mode;
    initial_blitz = load_blitz_by_default;
    assert(!initial_less && !initial_blitz);
}

static bool play(const struct step* sequence, size_t count)
{
    next_step = sequence;
    last_step = sequence + count;
    initial_ui = ui_preferred_language();
    initial_tutorial = tutorial_language();
    bool complete = first_start_welcome();
    assert(next_step == last_step && overlay_depth == 0);
    return complete;
}

static void expect_settings(const char* ui, const char* tutorial, tutorial_mode mode,
    bool less, bool blitz, bool complete)
{
    assert(streq(ui_language(), ui) && streq(tutorial_language(), tutorial));
    assert(get_sdl_gameplay_tutorial_mode() == mode);
    assert(minimum_text_mode == less && load_blitz_by_default == blitz);
    assert(sdl_config_welcome_complete() == complete);
}

static void check_completion(int tutorial_choice, tutorial_mode expected_mode,
    bool less, bool blitz)
{
    reset();
    struct step sequence[] = {
        {LANGUAGE, language_index("en"), language_index("fr"), NULL},
        {LANGUAGE, continue_choice(), continue_choice(), "fr"},
        {TUTORIAL, 0, tutorial_choice, "fr"},
        {TEXT, 0, less, "fr"},
        {BLITZ, 0, blitz, "fr"},
    };
    assert(play(sequence, N_ELEMENTS(sequence)) && saves == 1);
    expect_settings("fr", "fr", expected_mode, less, blitz, true);
    assert(lockpick_minigame == !less && chest_trap_minigame == !less);
    assert(op_ptr->opt[OPT_show_interaction_rolls] == !less);
    sdl_config_load_app_options(settings_path);
    expect_settings("fr", "fr", expected_mode, less, blitz, true);
    assert(lockpick_minigame == !less && chest_trap_minigame == !less);
    assert(op_ptr->opt[OPT_show_interaction_rolls] == !less);
    assert(play(sequence, 0) && saves == 1);
}

static void check_back_and_cancel(void)
{
    reset();
    ui_set_language("en");
    tutorial_set_language("pl");
    const int en = language_index("en");
    const int fr = language_index("fr");
    const int de = language_index("de");
    const int next = continue_choice();
    const struct step sequence[] = {
        {LANGUAGE, en, fr, NULL},
        {LANGUAGE, next, next, "fr"},
        {TUTORIAL, 0, 1, "fr"},
        {TEXT, 0, 1, "fr"},
        {BLITZ, 0, 2, "fr"},
        {TEXT, 1, 2, "fr"},
        {TUTORIAL, 1, 3, "fr"},
        {LANGUAGE, next, de, "fr"},
        {LANGUAGE, next, next, "de"},
        {TUTORIAL, 1, -1, "de"},
        {LANGUAGE, next, -1, "de"},
    };
    assert(!play(sequence, N_ELEMENTS(sequence)) && saves == 0);
    assert(lockpick_minigame && chest_trap_minigame && op_ptr->opt[OPT_show_interaction_rolls]);
    expect_settings("en", "pl", TUTORIAL_MODE_EXTENDED, false, false, false);
    assert(!SDL_GetPathInfo(settings_path, NULL));

    /* A clean exit may still save the profile. The incomplete marker must
     * keep setup pending on the next launch without writing draft choices. */
    assert(sdl_config_save(settings_path, &config, NULL, 0));
    sdl_config_load_app_options(settings_path);
    expect_settings("en", "pl", TUTORIAL_MODE_EXTENDED, false, false, false);
    const struct step retry[] = {{LANGUAGE, en, -1, NULL}};
    assert(!play(retry, N_ELEMENTS(retry)) && saves == 0);
}

static void check_every_locale(void)
{
    size_t count;
    const tutorial_locale* locales = tutorial_available_locales(&count);
    for (size_t i = 0; i < count; ++i) {
        reset();
        const char* code = locales[i].code;
        const int next = (int)count;
        const struct step sequence[] = {
            {LANGUAGE, 0, (int)i, NULL},
            {LANGUAGE, next, next, code},
            {TUTORIAL, 0, 0, code},
            {TEXT, 0, 0, code},
            {BLITZ, 0, 0, code},
        };
        assert(play(sequence, N_ELEMENTS(sequence)) && saves == 1);
        sdl_config_load_app_options(settings_path);
        expect_settings(code, code, TUTORIAL_MODE_EXTENDED, false, false, true);
        const char* content = "en";
        for (size_t j = 0; j < N_ELEMENTS(full_translations); ++j)
            if (streq(code, full_translations[j])) content = code;
        assert(streq(monster_language(), content));
        assert(streq(character_language(), content));
        assert(streq(item_language(), content));
        assert(streq(ability_language(), code) && streq(log_language(), code));
        printf("%s: instant welcome preview, setup translations, saved locale PASS\n", code);
    }
}

static void check_old_config(void)
{
    FILE* file = fopen(settings_path, "w");
    assert(file);
    assert(fputs("{\"appOptions\":{\"uiLanguage\":\"de\","
        "\"tutorialLanguage\":\"fr\",\"gameplayTutorialMode\":\"Normal\","
        "\"gameplay\":{\"minimum_text_mode\":true,"
        "\"lockpick_minigame\":true,\"chest_trap_minigame\":true,"
        "\"load_blitz_by_default\":true}}}", file) >= 0);
    assert(!fclose(file));
    saves = 0;
    sdl_config_load_app_options(settings_path);
    expect_settings("de", "fr", TUTORIAL_MODE_NORMAL, true, true, true);
    assert(!lockpick_minigame && !chest_trap_minigame && !op_ptr->opt[OPT_show_interaction_rolls]);
    lockpick_minigame = true;
    assert(sdl_config_save(settings_path, &config, NULL, 0));
    sdl_config_load_app_options(settings_path);
    assert(minimum_text_mode && lockpick_minigame && !chest_trap_minigame);
    assert(!op_ptr->opt[OPT_show_interaction_rolls]);
    const struct step unused = {0};
    assert(play(&unused, 0) && saves == 0);

    file = fopen(settings_path, "w");
    assert(file);
    assert(fputs("{\"sdl\":{}}", file) >= 0);
    assert(!fclose(file));
    sdl_config_load_app_options(settings_path);
    assert(sdl_config_welcome_complete());
    assert(play(&unused, 0) && saves == 0);
}

int main(int argc, char** argv)
{
    assert(argc == 3);
    settings_path = argv[1];
    ANGBAND_DIR_HELP = argv[2];
    check_every_locale();
    check_completion(0, TUTORIAL_MODE_EXTENDED, false, false);
    check_completion(1, TUTORIAL_MODE_NORMAL, true, false);
    check_completion(2, TUTORIAL_MODE_DISABLED, false, true);
    check_back_and_cancel();
    check_old_config();
    puts("First-start preferences, Back/cancel, completed and legacy config: PASS");
    return 0;
}
'''


def main():
    objects = shlex.split((BUILD / TARGET / "objects1.rsp").read_text())
    env = dict(os.environ)
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / name) for name in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        str(SHELL / "mingw64/bin"), str(SHELL / "usr/bin"), env["PATH"],
    ])
    with tempfile.TemporaryDirectory(prefix="sil-more-welcome-") as directory:
        scratch = Path(directory)
        source = scratch / "check.c"
        keys = welcome_translation_keys()
        declaration = "static const char* welcome_keys[] = {\n" + ",\n".join(
            json.dumps(key, ensure_ascii=False) for key in keys) + "\n};"
        from check_ui_translation import FULL_TRANSLATIONS
        declaration += "\nstatic const char* full_translations[] = {" + ", ".join(
            json.dumps(code) for code in sorted(FULL_TRANSLATIONS)) + "};"
        source.write_text(HARNESS.replace("/* WELCOME_TRANSLATION_KEYS */", declaration), encoding="utf-8")
        response = scratch / "objects.rsp"
        response.write_text("\n".join(f'"{name}"' for name in objects
            if not name.endswith("/src/main.c.obj")), encoding="utf-8")
        exe = scratch / "check.exe"
        subprocess.run([
            SHELL / "mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17",
            f"@{TARGET}/includes_C.rsp", source, f"@{response}", f"@{TARGET}/linkLibs.rsp",
            *(f"-Wl,--wrap={name}" for name in WRAPS), "-o", exe,
        ], cwd=BUILD, env=env, check=True, timeout=60)
        subprocess.run([exe, scratch / "sil_sdl.json", ROOT / "lib/help"], cwd=scratch, env=env,
                       check=True, timeout=20)


def welcome_translation_keys():
    source = (ROOT / "src/init/init-welcome.c").read_text(encoding="utf-8")
    source = re.sub(r'^#include.*$', '', source, flags=re.M)
    source = re.sub(r'/\*.*?\*/', '', source, flags=re.S)
    keys = set()
    for group in re.findall(r'(?:"(?:\\.|[^"\\])*"\s*)+', source):
        value = ''.join(json.loads(token) for token in re.findall(r'"(?:\\.|[^"\\])*"', group))
        if value in ("Back", "Continue") or (len(value) > 6 and '%' not in value):
            keys.add(value)
    keys.update(("Game Setup",
                 "Choose your language, tutorial, reading preferences, and default game mode.",
                 "Blitz default", "Prefer Blitz",
                 "Prefer Blitz when resuming; start Blitz if no living character exists"))
    return sorted(keys)


if __name__ == "__main__":
    main()
