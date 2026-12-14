#!/usr/bin/env python3
"""Exercise real SDL selection input and presentation in an isolated profile.

Build build-standard first. A linker wrapper observes real presentations and
queues mouse events; no player saves or live desktop input are used.
"""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

import check_game_control as base

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/birth-selection-response"

HELPERS = r'''
#include <SDL3_image/SDL_image.h>
#include "ui/ui-language.h"
typedef struct birth_menu { bool ghost; cptr name; cptr text; int template_id; } birth_menu;
typedef struct birth_select_page {
    cptr title, frame_top, intro, frame_bottom;
    cptr *group_headings;
    int detail_stat_rows_hint, detail_ability_rows_hint, detail_trait_rows_hint;
    bool open_on_choice_page;
} birth_select_page;
extern int get_player_choice(birth_menu*, int, int, void (*)(birth_menu),
    const birth_select_page*);

static bool driving, minimum_birth_driving;
static bool localized_hero;
static int minimum_birth_stage;
static int click_stage, stale_presents, presented, changed_frames;
static cptr expected_description;

void __real_sdl_present_if_needed(sdl_view* view);
void __wrap_sdl_present_if_needed(sdl_view* view)
{
    bool painting = g_state.need_present;
    if (driving && painting && ui_menu_click_has_pending()
        && Term->key_head != Term->key_tail)
        stale_presents++;
    __real_sdl_present_if_needed(view);
    if (!painting) return;
    presented++;
    if (localized_hero && sdl_character_sheet_screen_active()) {
        const sdl_character_sheet_screen_state* screen = &g_sdl_character_sheet_screen;
        char title[128], description[2560];
        int id = p_ptr->pcharacter;
        character_format_title(title, sizeof(title), id, NULL);
        SDL_snprintf(description, sizeof(description), "%s\n\n%s",
            character_display_welcome(id), character_display_description(id));
        assert(streq(screen->select_focus_title, title));
        assert(streq(screen->select_description, description));
        assert(streq(screen->select_rows[screen->selected_index].label,
            character_display_name(id, NULL)));
        assert(screen->select_detail_count >= A_MAX && screen->hit_count);
        localized_hero = false;
        assert(!Term_keypress('\r'));
        return;
    }
    if (minimum_birth_driving && sdl_character_sheet_screen_active()) {
        const sdl_character_sheet_screen_state* screen = &g_sdl_character_sheet_screen;
        bool race = !strcmp(screen->select_title, "Choose Race");
        bool hero = !strcmp(screen->select_title, "Choose Hero");
        if ((race && minimum_birth_stage == 0) || (hero && minimum_birth_stage == 1)) {
            assert(!screen->select_book_mode && !screen->select_intro[0]);
            assert(!screen->select_description[0] && screen->select_detail_count >= A_MAX);
            assert(screen->select_row_count > 0 && screen->hit_count > 0);
            assert(SDL_SetRenderTarget(g_state.renderer, NULL));
            assert(sdl_render_current_window_frame());
            SDL_Surface* pixels = SDL_RenderReadPixels(g_state.renderer, NULL);
            assert(pixels);
            char path[1024];
            strnfmt(path, sizeof(path), "%s/%s.png", SDL_getenv("MINIMUM_BIRTH_CAPTURE"),
                race ? "race" : "hero");
            assert(IMG_SavePNG(pixels, path));
            SDL_DestroySurface(pixels);
            ++minimum_birth_stage;
            assert(!Term_keypress('\r'));
        }
        return;
    }
    if (!driving || !sdl_character_sheet_screen_active()) return;

    if (click_stage == 1
        && g_sdl_character_sheet_screen.focus_choice == 1
        && streq(g_sdl_character_sheet_screen.select_description,
            expected_description))
    {
        changed_frames++;
        click_stage = 2;
    }
    else if (click_stage != 0) return;

    for (int i = 0; i < g_sdl_character_sheet_screen.hit_count; i++) {
        sdl_character_sheet_hit* hit = &g_sdl_character_sheet_screen.hits[i];
        if (hit->choice != 1) continue;
        SDL_Event event = {0};
        event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        event.button.windowID = SDL_GetWindowID(g_state.window);
        event.button.button = SDL_BUTTON_LEFT;
        event.button.down = true;
        event.button.clicks = 1;
        event.button.x = hit->rect.x + hit->rect.w / 2;
        event.button.y = hit->rect.y + hit->rect.h / 2;
        assert(SDL_PushEvent(&event));
        if (click_stage == 0) click_stage = 1;
        else click_stage = 3;
        return;
    }
    assert(!"selection row was not painted");
}

void __wrap_birth_coach_show_once(int stage) { (void)stage; }

static void detail(birth_menu choice)
{
    sdl_character_sheet_screen_add_select_detail(choice.name, TERM_WHITE, "");
}

static void selection_case(bool book)
{
    birth_menu choices[] = {
        {false, "First", "First description."},
        {false, "Second", "Second description."}
    };
    birth_select_page page = {"Selection response", "A beginning.",
        book ? "A short chronicle. Another sentence. And a third." : NULL,
        "A charge.", NULL, 0, 0, 0, true};
    click_stage = stale_presents = changed_frames = 0;
    expected_description = choices[1].text;
    driving = true;
    int result = get_player_choice(choices, 2, 0, book ? NULL : detail, &page);
    driving = false;
    assert(result == 1 && click_stage == 3 && changed_frames == 1);
    assert(stale_presents == 0);
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    printf("%s: first click updates description, second confirms, no stale presentation: PASS\n",
        book ? "Race book" : "Hero picker");
}

static void minimum_birth_case(void)
{
    op_ptr->opt[OPT_minimum_text_mode] = true;
    p_ptr->prace = p_ptr->pcharacter = 0;
    minimum_birth_stage = 0;
    minimum_birth_driving = true;
    assert(character_creation() == NAV_OK);
    minimum_birth_driving = false;
    op_ptr->opt[OPT_minimum_text_mode] = false;
    assert(minimum_birth_stage == 2);
    ui_menu_click_clear();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    puts("Minimum text birth: race then hero, no story or lore, stats and hit targets visible: PASS");
}

static void translated_birth_case(cptr code, int race, int hero, bool alternate)
{
    assert(lore_set_generic(alternate));
    character_set_language(code);
    p_ptr->prace = race;
    p_ptr->pcharacter = hero;
    assert(!streq(character_display_name(hero, NULL), c_name + c_info[hero].name));
    if (streq(code, "ru")) assert(strlen(character_display_description(hero)) > 1023);
    localized_hero = true;
    assert(character_creation_resume_character() == NAV_OK);
    assert(!localized_hero && p_ptr->pcharacter == hero);
    assert(current_character_profile == &c_info[hero]);
    assert(streq(c_name + c_info[4].name, "Maedhros"));
    character_set_language("en");
    assert(lore_set_generic(false));
    printf("%s hero selection with English UI preserves template identity: PASS\n", code);
}

static void settings_case(void)
{
    ui_menu_click_begin();
    ui_menu_click_set_hover_enabled(false);
    sdl_character_sheet_screen_begin_select(0,"Settings selection");
    sdl_character_sheet_screen_set_select_menu_style(true);
    sdl_character_sheet_screen_add_select_row(0,"First",TERM_WHITE,"");
    sdl_character_sheet_screen_add_select_row(1,"Second",TERM_WHITE,"");
    sdl_character_sheet_screen_set_select_description("First description.");
    assert(sdl_character_sheet_screen_commit_select(0));
    click_stage = stale_presents = changed_frames = 0;
    expected_description = "Second description.";
    driving = true;
    int choice=-1, action=-1;
    assert(inkey()=='\r');
    assert(ui_menu_click_take_action(&choice,&action));
    assert(choice==1 && action==UI_MENU_CLICK_PRIMARY);
    sdl_character_sheet_screen_set_select_description(expected_description);
    assert(sdl_character_sheet_screen_commit_select(1));
    assert(inkey()=='\r');
    assert(ui_menu_click_take_action(&choice,&action));
    assert(choice==1 && action==UI_MENU_CLICK_PRIMARY);
    driving = false;
    assert(click_stage==3 && changed_frames==1 && stale_presents==0);
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    puts("Settings selection updates before presentation: PASS");
}

static void pointer_only_case(void)
{
    ui_menu_click_begin();
    ui_menu_click_set_hover_enabled(false);
    sdl_character_sheet_screen_begin_select(0, "Pointer-only redraw");
    sdl_character_sheet_screen_set_select_menu_style(true);
    sdl_character_sheet_screen_add_select_row(0,"First",TERM_WHITE,"");
    sdl_character_sheet_screen_add_select_row(1,"Second",TERM_WHITE,"");
    assert(sdl_character_sheet_screen_commit_select(0));
    sdl_present_if_needed(sdl_view_from_term(Term));
    SDL_FRect row = {0};
    for (int i=0; i<g_sdl_character_sheet_screen.hit_count; i++)
        if (g_sdl_character_sheet_screen.hits[i].choice == 1)
            row = g_sdl_character_sheet_screen.hits[i].rect;
    assert(row.w > 0 && row.h > 0);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Event event = {0};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = SDL_GetWindowID(g_state.window);
    event.motion.x = row.x + row.w / 2;
    event.motion.y = row.y + row.h / 2;
    assert(SDL_PushEvent(&event));
    int before = presented;
    assert(callback_sdl_xtra(TERM_XTRA_EVENT, 0) == 0);
    assert(presented > before && !ui_menu_click_has_pending());
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    puts("Pointer-only hover still presents without a queued selection: PASS");
}
'''

CASES = r'''
    sdl_welcome_screen_hide();
    screen_set_startup_supporting_panes_hidden(false);
    screen_set_startup_touch_pane_hidden(false);
    selection_case(true);
    selection_case(false);
    minimum_birth_case();
    translated_birth_case("ja", 0, 4, false);
    translated_birth_case("ru", 0, 1, false);
    translated_birth_case("es", 4, 21, true);
    settings_case();
    pointer_only_case();
    sdl_control_shutdown();
    return 0;
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    harness = base.HARNESS.replace('static cptr make_path(', HELPERS + '\nstatic cptr make_path(', 1)
    harness = harness.replace('    if (SDL_getenv("CONTROL_TEST_INTERACTIVE")) {',
                              CASES + '\n    if (SDL_getenv("CONTROL_TEST_INTERACTIVE")) {', 1)
    source = OUT / "check.c"
    source.write_text(harness, encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + obj + '"' for obj in objects
                                   if not obj.endswith('/src/main.c.obj')), encoding="utf-8")
    env = os.environ.copy()
    env.pop("SIL_MORE_CONTROL_DIR", None)
    env["PATH"] = os.pathsep.join([*(str(BUILD / "_deps" / p) for p in
        ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    env.update(SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software",
               SDL_AUDIO_DRIVER="dummy", CONTROL_TEST_ASSETS=str(ROOT / "lib"),
               MINIMUM_BIRTH_CAPTURE=str(OUT))
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0",
        "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), "@" + str(response),
        "@CMakeFiles/sil-more.dir/linkLibs.rsp",
        "-Wl,--wrap=sdl_present_if_needed,--wrap=birth_coach_show_once",
        "-o", str(exe)], cwd=BUILD, env=env, check=True)
    with tempfile.TemporaryDirectory(prefix="profile-", dir=OUT) as profile:
        env["CONTROL_TEST_PROFILE"] = profile
        subprocess.run([str(exe), "--windowed"], cwd=ROOT, env=env,
                       check=True, timeout=45)


if __name__ == "__main__":
    main()
