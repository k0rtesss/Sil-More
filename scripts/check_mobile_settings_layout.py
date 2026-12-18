#!/usr/bin/env python3
"""Render the real mobile settings rows and reject clipping or overlapping hits.

The test uses the production SDL renderer and isolated fixture state.  It does
not open an Android emulator, game save, or the user's settings.
"""
from pathlib import Path
import os
import re
import shlex
import subprocess

from check_phone_screens_layout import HARNESS as BASE

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/mobile-settings-layout"

TRACE = r'''
#include "ui/ui-language.h"
#include "tutorial/tutorial.h"

static bool fixture_inside_settings_row;
static bool fixture_inside_selected_row;
static bool fixture_record_nonrow_text;
static int fixture_recorded_resets;
static char fixture_recorded_text[8192];
static char fixture_recorded_nonrow_text[8192];
static cptr fixture_checked_title;
static SDL_FRect fixture_title_ink;
static void fixture_record_settings_text(cptr text, int tw, int th,
    const SDL_FRect *src, const SDL_FRect *dst)
{
    if (fixture_checked_title && streq(text, fixture_checked_title)) {
        fixture_assert(src->w + 1 >= tw && src->h + 1 >= th);
        fixture_title_ink = *dst;
    }
    if (!fixture_inside_settings_row && fixture_record_nonrow_text)
        SDL_strlcat(fixture_recorded_nonrow_text, text,
            sizeof(fixture_recorded_nonrow_text));
    if (!fixture_inside_settings_row) return;
    if (src->w + 1 < tw || src->h + 1 < th) {
        fprintf(stderr,"Cropped settings text '%s': %dx%d -> %.1fx%.1f\n",
            text,tw,th,src->w,src->h);
        fixture_assert(false);
    }
    if (SDL_RenderClipEnabled(g_state.renderer)) {
        SDL_Rect clip; SDL_GetRenderClipRect(g_state.renderer,&clip);
        if (dst->x < clip.x-1 || dst->y < clip.y-1
            || dst->x+dst->w > clip.x+clip.w+1
            || dst->y+dst->h > clip.y+clip.h+1) {
            fprintf(stderr,"Settings text crosses scroll viewport: '%s'\n",text);
            fixture_assert(false);
        }
    }
    if (fixture_inside_selected_row) {
        if (!strcmp(text,ui_text("Reset"))) fixture_recorded_resets++;
        else SDL_strlcat(fixture_recorded_text,text,sizeof(fixture_recorded_text));
    }
}
'''

CHECK = r'''
static void fixture_normalize(cptr src, char *dst, size_t size)
{
    size_t j=0;
    for(size_t i=0;src[i] && j+1<size;i++) {
        unsigned char c=(unsigned char)src[i];
        if(c>=0x80) dst[j++]=(char)c;
        else if(isalnum(c)) dst[j++]=(char)tolower(c);
    }
    dst[j]='\0';
}

static void check_japanese_settings_no_crop(void)
{
    char row[256], expected[256], actual[8192];
    ANGBAND_DIR_HELP=SDL_getenv("SIL_SETTINGS_HELP");
    ANGBAND_DIR_XTRA=SDL_getenv("SIL_SETTINGS_XTRA");
    ui_set_language("ja");
    const char* label=ui_text("Sort look (L) objects by difficulty only");
    const char* value=ui_text("no");
    const char* description=ui_text(
        "Keyboard, controller, and mouse input settings and tutorials.");
    fixture_assert(!streq(label,"Sort look (L) objects by difficulty only"));
    strnfmt(row,sizeof(row),"%s\t%s",label,value);
    fixture_set_all_fonts(true);
    ui_menu_click_begin();
    sdl_character_sheet_screen_begin_select(1,ui_text("Interface Options"));
    sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_SETTINGS);
    sdl_character_sheet_screen_set_select_menu_style(true);
    sdl_character_sheet_screen_add_select_row(1,row,TERM_WHITE,"");
    sdl_character_sheet_screen_set_last_select_row_reset(1001);
    sdl_character_sheet_screen_set_select_description(description);
    fixture_recorded_text[0]='\0';
    fixture_recorded_nonrow_text[0]='\0';
    fixture_recorded_resets=0;
    fixture_record_nonrow_text=true;
    fixture_assert(sdl_character_sheet_screen_commit_select(1));
    fixture_assert(sdl_render_current_window_frame());
    fixture_record_nonrow_text=false;
    fixture_normalize(row,expected,sizeof(expected));
    fixture_normalize(fixture_recorded_text,actual,sizeof(actual));
    fixture_assert(strstr(actual,expected)!=NULL);
    fixture_assert(fixture_recorded_resets>0);
    fixture_normalize(description,expected,sizeof(expected));
    fixture_normalize(fixture_recorded_nonrow_text,actual,sizeof(actual));
    fixture_assert(strstr(actual,expected)!=NULL);
    capture("settings-japanese-large");
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    ui_set_language("en");
}

static void check_russian_display_description(void)
{
    static const cptr labels[] = {"Minimum Terminal Size", "Map Zoom",
        "Starting Zoom Offset", "Camera Vertical Recenter Distance",
        "Camera Horizontal Recenter Distance", "Orientation",
        "Portrait Button Wheel Position", "Tiles [Alt+A]"};
    static const cptr values[] = {"compact (50x16)", "2", "+2", "3", "3",
        "portrait", "side lane", "yes"};
    ANGBAND_DIR_HELP = SDL_getenv("SIL_SETTINGS_HELP");
    ANGBAND_DIR_XTRA = SDL_getenv("SIL_SETTINGS_XTRA");
    ui_set_language("ru");
    fixture_set_all_fonts(false);
    cptr description = ui_text("Smallest character grid the game will use. A "
        "larger grid fits more content by limiting zoom. Compact allows larger "
        "map text and tiles on small displays.");
    cptr title = ui_text("Display and Layout");
    set_sdl_show_menu_font_button(true);
    ui_menu_click_begin();
    sdl_character_sheet_screen_begin_select(1, title);
    sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_SETTINGS);
    sdl_character_sheet_screen_set_select_menu_style(true);
    for (int i = 0; i < (int)N_ELEMENTS(labels); i++) {
        char row[SDL_SELECT_ROW_LABEL_LEN];
        strnfmt(row, sizeof(row), "%s\t%s", ui_text(labels[i]), ui_text(values[i]));
        sdl_character_sheet_screen_add_select_row(i + 1, row, TERM_WHITE, "");
        sdl_character_sheet_screen_set_last_select_row_reset(1001 + i);
    }
    sdl_character_sheet_screen_set_select_description(description);
    fixture_recorded_nonrow_text[0] = '\0';
    fixture_record_nonrow_text = true;
    fixture_title_ink = (SDL_FRect){0};
    fixture_checked_title = title;
    fixture_assert(sdl_character_sheet_screen_commit_select(1));
    fixture_assert(sdl_render_current_window_frame());
    fixture_record_nonrow_text = false;
    fixture_checked_title = NULL;
    SDL_FRect shortcut = sdl_menu_font_button_bounds();
    fixture_assert(fixture_title_ink.w > 0 && shortcut.w > 0);
    fixture_assert(!SDL_HasRectIntersectionFloat(&fixture_title_ink, &shortcut));
    char expected[512], actual[8192];
    fixture_normalize(description, expected, sizeof(expected));
    fixture_normalize(fixture_recorded_nonrow_text, actual, sizeof(actual));
    if (!strstr(actual, expected))
        fprintf(stderr, "Russian Display description clipped: '%s'\n", fixture_recorded_nonrow_text);
    fixture_assert(strstr(actual, expected));

    SDL_FRect visible = g_sdl_character_sheet_screen.select_scroll_rect;
    int rows = 0;
    for (int i = 0; i < g_sdl_character_sheet_screen.hit_count; i++) {
        const sdl_character_sheet_hit *hit = &g_sdl_character_sheet_screen.hits[i];
        SDL_FRect r = hit->rect;
        if (hit->choice >= 1 && hit->choice <= (int)N_ELEMENTS(labels)
            && r.y >= visible.y && r.y + r.h <= visible.y + visible.h + 1)
            rows++;
    }
    fixture_assert(rows >= 3);
    capture("settings-russian-description");
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    ui_set_language("en");
}

static void check_ukrainian_long_setting_row(void)
{
    ui_set_language("uk");
    cptr label = ui_text("On unaware targets, use Assassination instead of Charge bonuses");
    fixture_assert(strlen(label) > 159);
    char row[SDL_SELECT_ROW_LABEL_LEN], expected[512], actual[8192];
    strnfmt(row, sizeof(row), "%s\t%s", label, ui_text("no"));
    fixture_set_all_fonts(false);
    ui_menu_click_begin();
    sdl_character_sheet_screen_begin_select(1, ui_text("Gameplay Options"));
    sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_SETTINGS);
    sdl_character_sheet_screen_set_select_menu_style(true);
    sdl_character_sheet_screen_add_select_row(1, row, TERM_WHITE, "");
    fixture_assert(streq(row, g_sdl_character_sheet_screen.select_rows[0].label));
    sdl_character_sheet_screen_set_last_select_row_reset(1001);
    fixture_recorded_text[0] = '\0';
    fixture_assert(sdl_character_sheet_screen_commit_select(1));
    fixture_assert(sdl_render_current_window_frame());
    fixture_normalize(row, expected, sizeof(expected));
    fixture_normalize(fixture_recorded_text, actual, sizeof(actual));
    fixture_assert(strstr(actual, expected));
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    ui_set_language("en");
}

/* The help picker uses an ordinary menu, without Settings' Reset column.
 * The full explanation must be rendered even if it wraps past four lines. */
static void check_help_picker_description(void)
{
    const char* labels[] = {"Touch Controls Tutorial", "Character Wheel Tutorial",
        "Screen Zones Tutorial", "Gameplay Reference"};
    const char* description = "Search character development, exploration, combat, "
        "survival, storage, songs, objectives, and current controls.";
    fixture_assert(tutorial_load_catalogue(SDL_getenv("SIL_SETTINGS_TUTORIALS")));
    size_t count;
    const tutorial_locale* languages = tutorial_available_locales(&count);
    for (size_t i = 0; i < count; ++i) {
        tutorial_set_language(languages[i].code);
        cptr translated = tutorial_help_text(description);
        fixture_assert(!i || !streq(translated, description));
        fixture_set_all_fonts(false);
        ui_menu_click_begin();
        sdl_character_sheet_screen_begin_select(3, tutorial_help_text("Tutorials & Help"));
        sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_HELP);
        sdl_character_sheet_screen_set_select_menu_style(true);
        for (int j = 0; j < (int)N_ELEMENTS(labels); ++j)
            sdl_character_sheet_screen_add_select_row(j,
                tutorial_help_text(labels[j]), TERM_WHITE, "");
        sdl_character_sheet_screen_set_select_description(translated);
        fixture_recorded_nonrow_text[0] = '\0';
        fixture_record_nonrow_text = true;
        fixture_assert(sdl_character_sheet_screen_commit_select(3));
        fixture_assert(sdl_render_current_window_frame());
        fixture_record_nonrow_text = false;
        char expected[1024], actual[8192];
        fixture_normalize(translated, expected, sizeof(expected));
        fixture_normalize(fixture_recorded_nonrow_text, actual, sizeof(actual));
        if (!strstr(actual, expected))
            fprintf(stderr, "%s clipped help description: %s\n",
                languages[i].code, fixture_recorded_nonrow_text);
        fixture_assert(strstr(actual, expected));
        sdl_character_sheet_screen_hide();
        ui_menu_click_clear();
    }
    tutorial_set_language("en");
    tutorial_shutdown();
}

static void check_mobile_settings_no_crop(void)
{
    static cptr rows[]={
        "Minimum Terminal Size\tcompact (50x16)", "Map Zoom\t4",
        "Starting Zoom Offset\t+1", "Camera Vertical Recenter Distance\t3",
        "Camera Horizontal Recenter Distance\t3", "Orientation\tportrait",
        "Portrait Button Wheel Position\tside lane", "Tiles [Alt+A]\tyes",
        "Use Unsafe Area (notch/cutout area)\tno"};
    float normal_single_line_row_h=0.0f;
    for(int big=0;big<2;big++) {
        fixture_set_all_fonts(big);
        set_sdl_show_menu_font_button(true);
        ui_menu_click_begin();
        sdl_character_sheet_screen_begin_select(1,"Display and Layout");
        sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_SETTINGS);
        sdl_character_sheet_screen_set_select_menu_style(true);
        for(int i=0;i<(int)N_ELEMENTS(rows);i++) {
            sdl_character_sheet_screen_add_select_row(i+1,rows[i],TERM_WHITE,"");
            sdl_character_sheet_screen_set_last_select_row_reset(1001+i);
        }
        sdl_character_sheet_screen_set_select_description(
            "Choose a setting and change it or reset its value.");
        for(int i=0;i<(int)N_ELEMENTS(rows);i++) {
            char expected[256], actual[8192];
            fixture_recorded_text[0]='\0'; fixture_recorded_resets=0;
            fixture_assert(sdl_character_sheet_screen_commit_select(i+1));
            fixture_assert(sdl_render_current_window_frame());
            fixture_normalize(rows[i],expected,sizeof(expected));
            fixture_normalize(fixture_recorded_text,actual,sizeof(actual));
            if(!strstr(actual,expected))
                fprintf(stderr,"Missing settings row '%s'; rendered '%s'\n",rows[i],fixture_recorded_text);
            fixture_assert(strstr(actual,expected)!=NULL);
            fixture_assert(fixture_recorded_resets>0);
            const sdl_character_sheet_hit *row=NULL,*reset=NULL;
            for(int j=0;j<g_sdl_character_sheet_screen.hit_count;j++) {
                const sdl_character_sheet_hit *hit=&g_sdl_character_sheet_screen.hits[j];
                if(hit->choice==i+1) row=hit;
                if(hit->choice==1001+i) reset=hit;
            }
            fixture_assert(row && reset);
            fixture_assert(row->rect.w>0 && row->rect.h>0);
            fixture_assert(reset->rect.w>0 && reset->rect.h>0);
            if(!big && i==1) normal_single_line_row_h=row->rect.h;
            fixture_assert(!SDL_HasRectIntersectionFloat(&row->rect,&reset->rect));
            SDL_FRect font_button=sdl_menu_font_button_bounds();
            SDL_FRect font_hit=sdl_menu_control_hit_rect(font_button);
            fixture_assert(font_button.w>0 && font_button.h>0);
            fixture_assert(!SDL_HasRectIntersectionFloat(&row->rect,&font_hit));
            fixture_assert(!SDL_HasRectIntersectionFloat(&reset->rect,&font_hit));
        }
        capture(big?"settings-large":"settings-normal");
        sdl_character_sheet_screen_hide(); ui_menu_click_clear();
    }
    if(fixture_width==2400 && fixture_height==1080)
        fixture_assert(normal_single_line_row_h<sdl_ui_min_tap_px());
    if(fixture_width==1080 && fixture_height==2400)
        check_japanese_settings_no_crop();
    if(fixture_width==720 && fixture_height==1600) {
        check_russian_display_description();
        check_ukrainian_long_setting_row();
        check_help_picker_description();
    }
    printf("Mobile settings %dx%d @%.3f: full labels, values and Reset text in both font modes; compact normal rows: PASS\n",
        fixture_width,fixture_height,fixture_density);
}
'''


def source() -> str:
    screens = (ROOT / "src/sdl/ui/sdl-screens.c").read_text(encoding="utf-8")
    start = screens.index("static SDL_FRect sdl_char_sheet_draw_text_aligned(")
    end = screens.index("static SDL_FRect sdl_char_sheet_draw_text_alpha(", start)
    draw = screens[start:end]
    call = "sdl_ui_render_text_texture(texture, &src, &dst);"
    assert draw.count(call) == 1
    draw = draw.replace(call,
        "fixture_record_settings_text(text,text_w,text_h,&src,&dst);\n    " + call)
    screens = screens[:start] + draw + screens[end:]
    start = screens.index("void sdl_char_sheet_draw_menu_row(")
    end = screens.index("static void sdl_char_sheet_dynamic_menu_headings(", start)
    row = screens[start:end]
    guard = "if (!font || !text || !text[0] || w <= 0.0f || line_h <= 0.0f)\n        return;"
    assert row.count(guard) == 1
    row = row.replace(guard, guard + "\n    fixture_inside_settings_row = true;\n"
        "    fixture_inside_selected_row = "
        "(choice == g_sdl_character_sheet_screen.selected_index);", 1)
    closing = row.rfind("\n}")
    assert closing >= 0
    row = (row[:closing] + "\n    fixture_inside_settings_row = false;\n"
        "    fixture_inside_selected_row = false;" + row[closing:])
    screens = screens[:start] + row + screens[end:]
    harness = BASE.replace('#include "sdl/ui/sdl-screens.c"', TRACE + screens, 1)
    harness = harness.replace("static void check(int width,int height)",
        CHECK + "\nstatic void check(int width,int height)", 1)
    marker = '    if(SDL_getenv("SIL_MAIN_MENU_TEST_ONLY")) {'
    assert marker in harness
    harness = harness.replace(marker,
        '    if(SDL_getenv("SIL_SETTINGS_TEST_ONLY")) {\n'
        '        check_mobile_settings_no_crop(); goto cleanup;\n    }\n' + marker, 1)
    return harness


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    harness = source()
    c_file = OUT / "check.c"
    c_file.write_text(harness, encoding="utf-8")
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
        [str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")]
        + ["C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"]])
    env["SIL_SETTINGS_TEST_ONLY"] = "1"
    env["SIL_SETTINGS_HELP"] = str(ROOT / "lib/help")
    env["SIL_SETTINGS_TUTORIALS"] = str(ROOT / "lib/help/tutorials.json")
    env["SIL_SETTINGS_XTRA"] = str(ROOT / "lib/xtra")
    wraps = list(dict.fromkeys(re.findall(r"\b__wrap_(\w+)\s*\(", harness)))
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0", "-g",
        "@CMakeFiles/sil-more.dir/includes_C.rsp", str(c_file), "@" + str(response),
        "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl," + ",".join("--wrap=" + w for w in wraps),
        "-o", str(exe)], cwd=BUILD, env=env, check=True)
    for width,height,density in [(720,1600,2),(1080,2400,2.625),(2400,1080,2.625),
                                  (1200,1920,2),(1920,1200,2),
                                  (1600,2560,2),(2560,1600,2)]:
        subprocess.run([str(exe),str(ROOT/"lib/xtra/font/EBGaramond-Regular.ttf"),
            str(width),str(height),str(ROOT/"lib/xtra/font/VictorMono-Medium.ttf"),
            str(ROOT/"lib/xtra/font/Cinzel-Medium.ttf"),str(density)],
            cwd=OUT,env=env,check=True,timeout=60)


if __name__ == "__main__":
    main()
