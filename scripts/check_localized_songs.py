#!/usr/bin/env python3
"""Exercise the normal Songs command with touch input and all phone locales.

Uses production song labels and handsets' font metrics with offscreen SDL.
No player save or configuration is opened.
"""

import json
import os
from pathlib import Path
import shlex
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/localized-songs-check"
CASES = [(720, 1600, 2), (1080, 2340, 2.75), (1080, 2400, 2.625)]

HARNESS = r'''
#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "tutorial/tutorial.h"
#undef SIL_SDL_MOBILE_BUILD
#define SIL_SDL_MOBILE_BUILD 1
#include "sdl/render/sdl-fonts.c"
#include "sdl/ui/sdl-song-menu.c"

static int fixture_width;
static int fixture_height;
static float fixture_density;
static char fixture_id[80];

bool __wrap_sdl_touch_only_device_active(void) { return true; }
bool __wrap_sdl_touch_only_mobile_device_active(void) { return true; }
float __wrap_SDL_GetDisplayContentScale(SDL_DisplayID id) { return fixture_density; }
SDL_Rect __wrap_sdl_get_layout_screen_rect(void)
{
    return (SDL_Rect){0, 0, fixture_width, fixture_height};
}
void __wrap_handle_stuff(void) { }

static void fixture_check(bool valid, cptr expression)
{
    if (valid) return;
    fprintf(stderr, "%s at %dx%d (scale %.3f) failed: %s\n",
        fixture_id, fixture_width, fixture_height, fixture_density, expression);
    exit(EXIT_FAILURE);
}
#define fixture_assert(expr) fixture_check((expr), #expr)

static void inside(SDL_FRect rect)
{
    fixture_assert(rect.w > 0 && rect.h > 0 && rect.x >= 0 && rect.y >= 0);
    fixture_assert(rect.x + rect.w <= fixture_width && rect.y + rect.h <= fixture_height);
}

static int selected_song_row;
static cptr song_message;
static bool checked_song_pages;

static void check_song_rect(SDL_FRect rect, SDL_FRect bounds)
{
    inside(rect);
    fixture_assert(rect.x >= bounds.x && rect.y >= bounds.y);
    fixture_assert(rect.x + rect.w <= bounds.x + bounds.w + 1);
    fixture_assert(rect.y + rect.h <= bounds.y + bounds.h + 1);
}

static void check_song_raster(TTF_Font* font, cptr text, SDL_FRect rect)
{
    int w = 0, h = 0;
    fixture_assert(sdl_ui_wrapped_text_texture(font, text, (int)rect.w,
        g_state.palette[TERM_WHITE], &w, &h));
    fixture_assert(w <= rect.w + 1 && h <= rect.h);
}

static void check_song_page(const sdl_song_menu_layout_info* layout)
{
    TTF_Font* font = sdl_story_font_for_height_slot(layout->font_px,
        SDL_STORY_FONT_SLOT_MENU);
    inside(layout->panel);
    check_song_rect(layout->title_row, layout->panel);
    check_song_raster(sdl_song_menu_title_font(font), g_song_menu.title, layout->title_row);
    for (int i = layout->first_entry;
         i < layout->first_entry + layout->visible_count; i++) {
        SDL_FRect row = layout->rows[i];
        check_song_rect(row, layout->panel);
        fixture_assert(row.h >= sdl_ui_min_tap_px());
        if (layout->prev.h > 0)
            fixture_assert(row.y + row.h <= layout->prev.y + 1);
        if (g_song_menu.entries[i].letter[0])
            row.w -= layout->letter_w + layout->letter_gap;
        check_song_raster(font, g_song_menu.entries[i].text, row);
    }
    if (layout->prev.h > 0) {
        checked_song_pages = true;
        check_song_rect(layout->prev, layout->panel);
        check_song_rect(layout->next, layout->panel);
        fixture_assert(layout->prev.h >= sdl_ui_min_tap_px());
        check_song_raster(font, ui_text("Prev"), layout->prev);
        check_song_raster(font, ui_text("Next"), layout->next);
    }
}

static void song_tap(SDL_FRect rect)
{
    fixture_assert(rect.w > 0 && rect.h > 0);
    fixture_assert(sdl_song_menu_handle_pointer(rect.x + rect.w * 0.5f,
        rect.y + rect.h * 0.5f, UI_MENU_CLICK_PRIMARY));
}

char __wrap_inkey(void)
{
    sdl_song_menu_layout_info layout;
    char key = 0;

    msg_flag = false;
    fixture_assert(sdl_song_menu_layout(&layout));
    fixture_assert(streq(g_song_menu.title, ui_text("Songs")));
    if (song_message) {
        fixture_assert(g_song_menu.count == 1 && g_song_menu.entries[0].choice < 0);
        fixture_assert(streq(g_song_menu.entries[0].text, song_message));
        check_song_page(&layout);
        sdl_song_menu_render();
        return ESCAPE;
    }
    fixture_assert(streq(g_song_menu.entries[0].text, ui_text("Stop Singing")));
    for (int i = 1; i < g_song_menu.count; i++) {
        int next_song = i - 1;
        if (next_song >= SNG_WOVEN_THEMES) ++next_song;
        if (next_song >= SNG_GRA) ++next_song;
        cptr expected = next_song == SNG_MAX ? ui_text("Exchange themes")
            : ability_display_name(&b_info[ability_index(S_SNG, next_song)]);
        fixture_assert(streq(g_song_menu.entries[i].text, expected));
    }
    if (selected_song_row < 0)
        selected_song_row = g_song_menu.count - 1;
    check_song_page(&layout);
    sdl_song_menu_render();
    while (layout.rows[selected_song_row].h <= 0) {
        int first = layout.first_entry;
        song_tap(selected_song_row < first ? layout.prev : layout.next);
        fixture_assert(sdl_song_menu_layout(&layout) && layout.first_entry != first);
        check_song_page(&layout);
        sdl_song_menu_render();
    }
    if (layout.first_entry > 0) {
        int first = layout.first_entry;
        song_tap(layout.prev);
        fixture_assert(sdl_song_menu_layout(&layout) && layout.first_entry < first);
        check_song_page(&layout);
        while (layout.rows[selected_song_row].h <= 0) {
            song_tap(layout.next);
            fixture_assert(sdl_song_menu_layout(&layout));
            check_song_page(&layout);
        }
    }
    song_tap(layout.rows[selected_song_row]);
    fixture_assert(Term_inkey(&key, false, true) == 0 && key == '\r');
    return key;
}

static void check_localized_songs(void)
{
    static const char* names[SNG_MAX] = { @SONG_NAMES@ };
    static const int serials[SNG_MAX] = { @SONG_SERIALS@ };
    static ability_type song_abilities[@SERIAL_COUNT@];
    static char name_pool[1024] = "";
    size_t cursor = 1;
    size_t locale_count;
    const tutorial_locale* locales = tutorial_available_locales(&locale_count);

    b_name = name_pool;
    b_info = song_abilities;
    z_info->b_max = N_ELEMENTS(song_abilities);
    for (int i = 0; i < SNG_MAX; ++i) {
        b_info[serials[i]].name = cursor;
        b_info[serials[i]].skilltype = S_SNG;
        b_info[serials[i]].abilitynum = i;
        cursor += SDL_strlcpy(name_pool + cursor, names[i], sizeof(name_pool) - cursor) + 1;
        fixture_assert(cursor < sizeof(name_pool));
    }
    for (size_t lang = 0; lang < locale_count; ++lang) {
        ui_set_language(locales[lang].code);
        strnfmt(fixture_id, sizeof(fixture_id), "songs-%s-font%d", ui_language(), config.bigger_font);
        song_message = ui_text("You do not know any songs of power.");
        memset(p_ptr->active_ability[S_SNG], 0, sizeof(p_ptr->active_ability[S_SNG]));
        p_ptr->song1 = p_ptr->song2 = SNG_NOTHING;
        do_cmd_change_song();

        char lockout[256];
        p_ptr->song_lockout_timer = 23;
        strnfmt(lockout, sizeof(lockout), ui_text("You cannot sing for %d more %s."),
            p_ptr->song_lockout_timer, ui_count_text(p_ptr->song_lockout_timer, "turn", "turns"));
        if (streq(ui_language(), "uk"))
            fixture_assert(strstr(lockout, "23 ходи") != NULL);
        if (streq(ui_language(), "bg"))
            fixture_assert(strstr(lockout, "23 хода") != NULL);
        song_message = lockout;
        do_cmd_change_song();
        song_message = NULL;
        p_ptr->song_lockout_timer = 0;

        for (int i = 0; i < SNG_MAX; ++i)
            p_ptr->active_ability[S_SNG][i] = true;
        p_ptr->csp = 10;
        selected_song_row = 1;
        do_cmd_change_song();
        fixture_assert(p_ptr->song1 == SNG_ELBERETH && p_ptr->song2 == SNG_NOTHING);
        selected_song_row = 3;
        do_cmd_change_song();
        fixture_assert(p_ptr->song1 == SNG_ELBERETH && p_ptr->song2 == SNG_DELVINGS);
        selected_song_row = -1;
        do_cmd_change_song();
        fixture_assert(p_ptr->song1 == SNG_DELVINGS && p_ptr->song2 == SNG_ELBERETH);
        selected_song_row = 0;
        do_cmd_change_song();
        fixture_assert(p_ptr->song1 == SNG_NOTHING && p_ptr->song2 == SNG_NOTHING);
        fixture_assert(!g_song_menu.active);
    }
    if (fixture_width > fixture_height)
        fixture_assert(checked_song_pages);
    ui_set_language("en");
}

int main(int argc, char **argv)
{
    maxima limits = {0};
    player_type player = {0};
    player_other options = {0};
    fixture_assert(argc == 7);
    log_set_quiet(true);
    fixture_width = atoi(argv[1]);
    fixture_height = atoi(argv[2]);
    fixture_density = atof(argv[3]);
    ANGBAND_DIR_HELP = SDL_getenv("SIL_PHONE_HELP");
    ANGBAND_DIR_XTRA = SDL_getenv("SIL_PHONE_XTRA");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    fixture_assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) && TTF_Init());
    sdl_config_set_defaults(&config);
    SDL_strlcpy(config.story_font2, argv[4], sizeof(config.story_font2));
    SDL_strlcpy(config.story_font, argv[5], sizeof(config.story_font));
    SDL_strlcpy(config.monospace_font, argv[6], sizeof(config.monospace_font));
    config.input_ui_mode = SDL_INPUT_UI_MODE_PLATFORM;
    g_state.system_scale = fixture_density;
    z_info = &limits;
    p_ptr = &player;
    op_ptr = &options;
    g_state.window = SDL_CreateWindow("Localized Songs fixture", fixture_width,
        fixture_height, SDL_WINDOW_HIDDEN);
    fixture_assert(g_state.window);
    g_state.renderer = SDL_CreateRenderer(g_state.window, "software");
    fixture_assert(g_state.renderer);
    g_state.safe_area = (SDL_Rect){0, 0, fixture_width, fixture_height};
    sdl_view *view = &g_views[PANE_MAIN];
    term_init(&view->t, 80, 24, 256);
    Term_activate(&view->t);
    term_screen = &view->t;
    fixture_assert(!messages_init());
    character_generated = character_dungeon = player.playing = true;
    for (int i = 0; i < 16; i++)
        g_state.palette[i] = (SDL_Color){220, 220, 220, 255};
    for (int big = 0; big < 2; big++) {
        checked_song_pages = false;
        config.bigger_font = big;
        for (int menu = 0; menu < SDL_MENU_FONT_COUNT; menu++)
            config.menu_bigger_font[menu] = big;
        check_localized_songs();
    }
    printf("%dx%d @%.3f localized Songs in normal and Big Font: PASS\n",
        fixture_width, fixture_height, fixture_density);
    ui_language_cleanup();
    messages_free();
    sdl_ui_text_cache_clear();
    sdl_story_font_cache_clear();
    term_nuke(&view->t);
    SDL_DestroyRenderer(g_state.renderer);
    SDL_DestroyWindow(g_state.window);
    TTF_Quit();
    SDL_Quit();
}
'''


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    song_names = {}
    song_serials = {}
    for line in (ROOT / "lib/edit/ability.txt").read_text(encoding="utf-8").splitlines():
        if line.startswith("N:"):
            _, serial, name = line.split(":", 2)
        elif line.startswith("I:7:"):
            song_names[int(line.split(":")[2])] = name
            song_serials[int(line.split(":")[2])] = int(serial)
    labels = [name for name in song_names.values() if name.startswith("Song of ")]
    labels.extend(["Songs", "Stop Singing", "Exchange themes", "Prev", "Next",
                   "You do not know any songs of power.", "You cannot sing for %d more %s.",
                   "turn", "turns"])
    for catalogue in (ROOT / "lib/help").glob("ui.*.json"):
        strings = json.loads(catalogue.read_text(encoding="utf-8"))["strings"]
        missing = [label for label in labels if not strings.get(label)]
        if missing:
            raise RuntimeError(f"{catalogue.name} is missing Songs translations: {missing}")
    names = ", ".join(f"[{i}] = {json.dumps(name, ensure_ascii=False)}"
                      for i, name in sorted(song_names.items()))
    serials = ", ".join(f"[{i}] = {serial}" for i, serial in sorted(song_serials.items()))
    source.write_text(HARNESS.replace("@SONG_NAMES@", names)
                      .replace("@SONG_SERIALS@", serials)
                      .replace("@SERIAL_COUNT@", str(max(song_serials.values()) + 1)), encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    excluded = ("/src/main.c.obj", "/src/sdl/render/sdl-fonts.c.obj",
                "/src/sdl/ui/sdl-song-menu.c.obj", "/src/sdl/core/sdl-state.c.obj",
                "/src/cmd/ui/cmd-ui-abilities.c.obj")
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + obj + '"' for obj in objects
                                 if not obj.endswith(excluded)), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join(
        [str(BUILD / "_deps" / dep) for dep in ["SDL", "SDL_ttf", "SDL_image", "SDL_mixer"]]
        + ["C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    env["SIL_PHONE_HELP"] = str(ROOT / "lib/help")
    env["SIL_PHONE_XTRA"] = str(ROOT / "lib/xtra")
    wraps = ["sdl_touch_only_device_active", "sdl_touch_only_mobile_device_active",
             "sdl_get_layout_screen_rect", "SDL_GetDisplayContentScale",
             "handle_stuff", "inkey"]
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
                    str(ROOT / "src/sdl/core/sdl-state.c"),
                    str(ROOT / "src/cmd/ui/cmd-ui-abilities.c"), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl," + ",".join("--wrap="+w for w in wraps),
                    "-o", str(exe)], cwd=BUILD, env=env, check=True)
    for width,height,density in CASES:
        for w,h in [(width,height),(height,width)]:
            subprocess.run([str(exe),str(w),str(h),str(density),
                str(ROOT/"lib/xtra/font/EBGaramond-Regular.ttf"),
                str(ROOT/"lib/xtra/font/Cinzel-Medium.ttf"),
                str(ROOT/"lib/xtra/font/VictorMono-Medium.ttf")],cwd=OUT,env=env,check=True,timeout=60)


if __name__ == "__main__":
    main()
