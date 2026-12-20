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
    "ui_question_ask_page", "save_pane_config_to_json",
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

enum page { NOTE, LANGUAGE, TUTORIAL, TEXT, LEVELS, BLITZ };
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
static int selected_tutorial, selected_text;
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
    /* Both destinations are named in setup and must be distinguishable. */
    assert(!streq(ui_text("Game Setup"), ui_text("Gameplay Options")));
    assert(!streq(ui_text("Continue"), ui_text("Back")));
    assert(!streq(ui_text("Customize"), ui_text("Go all default")));
    assert(!streq(ui_text("Normal tutorial"), ui_text("Extended tutorial")));
    assert(!streq(ui_text("Normal tutorial"), ui_text("No tutorial")));
    assert(!streq(ui_text("Extended tutorial"), ui_text("No tutorial")));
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
    assert(!smaller_level_size && !more_stairs);
    assert(streq(ui_preferred_language(), initial_ui));
    assert(streq(tutorial_language(), initial_tutorial));
    const struct step* step = next_step++;
    assert(step->page == page && step->highlighted == highlighted);
    if (step->language)
        assert(streq(ui_language(), step->language));
    return step->choice;
}

int __wrap_ui_question_ask_page(cptr title, cptr desc,
    const ui_question_option* options, int count, ui_question_page* layout, int highlighted, bool picker)
{
    int footer = layout->footer_count;
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);
    check_translations();
    assert(desc && desc[0]);
    assert(streq(options[count-1].label, ui_text("Go all default")));
    assert(options[count-1].key == 'd' && !options[count-1].disabled);
    if (streq(title, ui_text("A word from the developers"))) {
        assert(footer == 2 && count == 2 && !picker);
        assert(streq(options[0].label, ui_text("Customize")));
        if (streq(ui_language(), "en")) assert(strstr(desc, "We want"));
        return choose(NOTE, highlighted);
    }
    const char* headings[] = {NULL, "Choose your language", "Choose your tutorial",
        "How much would you like to read?", "Level size and stairs", "Default game mode"};
    int page = title[0] - '0';
    assert(page >= LANGUAGE && page <= BLITZ && prefix(title+1, "/5  "));
    assert(streq(title+5, ui_text(headings[page])));
    assert(footer == 3 && streq(options[count-2].label, ui_text("Back")));
    assert(streq(options[count-3].label, ui_text(page == BLITZ ? "Finish setup" : "Continue")));
    assert(picker == (page == LANGUAGE));
    if (picker) {
        assert(count == (int)locale_count + 3);
        assert(strstr(desc, "the.two.tree.production@gmail.com"));
        if (streq(ui_language(), "en")) {
            assert(prefix(desc, "We recommend"));
            assert(strstr(desc, "machine translation and may contain errors. "
                "Please send suggested corrections"));
        }
        for (int i = 0; i < (int)locale_count; ++i) {
            assert(!options[i].disabled);
            cptr label = options[i].label;
            bool selected = streq(ui_language(), locales[i].code);
            assert(prefix(label,"[x] ") == selected);
            assert(streq(label + (selected ? 4 : 0), locales[i].name));
        }
    }
    else {
        assert(count == (page == TUTORIAL ? 6 : 5));
        if (page == TUTORIAL || page == TEXT) {
            const char* tutorials[] = {"Extended tutorial", "Normal tutorial", "No tutorial"};
            const char* texts[] = {"Normal text - story and reading", "Minimum text - focus on gameplay"};
            int selected = page == TUTORIAL ? selected_tutorial : selected_text;
            for (int i = 0; i < count - footer; ++i) {
                cptr label = options[i].label;
                assert(prefix(label, i == selected ? "[x]\t" : "[ ]\t"));
                assert(streq(label + 4, ui_text(page == TUTORIAL ? tutorials[i] : texts[i])));
            }
        }
        if (page == BLITZ) {
            assert(prefix(options[0].label, "[x]\t") != prefix(options[1].label, "[x]\t"));
            assert(streq(options[0].label + 4, ui_text("Story")));
            assert(streq(options[1].label + 4, ui_text("Blitz")));
        }
    }
    int choice = choose(page, highlighted);
    if (choice >= 0 && choice < count - footer) {
        if (page == TUTORIAL) selected_tutorial = choice;
        if (page == TEXT) selected_text = choice;
    }
    return choice;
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
    sdl_config_apply_new_game_world_options();
    assert(!smaller_level_size && !more_stairs);
    assert(!sdl_config_welcome_complete());
    assert(get_sdl_gameplay_tutorial_mode() == TUTORIAL_MODE_EXTENDED);
    assert(!minimum_text_mode && !load_blitz_by_default);
}

static bool play(const struct step* sequence, size_t count)
{
    next_step = sequence;
    last_step = sequence + count;
    initial_ui = ui_preferred_language();
    initial_tutorial = tutorial_language();
    initial_mode = get_sdl_gameplay_tutorial_mode();
    initial_less = minimum_text_mode;
    initial_blitz = load_blitz_by_default;
    selected_tutorial = initial_mode == TUTORIAL_MODE_EXTENDED ? 0
        : initial_mode == TUTORIAL_MODE_NORMAL ? 1 : 2;
    selected_text = initial_less;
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
        {NOTE, 0, 0, NULL},
        {LANGUAGE, language_index("en"), language_index("fr"), NULL},
        {LANGUAGE, continue_choice(), continue_choice(), "fr"},
        {TUTORIAL, 3, tutorial_choice, "fr"}, {TUTORIAL, 3, 3, "fr"},
        {TEXT, 2, less, "fr"}, {TEXT, 2, 3, "fr"},
        {TUTORIAL, 3, 3, "fr"}, {TEXT, 2, 2, "fr"},
        {LEVELS, 2, 0, "fr"}, {LEVELS, 0, 1, "fr"}, {LEVELS, 1, 2, "fr"},
        {BLITZ, 2, blitz, "fr"}, {BLITZ, 2, 2, "fr"},
    };
    assert(play(sequence, N_ELEMENTS(sequence)) && saves == 1);
    expect_settings("fr", "fr", expected_mode, less, blitz, true);
    assert(lockpick_minigame == !less && chest_trap_minigame == !less);
    assert(op_ptr->opt[OPT_show_interaction_rolls] == !less);
    assert(smaller_level_size && more_stairs);
    smaller_level_size = false; more_stairs = false;
    sdl_config_load_app_options(settings_path);
    assert(!smaller_level_size && !more_stairs); /* Existing save remains authoritative. */
    sdl_config_apply_new_game_world_options();
    assert(smaller_level_size && more_stairs);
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
        {NOTE, 0, 0, NULL},
        {LANGUAGE, en, fr, NULL}, {LANGUAGE, next, next, "fr"},
        {TUTORIAL, 3, 1, "fr"}, {TUTORIAL, 3, 3, "fr"},
        {TEXT, 2, 1, "fr"}, {TEXT, 2, 2, "fr"},
        {LEVELS, 2, 0, "fr"}, {LEVELS, 0, 2, "fr"},
        {BLITZ, 2, 1, "fr"}, {BLITZ, 2, 3, "fr"},
        {LEVELS, 2, 3, "fr"}, {TEXT, 2, 3, "fr"}, {TUTORIAL, 3, 4, "fr"},
        {LANGUAGE, fr, de, "fr"}, {LANGUAGE, next, next, "de"},
        {TUTORIAL, 3, 3, "de"}, {TEXT, 2, -1, "de"},
        {TUTORIAL, 3, -1, "de"}, {LANGUAGE, de, -1, "de"},
        {NOTE, 0, -1, "de"},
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
    const struct step retry[] = {{NOTE, 0, -1, NULL}};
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
            {NOTE, 0, 0, NULL},
            {LANGUAGE, 0, (int)i, NULL},
            {LANGUAGE, next, next, code},
            {TUTORIAL, 3, 3, code}, {TEXT, 2, 2, code},
            {LEVELS, 2, 2, code}, {BLITZ, 2, 2, code},
        };
        assert(play(sequence, N_ELEMENTS(sequence)) && saves == 1);
        sdl_config_load_app_options(settings_path);
        expect_settings(code, code, TUTORIAL_MODE_EXTENDED, false, false, true);
        bool old_variant = op_ptr->opt[OPT_generic];
        op_ptr->opt[OPT_generic] = true;
        check_translations();
        op_ptr->opt[OPT_generic] = old_variant;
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

static void check_world_choices(void)
{
    for (int mask = 0; mask < 4; ++mask) {
        reset();
        int next = continue_choice();
        struct step steps[] = {
            {NOTE, 0, 0}, {LANGUAGE, 0, next}, {TUTORIAL, 3, 3},
            {TEXT, 2, 1}, {TEXT, 2, 2},
            {LEVELS, 2, 0}, {LEVELS, 0, 1}, {LEVELS, 1, 2},
            {BLITZ, 2, 1}, {BLITZ, 2, 3}, {LEVELS, 2, 3},
            {TEXT, 2, 2}, /* Move forward again without changing the text. */
            {0}, {0}, {0}, {0}
        };
        int n = N_ELEMENTS(steps) - 4, focus = 2;
        if (!(mask & 1)) {
            steps[n++] = (struct step){LEVELS, focus, 0};
            focus = 0;
        }
        if (!(mask & 2)) {
            steps[n++] = (struct step){LEVELS, focus, 1};
            focus = 1;
        }
        steps[n++] = (struct step){LEVELS, focus, 2};
        steps[n++] = (struct step){BLITZ, 2, 2};
        assert(play(steps, n) && saves == 1);
        assert(minimum_text_mode && load_blitz_by_default);
        assert(smaller_level_size == !!(mask & 1) && more_stairs == !!(mask & 2));
        /* An ordinary save load must not apply new-run options to an existing hero. */
        smaller_level_size = !smaller_level_size;
        more_stairs = !more_stairs;
        sdl_config_load_app_options(settings_path);
        assert(smaller_level_size == !(mask & 1) && more_stairs == !(mask & 2));
        sdl_config_apply_new_game_world_options();
        assert(smaller_level_size == !!(mask & 1) && more_stairs == !!(mask & 2));
        assert(!option_is_app_persistent(OPT_smaller_level_size));
        assert(!option_is_app_persistent(OPT_more_stairs));
    }
}

static void check_defaults(void)
{
    int next = continue_choice();
    for (int page = NOTE; page <= BLITZ; ++page) {
        reset();
        struct step steps[] = {
            {NOTE, 0, 0, NULL},
            {LANGUAGE, 0, language_index("ja"), NULL}, {LANGUAGE, next, next, "ja"},
            {TUTORIAL, 3, 2, "ja"}, {TUTORIAL, 3, 3, "ja"},
            {TEXT, 2, 1, "ja"}, {TEXT, 2, 2, "ja"},
            {LEVELS, 2, 0, "ja"}, {LEVELS, 0, 1, "ja"}, {LEVELS, 1, 2, "ja"},
            {BLITZ, 2, 1, "ja"}, {BLITZ, 2, 2, "ja"}
        };
        int ends[] = {0, 2, 4, 6, 9, 11};
        int actions[] = {1, next+2, 5, 4, 4, 4};
        steps[ends[page]].choice = actions[page];
        assert(play(steps, ends[page]+1) && saves == 1);
        sdl_config_load_app_options(settings_path);
        sdl_config_apply_new_game_world_options();
        expect_settings("en", "en", TUTORIAL_MODE_EXTENDED, false, false, true);
        assert(!smaller_level_size && !more_stairs);
        assert(lockpick_minigame && chest_trap_minigame && op_ptr->opt[OPT_show_interaction_rolls]);
    }
}

static void load_profile(cptr json)
{
    FILE* file = fopen(settings_path, "w");
    assert(file);
    assert(fputs(json, file) >= 0);
    assert(!fclose(file));
    saves = 0;
    sdl_config_load_app_options(settings_path);
    sdl_config_apply_new_game_world_options();
}

static void check_upgrade(void)
{
    const struct step unused = {0};
    /* A production 1.0.0.1 profile has gameplay preferences and completed control guides,
     * but no language fields or welcome flag. */
    load_profile("{\"appOptions\":{\"introSeen\":true,\"mouseTutorialSeen\":true,"
        "\"keyboardPresetPromptSeen\":true,\"gameplayTutorialMode\":\"Normal\","
        "\"gameplay\":{\"minimum_text_mode\":true,\"load_blitz_by_default\":true}}}");
    assert(!sdl_config_should_force_intro_flame());
    assert(sdl_config_mouse_tutorial_seen() && sdl_config_keyboard_preset_prompt_seen());
    if (VERSION_MAJOR != 1 || VERSION_MINOR != 0 || VERSION_PATCH != 1) {
        assert(play(&unused, 0) && saves == 0);
        return;
    }

    assert(!sdl_config_welcome_complete());
    const struct step cancel[] = {{NOTE, 0, -1, "en"}};
    assert(!play(cancel, N_ELEMENTS(cancel)) && saves == 0);
    /* A normal exit now writes language fields. Explicit false must still
     * win so that an interrupted upgrade is offered again. */
    assert(sdl_config_save(settings_path, &config, NULL, 0));
    sdl_config_load_app_options(settings_path);
    assert(!sdl_config_welcome_complete());
    const struct step accept[] = {
        {NOTE, 0, 0}, {LANGUAGE, 0, continue_choice()}, {TUTORIAL, 3, 3},
        {TEXT, 2, 2}, {LEVELS, 2, 2}, {BLITZ, 2, 2}
    };
    assert(play(accept, N_ELEMENTS(accept)) && saves == 1);
    sdl_config_load_app_options(settings_path);
    expect_settings("en", "en", TUTORIAL_MODE_NORMAL, true, true, true);
    assert(sdl_config_mouse_tutorial_seen() && sdl_config_keyboard_preset_prompt_seen());
    assert(play(&unused, 0) && saves == 1);

    /* Even older files predate the entire appOptions object. */
    load_profile("{\"sdl\":{}}");
    const struct step defaults[] = {{NOTE, 0, 1, "en"}};
    assert(play(defaults, N_ELEMENTS(defaults)) && saves == 1);
    sdl_config_load_app_options(settings_path);
    assert(play(&unused, 0) && saves == 1);
}

static void check_existing_101_profile(void)
{
    const struct step unused = {0};
    /* 1.0.1.0 already wrote tutorialLanguage, including for English, before
     * the later 1.0.1 builds added the setup menu and welcomeComplete. */
    load_profile("{\"appOptions\":{\"tutorialLanguage\":\"en\"}}");
    assert(play(&unused, 0) && saves == 0);
    load_profile("{\"appOptions\":{\"welcomeComplete\":true}}");
    assert(play(&unused, 0) && saves == 0);
    load_profile("{\"appOptions\":{\"uiLanguage\":\"de\","
        "\"tutorialLanguage\":\"fr\",\"gameplayTutorialMode\":\"Normal\","
        "\"gameplay\":{\"minimum_text_mode\":true,"
        "\"lockpick_minigame\":true,\"chest_trap_minigame\":true,"
        "\"load_blitz_by_default\":true}}}");
    expect_settings("de", "fr", TUTORIAL_MODE_NORMAL, true, true, true);
    assert(!lockpick_minigame && !chest_trap_minigame && !op_ptr->opt[OPT_show_interaction_rolls]);
    lockpick_minigame = true;
    assert(sdl_config_save(settings_path, &config, NULL, 0));
    sdl_config_load_app_options(settings_path);
    assert(minimum_text_mode && lockpick_minigame && !chest_trap_minigame);
    assert(!op_ptr->opt[OPT_show_interaction_rolls]);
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
    check_world_choices();
    check_defaults();
    check_upgrade();
    check_existing_101_profile();
    puts("Five setup pages, all world combinations, Back/cancel, defaults, one-time upgrades and existing 1.0.1 profiles: PASS");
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
        if value in ("Back", "Continue", "Story") or (len(value) > 6 and '%' not in value):
            keys.add(value)
    keys.update(("Game Setup",
                 "Choose your language, tutorial, text, level size, stairs, and default game mode.",
                 "Blitz default", "Prefer Blitz",
                 "Prefer Blitz when resuming; start Blitz if no living character exists"))
    return sorted(keys)


if __name__ == "__main__":
    main()
