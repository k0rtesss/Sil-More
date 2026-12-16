#!/usr/bin/env python3
"""Exercise native settings, birth, stories, character pages and menus at phone density."""
from pathlib import Path
import os
import re
import shlex
import subprocess
from check_bigger_font_layout import HARNESS as BASE

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/phone-screens-check"

HARNESS = BASE.replace(
    'static float fixture_main_menu_density;',
    'static float fixture_main_menu_density;\nstatic float fixture_density;', 1
).replace('fixture_assert(argc==6)', 'fixture_assert(argc==7)').replace(
    'g_state.system_scale=1;', 'fixture_density=atof(argv[6]); fixture_main_menu_density=fixture_density; g_state.system_scale=fixture_density; '
    'g_startup_device_class=SDL_STARTUP_DEVICE_MOBILE_TOUCH;'
).replace('check_main_menu();',
    '{ float saved_scale=g_state.system_scale; g_state.system_scale=1.0f; '
    'check_main_menu(); g_state.system_scale=saved_scale; '
    'fixture_main_menu_density=fixture_density; }').replace(
    '    check_actual_cell_metrics();', '').replace('    check_auto_font_metrics();', '').replace(
    'check_songs(); check_questions();', ''
).replace('check_halls();', '').replace('check_large_tutorial();', '').replace(
    '    fixture_assert(px>0);',
    '    if(config.bigger_font) { fixture_assert(px==sdl_ui_role_font_px(SDL_UI_FONT_BODY));\n'
    '    for(int i=0;i<g_sdl_character_sheet_screen.hit_count;i++) {\n'
    '        const sdl_character_sheet_hit *hit=&g_sdl_character_sheet_screen.hits[i];\n'
    '        if(hit->choice>=1001 || hit->choice==-1 || hit->choice==-2) {\n'
    '            inside(hit->rect);\n'
    '            fixture_assert(hit->rect.w+1>=sdl_ui_min_tap_px());\n'
    '            SDL_FRect list=g_sdl_character_sheet_screen.select_scroll_rect;\n'
    '            if(hit->choice<0 || (hit->rect.y>list.y+2.f && '
    'hit->rect.y+hit->rect.h<list.y+list.h-2.f))\n'
    '                { if(hit->rect.h+1<sdl_ui_min_tap_px()) fprintf(stderr,"min target choice%d rect %f,%f,%f,%f list %f,%f,%f,%f\\n", hit->choice,hit->rect.x,hit->rect.y,hit->rect.w,hit->rect.h,list.x,list.y,list.w,list.h); fixture_assert(hit->rect.h+1>=sdl_ui_min_tap_px()); }\n'
    '        }\n'
    '    }}'
)


FOOTER = r'''
static int footer_ink_height(SDL_Surface *surface, SDL_Rect box, bool reference)
{
    int top = box.y + box.h;
    int bottom = box.y - 1;
    for (int y = box.y; y < box.y + box.h; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) {
            Uint8 r, g, b, a;
            fixture_assert(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
            if (reference ? a >= 128 : MAX(r, MAX(g, b)) < 73) {
                top = MIN(top, y);
                bottom = MAX(bottom, y);
            }
        }
    }
    return MAX(0, bottom - top + 1);
}

static void check_crowded_smithing_footer(void)
{
    /* A 32-byte buffer used to lose the last Cyrillic character before
     * the fitting code even saw the string. */
    ui_menu_click_begin();
    ui_menu_click_add_touch_button(600, "Скрыть информацию", TERM_DARK);
    sdl_touch_menu_button_layout_entry preview[SDL_TOUCH_MENU_BUTTON_MAX];
    fixture_assert(sdl_touch_menu_button_layout(preview, N_ELEMENTS(preview)) == 1);
    fixture_assert(!strcmp(preview[0].label, "Скрыть информацию"));
    ui_menu_click_clear();
    static const cptr labels[] = {"Переплавить", "Перековать", "Затраты",
        "Спроектировать", "Выход"};
    ui_menu_click_begin();
    for (int i = 0; i < (int)N_ELEMENTS(labels); ++i)
        ui_menu_click_add_touch_button(601 + i, labels[i], TERM_DARK);
    sdl_touch_menu_button_layout_entry buttons[SDL_TOUCH_MENU_BUTTON_MAX];
    int count = sdl_touch_menu_button_layout(buttons, N_ELEMENTS(buttons));
    fixture_assert(count == N_ELEMENTS(labels));
    const sdl_view *view = &g_views[PANE_MAIN];
    float bottom = view->rows * view->cell_h;
    int covered = sdl_touch_menu_button_reserved_rows() * view->cell_h;
    int font_px = sdl_touch_exit_button_font_px(buttons[0].rect.h);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_state.renderer);
    sdl_touch_exit_button_render();
    SDL_Surface *frame = SDL_RenderReadPixels(g_state.renderer, NULL);
    fixture_assert(frame);
    for (int i = 0; i < count; ++i) {
        SDL_FRect r = buttons[i].rect;
        inside(r);
        fixture_assert(r.y == buttons[0].rect.y && bottom - r.y <= covered + 1);
        fixture_assert(r.w + 1 >= sdl_ui_min_tap_px());
        if (i) fixture_assert(buttons[i - 1].rect.x + buttons[i - 1].rect.w <= r.x);
        int fitted = sdl_ui_fitted_font_px(labels[i], SDL_STORY_FONT_SLOT_MENU,
            font_px, r.w - sdl_ui_density_scale() * 8.0f, r.h, false);
        TTF_Font *font = sdl_story_font_for_height_slot(fitted, SDL_STORY_FONT_SLOT_MENU);
        SDL_Surface *source = TTF_RenderText_Blended(font, labels[i], 0,
            (SDL_Color){0, 0, 0, 255});
        fixture_assert(source);
        int expected = footer_ink_height(source, (SDL_Rect){0, 0, source->w, source->h}, true);
        SDL_DestroySurface(source);
        SDL_Rect interior = {(int)r.x + 3, (int)r.y + 3, (int)r.w - 6, (int)r.h - 6};
        int actual = footer_ink_height(frame, interior, false);
        if (abs(actual - expected) > 2)
            fprintf(stderr, "Crowded footer at %dx%d big=%d label %d renders %dpx, expected %dpx\n",
                fixture_width, fixture_height, get_sdl_menu_bigger_font(), i, actual, expected);
        fixture_assert(actual > 0 && abs(actual - expected) <= 2);
        fixture_assert(sdl_touch_exit_button_handle_pointer(r.x + r.w / 2, r.y + r.h / 2));
        int choice = 0, action = 0;
        fixture_assert(ui_menu_click_take_action(&choice, &action));
        fixture_assert(choice == 601 + i && action == UI_MENU_CLICK_PRIMARY);
        char key = 0;
        fixture_assert(Term_inkey(&key, false, true) == 0 && key == UI_MENU_CLICK_WAKE_KEY);
    }
    SDL_DestroySurface(frame);
    ui_menu_click_clear();
}

static void check_terminal_footer(void)
{
    sdl_view saved = g_views[PANE_MAIN];
    bool saved_big = config.bigger_font;
    bool saved_menu_fonts[SDL_MENU_FONT_COUNT];
    memcpy(saved_menu_fonts, config.menu_bigger_font, sizeof(saved_menu_fonts));
    SDL_strlcpy(fixture_id,"terminal-footer",sizeof(fixture_id));
    for(int big=0;big<2;big++) {
        fixture_set_all_fonts(big);
        sdl_view *view=&g_views[PANE_MAIN];
        view->rect=(SDL_Rect){0,0,fixture_width,fixture_height};
        view->cell_h=sdl_ui_role_font_px(SDL_UI_FONT_BODY);
        view->cell_w=view->cell_h/2;
        view->cols=fixture_width/view->cell_w;
        view->rows=fixture_height/view->cell_h;
        view->margin_x=view->margin_y=0; view->term_ready=true;
        check_crowded_smithing_footer();
        if (!big) continue;
        ui_menu_click_begin();
        ui_menu_click_add_touch_button(501,"Preview",TERM_DARK);
        ui_menu_click_add_touch_button(502,"Drop On",TERM_YELLOW);
        ui_menu_click_add_touch_button(503,"Delete",TERM_DARK);
        ui_menu_click_set_touch_exit_button(true);
        sdl_touch_menu_button_layout_entry buttons[SDL_TOUCH_MENU_BUTTON_MAX];
        int count=sdl_touch_menu_button_layout(buttons,SDL_TOUCH_MENU_BUTTON_MAX);
        fixture_assert(count==4);
        int px=sdl_ui_role_font_px(SDL_UI_FONT_CONTROL);
        TTF_Font *font=sdl_story_font_for_height_slot(px,SDL_STORY_FONT_SLOT_MENU);
        int reserved=sdl_touch_menu_button_reserved_rows();
        float bottom=view->rows*view->cell_h;
        for(int i=0;i<count;i++) {
            inside(buttons[i].rect);
            fixture_assert(buttons[i].rect.w+1>=sdl_ui_min_tap_px());
            fixture_assert(buttons[i].rect.h+1>=sdl_ui_min_tap_px());
            int w=0,h=0;
            fixture_assert(TTF_GetStringSizeWrapped(font,buttons[i].label,0,
                (int)buttons[i].rect.w,&w,&h));
            fixture_assert(w<=buttons[i].rect.w+1 && h<=buttons[i].rect.h+1);
            fixture_assert(bottom-buttons[i].rect.y<=reserved*view->cell_h+1);
            if(i) fixture_assert(buttons[i-1].rect.x+buttons[i-1].rect.w<=buttons[i].rect.x+1);
        }
        SDL_SetRenderDrawColor(g_state.renderer,0,0,0,255); SDL_RenderClear(g_state.renderer);
        sdl_touch_exit_button_render(); capture("terminal-footer");
        for(int i=0;i<count;i++) {
            ui_menu_click_clear_pending_hover();
            fixture_assert(sdl_touch_exit_button_handle_pointer(buttons[i].rect.x+buttons[i].rect.w/2,
                buttons[i].rect.y+buttons[i].rect.h/2));
            if(i<3) {
                int choice=0,action=0;
                fixture_assert(ui_menu_click_take_action(&choice,&action));
                fixture_assert(choice==501+i && action==UI_MENU_CLICK_PRIMARY);
            }
            char key=0; fixture_assert(Term_inkey(&key,false,true)==0);
            fixture_assert(key==(i==3?ESCAPE:UI_MENU_CLICK_WAKE_KEY));
        }
        ui_menu_click_clear();
    }
    g_views[PANE_MAIN]=saved; config.bigger_font=saved_big;
    memcpy(config.menu_bigger_font, saved_menu_fonts, sizeof(saved_menu_fonts));
}
'''
HARNESS = HARNESS.replace("static void check(int width,int height)",FOOTER+"\nstatic void check(int width,int height)")
HARNESS = HARNESS.replace("check_welcome_cache();\n", "check_welcome_cache(); check_terminal_footer();\n", 1)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    source.write_text(HARNESS, encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    excluded = ("/src/main.c.obj", "/src/sdl/ui/sdl-gameplay-tutorial.c.obj",
                "/src/sdl/ui/sdl-screens.c.obj", "/src/sdl/ui/sdl-song-menu.c.obj",
                "/src/sdl/ui/sdl-question-menu.c.obj", "/src/sdl/ui/sdl-main-menu.c.obj",
                "/src/sdl/ui/sdl-halls-screen.c.obj", "/src/sdl/ui/sdl-menu-font.c.obj")
    response = OUT / "objects.rsp"
    response.write_text("\n".join('"' + obj + '"' for obj in objects
                                 if not obj.endswith(excluded)), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join(
        [str(BUILD / "_deps" / dep) for dep in ["SDL", "SDL_ttf", "SDL_image", "SDL_mixer"]] +
        ["C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    wraps = ["tutorial_get_view", "tutorial_is_active", "tutorial_revision",
             "get_sdl_gameplay_tutorial_mode", "SDL_WaitEvent",
             "sdl_touch_round_layer_controls_active", "sdl_touch_round_compute_layout",
             "sdl_touch_thumb_current_bounds", "sdl_map_grid_cell_rect",
             "sdl_touch_only_device_active", "sdl_get_layout_screen_rect",
             "sdl_character_sheet_screen_commit_select", "SDL_GetDisplayContentScale", "inkey"]
    # BASE owns additional boundary doubles; link all inherited wrappers too.
    wraps = list(dict.fromkeys([*wraps, *re.findall(r"\b__wrap_(\w+)\s*\(", HARNESS)]))
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl," + ",".join("--wrap=" + w for w in wraps),
                    "-o", str(exe)], cwd=BUILD, env=env, check=True)
    for width, height, density in [(720, 1600, 2), (1080, 2340, 2.75), (1080, 2400, 2.625)]:
        for w, h in [(width, height), (height, width)]:
            subprocess.run([str(exe), str(ROOT / "lib/xtra/font/EBGaramond-Regular.ttf"),
                            str(w), str(h), str(ROOT / "lib/xtra/font/VictorMono-Medium.ttf"),
                            str(ROOT / "lib/xtra/font/Cinzel-Medium.ttf"), str(density)],
                           cwd=OUT, env=env, check=True, timeout=60)


if __name__ == "__main__":
    main()
