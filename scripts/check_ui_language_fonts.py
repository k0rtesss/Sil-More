#!/usr/bin/env python3
"""Check UI catalogue glyphs and render localized text through SDL offscreen."""
import argparse
import json
import os
import re
from pathlib import Path
import shlex
import subprocess

from check_tutorial_translation import LANGUAGES

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build-standard"
OUT = ROOT / "scripts/output/ui-language-fonts"

HARNESS = r'''
#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "sdl/ui/sdl-question-menu.c"
#include "sdl/ui/sdl-hint-quest-menu.c"
#include "sdl/input/sdl-tooltips.c"
#include "tutorial/tutorial.h"
#include "ui/menu-click.h"
#include "ui/ui-language.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static const SDL_Color ink = {255, 255, 255, 255};
static bool touch_picker_fixture;

bool __real_sdl_touch_only_device_active(void);
bool __wrap_sdl_touch_only_device_active(void)
{
    return touch_picker_fixture || __real_sdl_touch_only_device_active();
}

static void check_glyphs(TTF_Font *font, cptr code, cptr text)
{
    bool missing = false;
    assert(font);
    size_t len = strlen(text);
    while (len) {
        Uint32 glyph = SDL_StepUTF8(&text, &len);
        if (!TTF_FontHasGlyph(font, glyph)) {
            fprintf(stderr, "%s missing glyph U+%04X\n", code, (unsigned)glyph);
            missing = true;
        }
    }
    assert(!missing);
}

static Uint64 cell_pixels(sdl_view *view, cptr glyph, bool expect_ink,
    bool expect_wide)
{
    assert(!Term_clear());
    assert(!Term_putstr(2, 1, -1, TERM_WHITE, glyph));
    assert(!Term_fresh());
    assert(SDL_SetRenderTarget(g_state.renderer, view->canvas));
    SDL_Rect area = {2 * view->cell_w, view->cell_h, 2 * view->cell_w, view->cell_h};
    SDL_Surface *pixels = SDL_RenderReadPixels(g_state.renderer, &area);
    assert(pixels);
    Uint64 hash = 1;
    int bright = 0;
    int first_ink_column = area.w;
    int last_ink_column = -1;
    for (int y = 0; y < pixels->h; y++) {
        for (int x = 0; x < pixels->w; x++) {
            Uint8 r, g, b, a;
            assert(SDL_ReadSurfacePixel(pixels, x, y, &r, &g, &b, &a));
            if (r || g || b) {
                bright++;
                if (x < first_ink_column)
                    first_ink_column = x;
                if (x > last_ink_column)
                    last_ink_column = x;
            }
            hash = hash * 33 + r;
        }
    }
    SDL_DestroySurface(pixels);
    if (expect_ink && bright <= 4) {
        fprintf(stderr, "%s U+%04X yielded %d bright pixels\n", ui_language(),
            (unsigned)SDL_StepUTF8(&glyph, NULL), bright);
        assert(bright > 4);
    }
    if (expect_wide) {
        assert(last_ink_column >= view->cell_w
            && "East Asian glyph was squeezed into one cell");
        /* Dense example characters should use most of their em square
         * without intruding into the neighbouring cell pair. */
        int ink_width = last_ink_column - first_ink_column + 1;
        assert(ink_width * 3 >= 2 * view->cell_h && first_ink_column > 0
            && last_ink_column + 1 < area.w);
    }
    return hash;
}

static SDL_Surface *snapshot(sdl_view *view, int row)
{
    SDL_Rect rect = {0, row * view->cell_h, view->canvas->w, view->cell_h};
    assert(SDL_SetRenderTarget(g_state.renderer, view->canvas));
    SDL_Surface *result = SDL_RenderReadPixels(g_state.renderer, &rect);
    assert(result);
    return result;
}

static void check_incremental(sdl_view *view, const char *before, const char *after)
{
    const int row = 1;
    Term_clear();
    Term_putstr(2, row, -1, TERM_WHITE, before);
    Term_fresh();
    Term_putstr(2, row, -1, TERM_WHITE, after);
    Term_fresh();
    SDL_Surface *incremental = snapshot(view, row);
    Term_redraw();
    SDL_Surface *complete = snapshot(view, row);
    assert(incremental->pitch == complete->pitch && incremental->format == complete->format);
    assert(!memcmp(incremental->pixels, complete->pixels, complete->h * complete->pitch));
    /* The software cursor can cover a UTF-8 continuation byte. Restoring it
     * must also restore the glyph at its packed display position. */
    Term_gotoxy(3, row);
    Term_set_cursor(true);
    Term_fresh();
    Term_set_cursor(false);
    Term_fresh();
    SDL_Surface *restored = snapshot(view, row);
    assert(restored->pitch == complete->pitch && restored->format == complete->format);
    assert(!memcmp(restored->pixels, complete->pixels, complete->h * complete->pitch));
    SDL_DestroySurface(restored);
    SDL_DestroySurface(incremental);
    SDL_DestroySurface(complete);
}

static int glowing_tiles;
static errr record_tile(int x, int y, int count, const byte *attrs,
    const char *chars, const byte *terrain_attrs, const char *terrain_chars)
{
    assert(x == 4 && y == 1 && count == 1);
    assert(*attrs == 0xC1 && (byte)*chars == 0xA1);
    glowing_tiles++;
    return 0;
}

static void check_selected(sdl_view *view, const char *label)
{
    Term_clear();
    Term->story_font_active = true;
    byte attr = TERM_UI_SELECTED + TERM_WHITE;
    Term_putstr(2, 1, -1, attr, label);
    Term_fresh();
    SDL_Surface *pixels = snapshot(view, 1);
    /* Selected glyphs use dark ink and a white background. Both must be
     * present within the first glyph cell, away from other text or tiles. */
    int ink = 0, paper = 0;
    for (int y = 0; y < pixels->h; y++) {
        for (int x = 2 * view->cell_w; x < 3 * view->cell_w; x++) {
            Uint8 r, g, b, a;
            assert(SDL_ReadSurfacePixel(pixels, x, y, &r, &g, &b, &a));
            if (r > 225 && g > 225 && b > 225) paper++;
            if (a == 255 && r < 100 && g < 100 && b < 100) ink++;
        }
    }
    assert(ink > 0 && paper > 0);
    SDL_DestroySurface(pixels);
    Term->story_font_active = false;
}

static void check_sample(sdl_view *view, cptr code, cptr label, cptr glyph)
{
    const int size = 28, width = 90, height = 28;
    tutorial_set_language(streq(code, "ja") ? "ko" : "ja");
    Uint64 font_generation = g_story_font_generation;
    ui_set_language(code);
    assert(g_story_font_generation != font_generation);
    assert(streq(ui_language(), code));
    check_glyphs(sdl_story_font_for_height(size), code, label);
    check_glyphs(sdl_story_font_for_height_slot(size, SDL_STORY_FONT_SLOT_MENU), code, label);

    int px = sdl_ui_fitted_font_px(label, SDL_STORY_FONT_SLOT_MENU, size,
        width, height, false);
    TTF_Font *font = sdl_story_font_for_height_slot(px, SDL_STORY_FONT_SLOT_MENU);
    int w = 0, h = 0;
    assert(sdl_ui_text_texture(font, label, ink, &w, &h));
    assert(w > 4 && h > 4 && w <= width && h <= height);

    bool wide = streq(code, "ja") || streq(code, "ko") || streq(code, "zh");
    Uint64 localized = cell_pixels(view, glyph, true, wide);
    ui_set_language("en");
    if (wide) {
        /* Rasterize the same UTF-8 glyph without a matching interface face,
         * then switch back at the same size and compare the real glyph. */
        assert(localized != cell_pixels(view, glyph, false, false));
        ui_set_language(code);
        assert(localized == cell_pixels(view, glyph, true, true));
    }
}

/* A small-cap i must retain its dot in Turkish. Checking only that a
 * glyph exists misses fonts which draw i and dotless ı identically. */
static bool has_dot(TTF_Font *font, const char *letter)
{
    SDL_Surface *surface = TTF_RenderText_Blended(font, letter, 0,
        (SDL_Color){255, 255, 255, 255});
    assert(surface);
    int last = -1;
    bool gap = false;
    for (int y = 0; y < surface->h; ++y) {
        for (int x = 0; x < surface->w; ++x) {
            Uint8 r, g, b, a;
            assert(SDL_ReadSurfacePixel(surface, x, y, &r, &g, &b, &a));
            if (!a) continue;
            if (last >= 0 && y > last + 1) gap = true;
            last = y;
            break;
        }
    }
    SDL_DestroySurface(surface);
    return gap;
}

static void check_turkish_titles(void)
{
    ui_set_language("en");
    TTF_Font *english = sdl_story_font_for_height(40);
    bool english_dot = has_dot(english, "i");
    ui_set_language("tr");
    TTF_Font *turkish = sdl_story_font_for_height(40);
    assert(has_dot(turkish, "i") && !has_dot(turkish, "ı"));
    ui_set_language("en");
    assert(has_dot(sdl_story_font_for_height(40), "i") == english_dot);
    tutorial_set_language("tr");
    TTF_Font *title = sdl_story_font_for_height_slot(40, SDL_STORY_FONT_SLOT_TUTORIAL_LOCALIZED_TITLE);
    assert(has_dot(title, "i") && !has_dot(title, "ı"));
    tutorial_set_language("en");
    puts("Turkish dotted and dotless i in small caps and independent lesson titles PASS");
}

static void check_picker(void)
{
    const char *regions[] = {"en", "ja", "ko", "zh", "uk", "bg"};
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    for (size_t i = 0; i < N_ELEMENTS(regions); i++) {
        ui_set_language(regions[i]);
        tutorial_set_language(regions[(i + 1) % N_ELEMENTS(regions)]);
        TTF_Font *font = sdl_story_font_for_height_slot(24,
            SDL_STORY_FONT_SLOT_LANGUAGE_PICKER);
        for (size_t j = 0; j < count; j++)
            check_glyphs(font, locales[j].code, locales[j].name);
    }
}

static void check_touch_picker_scroll(size_t count)
{
    sdl_question_menu_layout_info layout;
    assert(sdl_question_menu_layout(&layout));
    assert(layout.scrollable && layout.row_h >= sdl_ui_min_tap_px());
    size_t last = count - 1;
    assert(streq(g_question_menu.entries[last].text, "한국어"));
    assert(!layout.rows[last].h);

    ui_menu_click_begin();
    const SDL_FingerID finger = 1;
    for (int i = 0; i < 4 && !layout.rows[last].h; i++) {
        float x = layout.entries_rect.x + layout.entries_rect.w / 2;
        float y = layout.entries_rect.y + layout.entries_rect.h - layout.row_h;
        float end_y = layout.entries_rect.y + layout.row_h;
        assert(sdl_question_menu_handle_touch_down(x, y, finger));
        assert(sdl_question_menu_handle_touch_motion(x, end_y, finger));
        assert(sdl_question_menu_handle_touch_up(x, end_y, finger));
        assert(sdl_question_menu_layout(&layout));
    }
    SDL_FRect last_row = layout.rows[last];
    assert(last_row.h >= sdl_ui_min_tap_px());
    assert(last_row.y >= layout.entries_rect.y
        && last_row.y + last_row.h <= layout.entries_rect.y + layout.entries_rect.h);
    float x = last_row.x + last_row.w / 2;
    float y = last_row.y + last_row.h / 2;
    assert(sdl_question_menu_handle_touch_down(x, y, finger));
    assert(sdl_question_menu_handle_touch_up(x, y, finger));
    int choice = -1, action = 0;
    assert(ui_menu_click_take_action(&choice, &action));
    assert(choice == (int)last && action == UI_MENU_CLICK_PRIMARY);
    ui_menu_click_clear();
    Term_flush();
}

static void capture_picker(cptr out_dir, int width, int height, cptr code,
    cptr title, cptr description)
{
    char filename[1024];
    size_t count;
    const tutorial_locale *locales = tutorial_available_locales(&count);
    bool portrait = width < height;
    touch_picker_fixture = portrait;
    g_startup_device_class = portrait ? SDL_STARTUP_DEVICE_MOBILE_TOUCH
        : SDL_STARTUP_DEVICE_DESKTOP;
    SDL_Rect screen = {0, 0, width, height};
    g_state.safe_area = screen;
    sdl_view *view = &g_views[PANE_MAIN];
    view->rect = screen;
    view->cols = width / view->cell_w;
    view->rows = height / view->cell_h;
    assert(SDL_SetWindowSize(g_state.window, width, height));
    assert(!Term_resize(view->cols, view->rows));
    SDL_Texture *target = SDL_CreateTexture(g_state.renderer,
        SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
    assert(target && SDL_SetRenderTarget(g_state.renderer, target));
    assert(SDL_SetRenderDrawColor(g_state.renderer, 20, 25, 31, 255));
    assert(SDL_RenderClear(g_state.renderer));

    ui_set_language(code);
    tutorial_set_language(streq(code, "ja") ? "zh" : "ja");
    sdl_question_menu_begin(title);
    sdl_question_menu_use_language_picker_fonts();
    sdl_question_menu_set_desc(description);
    int highlight = 0;
    for (size_t i = 0; i < count; i++) {
        const char *shortcut = streq(locales[i].code, "en") ? "e)"
            : streq(locales[i].code, "de") ? "d)" : "";
        sdl_question_menu_add_entry((int)i, shortcut, locales[i].name, TERM_WHITE);
        if (streq(locales[i].code, code)) highlight = (int)i;
    }
    sdl_question_menu_set_highlight(highlight);
    sdl_question_menu_finish();
    assert(g_question_menu.count == (int)count);
    SDL_FRect panel;
    assert(sdl_question_menu_current_rect(&panel));
    assert(panel.x >= 0 && panel.y >= 0 && panel.x + panel.w <= width
        && panel.y + panel.h <= height);
    sdl_question_menu_render();
    SDL_Surface *pixels = SDL_RenderReadPixels(g_state.renderer, NULL);
    assert(pixels);
    strnfmt(filename, sizeof(filename), "%s/picker-%s-%s.png", out_dir, code,
        portrait ? "portrait" : "desktop");
    assert(IMG_SavePNG(pixels, filename));
    SDL_DestroySurface(pixels);
    if (portrait && streq(code, "en"))
        check_touch_picker_scroll(count);
    sdl_question_menu_clear();
    assert(SDL_SetRenderTarget(g_state.renderer, NULL));
    SDL_DestroyTexture(target);
}

static void capture_pickers(cptr out_dir)
{
    const struct { cptr code, title, description; } cases[] = {
        {"en", "Interface language", "Choose the language for menus, controls, and status text."},
        {"ru", "Язык интерфейса", "Выберите язык меню, управления и описаний состояний."},
        {"bg", "Език на интерфейса", "Избери език за менютата, командите и описанията на състоянията."},
        {"uk", "Мова інтерфейсу", "Виберіть мову меню, керування й описів станів."},
        {"ja", "インターフェースの言語", "メニュー、操作、ステータス表示の言語を選びます。"},
        {"ko", "인터페이스 언어", "메뉴, 조작 및 상태 표시의 언어를 선택합니다."},
        {"zh", "界面语言", "选择菜单、操作和状态文字的语言。"},
    };
    for (size_t i = 0; i < N_ELEMENTS(cases); i++) {
        capture_picker(out_dir, 1280, 720, cases[i].code, cases[i].title,
            cases[i].description);
        capture_picker(out_dir, 390, 844, cases[i].code, cases[i].title,
            cases[i].description);
    }
}

static int check_runtime_catalogue(cptr code)
{
    char name[80];
    strnfmt(name, sizeof(name), "lib/help/ui.%s.json", code);
    char *contents = SDL_LoadFile(name, NULL);
    assert(contents);
    cJSON *document = cJSON_Parse(contents);
    SDL_free(contents);
    cJSON *messages = cJSON_GetObjectItemCaseSensitive(document, "messages"), *entry;
    assert(cJSON_IsObject(messages));
    int total = 0;
    cJSON_ArrayForEach(entry, messages) {
        assert(streq(ui_message_text(entry->string), entry->valuestring));
        ++total;
    }
    /* A JSON entry can be present yet fail the C formatter's validation,
     * leaving an English fallback. Exercise the actual dispatch tables. */
    player_other options = {0};
    player_other *saved = op_ptr;
    op_ptr = &options;
    ui_set_language(code);
    const struct {
        cptr section;
        cptr (*lookup)(cptr);
    } groups[] = {
        {"strings", ui_text}, {"effects", ui_effect_text},
        {"narrative", ui_story_text}, {"emberfall", ui_text}
    };
    int checked = 0;
    for (size_t i = 0; i < N_ELEMENTS(groups); ++i) {
        options.opt[OPT_generic] = streq(groups[i].section, "emberfall");
        cJSON *group = cJSON_GetObjectItemCaseSensitive(document, groups[i].section);
        assert(cJSON_IsObject(group));
        cJSON_ArrayForEach(entry, group) {
            cptr value = groups[i].lookup(entry->string);
            if (!streq(value, entry->valuestring))
                fprintf(stderr, "%s %s: %s resolved as %s\n", code,
                    groups[i].section, entry->string, value);
            assert(streq(value, entry->valuestring));
            ++checked;
        }
    }
    op_ptr = saved;
    ui_set_language("en");
    printf("%s: %d interface, effect, story and alternate lookups matched\n", code, checked);
    cJSON_Delete(document);
    return total;
}

static void check_hint_terms(cptr code)
{
    if (language_is_cjk(code)) {
        int actions[] = { SDL_PANEL_CLICK_INVENTORY, SDL_PANEL_CLICK_EQUIPMENT,
            SDL_PANEL_CLICK_CHARACTER, SDL_PANEL_CLICK_SMITHING, SDL_PANEL_CLICK_ABILITIES,
            SDL_PANEL_CLICK_SONG, SDL_PANEL_CLICK_SUPPLIES_LIGHTS, SDL_PANEL_CLICK_COMPACT };
        for (size_t i = 0; i < N_ELEMENTS(actions); i++) {
            for (int touch = 0; touch <= 1; ++touch) {
                byte attrs[512];
                SDL_memset(attrs, TERM_WHITE, sizeof(attrs));
                cptr text = sdl_character_panel_click_tooltip_text(actions[i], touch);
                assert(text && strlen(text) < sizeof(attrs));
                sdl_object_tooltip_semantic_attrs(text, attrs, sizeof(attrs));
                assert(memchr(attrs, TERM_L_BLUE, strlen(text)));
                assert(memchr(attrs, TERM_UMBER, strlen(text)));
                for (int k = 1; text[k]; ++k)
                    if (((unsigned char)text[k] & 0xc0) == 0x80)
                        assert(attrs[k] == attrs[k-1]);
            }
        }
    }
    if (language_is_cjk(code)) {
        cptr sample = streq(code, "ja") ? "5. 近くにいる怪物には気をつけよう。"
            : streq(code, "ko") ? "5. 근처의 괴물이 당신을 눈치챌 수 있습니다."
            : "5. 留意附近的怪物，不要掉以轻心。";
        byte attrs[128];
        sdl_hint_quest_text_run runs[64];
        TTF_Font *font = sdl_story_font_for_height(24);
        int lines = 0;
        sdl_hint_quest_context_attrs(sample, TERM_WHITE, attrs, sizeof(attrs));
        float width = 0;
        int count = sdl_hint_quest_layout_text_runs(font, sample, attrs, 145,
            runs, N_ELEMENTS(runs), &lines, &width);
        int end = 0, first_end = 0;
        for (int i = 0; i < count; ++i) {
            assert(runs[i].start == end && runs[i].len > 0);
            assert(utf8_safe_prefix_len(sample + end, runs[i].len) == runs[i].len);
            end += runs[i].len;
            if (!runs[i].line) first_end = end;
        }
        assert(first_end > 3 && lines > 1 && end == (int)strlen(sample));
        assert(width <= 146);
    }
    size_t variants = 0;
    for (size_t i = 0; i < N_ELEMENTS(sdl_hint_quest_context_rules); ++i) {
        const sdl_hint_quest_context_rule *rule = &sdl_hint_quest_context_rules[i];
        cptr form = ui_hint_terms(rule->phrase);
        while (form && *form) {
            size_t len = strcspn(form, "|");
            char phrase[256], sample[300];
            byte attrs[sizeof(sample)];
            assert(len && len < sizeof(phrase));
            memcpy(phrase, form, len);
            phrase[len] = '\0';
            strnfmt(sample, sizeof(sample), "«%s»", phrase);
            sdl_hint_quest_context_attrs(sample, TERM_WHITE, attrs, sizeof(attrs));
            for (size_t j = 0; j < strlen(sample); ++j) {
                byte expected = (j < strlen("«") || j >= strlen("«") + len)
                    ? TERM_WHITE : rule->attr;
                if (attrs[j] != expected)
                    fprintf(stderr, "%s: highlight %s (%s) at byte %zu\n", code, phrase, rule->phrase, j);
                assert(attrs[j] == expected);
            }
            strnfmt(sample, sizeof(sample), "é%sé", phrase);
            sdl_hint_quest_context_attrs(sample, TERM_WHITE, attrs, sizeof(attrs));
            assert(attrs[strlen("é")] == TERM_WHITE);
            ++variants;
            if (!form[len]) break;
            form += len + 1;
        }
    }
    if (!variants) return;
    static const char *tips[] = { /* HINT_FIXTURES */ };
    for (size_t i = 0; i < N_ELEMENTS(tips); ++i) {
        cptr text = ui_story_text(tips[i]);
        assert(!streq(text, tips[i]));
        byte attrs[SDL_HINT_QUEST_TEXT_LEN];
        bool expected[256] = {false}, seen[256] = {false};
        ui_set_language("en");
        assert(strlen(tips[i]) < sizeof(attrs));
        sdl_hint_quest_context_attrs(tips[i], TERM_WHITE, attrs, sizeof(attrs));
        for (size_t j = 0; tips[i][j]; ++j)
            expected[attrs[j]] = true;
        ui_set_language(code);
        assert(strlen(text) < sizeof(attrs));
        sdl_hint_quest_context_attrs(text, TERM_WHITE, attrs, sizeof(attrs));
        for (size_t j = 0; text[j]; ++j) {
            if (((unsigned char)text[j] & 0xc0) == 0x80)
                assert(j && attrs[j] == attrs[j-1]);
            seen[attrs[j]] = true;
        }
        /* Translation can join or split words. Preserve every category of
         * emphasis, including a separate warning and benefit in one tip. */
        for (int color = 0; color < 256; ++color) {
            if (color == TERM_WHITE || !expected[color]) continue;
            if (!seen[color])
                fprintf(stderr, "%s: missing colour %d in %s\n", code, color, text);
            assert(seen[color]);
        }
    }
    printf("%s: %zu inflected forms and %zu survival tips highlighted\n",
        code, variants, N_ELEMENTS(tips));
}

static int check_catalogues(cptr path)
{
    char *contents = SDL_LoadFile(path, NULL);
    assert(contents);
    cJSON *catalogues = cJSON_Parse(contents), *item;
    SDL_free(contents);
    assert(cJSON_IsObject(catalogues));
    int count = 0;
    int log_entries = 0;
    ANGBAND_DIR_HELP = "lib/help";
    cJSON_ArrayForEach(item, catalogues) {
        cptr code = item->string;
        assert(cJSON_IsString(item));
        monster_set_language("en");
        character_set_language("en");
        item_set_language("en");
        log_set_language("ui");
        if (prefix(code, "messages.")) {
            code += strlen("messages.");
            ui_set_language("en");
            ability_set_language("ui");
            log_set_language(code);
            assert(streq(log_language(), code));
            log_entries += check_runtime_catalogue(code);
        } else if (prefix(code, "monsters.")) {
            code += strlen("monsters.");
            ui_set_language("en");
            ability_set_language("ui");
            monster_set_language(code);
            assert(streq(monster_language(), code));
        } else if (prefix(code, "characters.")) {
            code += strlen("characters.");
            ui_set_language("en");
            ability_set_language("ui");
            character_set_language(code);
            assert(streq(character_language(), code));
        } else if (prefix(code, "items.")) {
            code += strlen("items.");
            ui_set_language("en");
            ability_set_language("ui");
            item_set_language(code);
            assert(streq(item_language(), code));
        } else if (prefix(code, "abilities.")) {
            code += strlen("abilities.");
            ui_set_language("en");
            ability_set_language(code);
            assert(streq(ability_language(), code));
        } else {
            ability_set_language("ui");
            ui_set_language(code);
            assert(streq(ui_language(), code));
            check_hint_terms(code);
        }
        tutorial_set_language(streq(code, "ja") ? "zh" : "ja");
        for (int slot = 0; slot < STORY_FONT_SLOTS; slot++)
            check_glyphs(sdl_story_font_for_height_slot(22, slot), code, item->valuestring);
        count++;
    }
    ability_set_language("ui");
    item_set_language("en");
    monster_set_language("en");
    character_set_language("en");
    log_set_language("ui");
    /* History survives locale changes and can be loaded on a new install. */
    ui_set_language("en");
    TTF_Font *history = sdl_story_font_for_height_slot(23, SDL_STORY_FONT_SLOT_LOG);
    cJSON_ArrayForEach(item, catalogues) {
        if (!prefix(item->string, "messages.")) continue;
        sdl_cover_log_glyphs(history, item->valuestring, strlen(item->valuestring));
        check_glyphs(history, item->string, item->valuestring);
    }
    cJSON_Delete(catalogues);
    printf("%d translated log entries matched the runtime lookup with the interface set to English\n",
        log_entries);
    return count;
}

int main(int argc, char **argv)
{
    assert(argc == 2 || argc == 3);
    log_set_quiet(true);
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    assert(SDL_Init(SDL_INIT_VIDEO) && TTF_Init());
    sdl_config_set_defaults(&config);
    SDL_strlcpy(config.story_font, "lib/xtra/font/Cinzel-Medium.ttf", sizeof(config.story_font));
    SDL_strlcpy(config.story_font2, "lib/xtra/font/MarcellusSC-Regular.ttf", sizeof(config.story_font2));
    SDL_strlcpy(config.monospace_font, "lib/xtra/font/VictorMono-Medium.ttf", sizeof(config.monospace_font));
    g_state.window = SDL_CreateWindow("Interface font fixture", 640, 192, SDL_WINDOW_HIDDEN);
    assert(g_state.window);
    g_state.renderer = SDL_CreateRenderer(g_state.window, "software");
    assert(g_state.renderer);
    for (int i = 0; i < 256; i++) {
        const byte *color = angband_color_table[i];
        g_state.palette[i] = (SDL_Color){color[1], color[2], color[3], 255};
    }
    sdl_view *view = &g_views[PANE_MAIN];
    view->cols = 40;
    view->rows = 8;
    view->cell_w = 16;
    view->cell_h = 24;
    view->rect = (SDL_Rect){0, 0, 640, 192};
    view->canvas = SDL_CreateTexture(g_state.renderer, SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET, view->rect.w, view->rect.h);
    assert(view->canvas);
    view->font_atlas = sdl_load_ttf_font_cells(config.monospace_font,
        view->cell_w, view->cell_h, NULL);
    assert(view->font_atlas && !sdl_view_link_term(view, PANE_MAIN));
    Term_activate(&view->t);
    term_screen = Term;
    sdl_set_present_suppressed(true);
    check_turkish_titles();
    check_sample(view, "ro", "Inițializare și opțiuni", "Ș");
    check_sample(view, "bg", "Ръце и оръжия", "ѝ");
    check_sample(view, "uk", "Спорядження й зброя", "Ї");
    check_sample(view, "ja", "持ち物と装備", "持");
    check_sample(view, "ko", "소지품과 장비", "품");
    check_sample(view, "zh", "物品和装备", "装");
    for (int tiles = 0; tiles <= 1; tiles++) {
        Term->higher_pict = tiles;
        ui_set_language("ru");
        check_incremental(view, "Меч 1", "Мир 1");
        check_incremental(view, "Меч 1", "Меч 2");
        check_selected(view, "Жук");
        ui_set_language("fr");
        check_incremental(view, "épée 1", "épée 2");
        ui_set_language("zh");
        check_incremental(view, "一丁 x", "一七 x");
        check_selected(view, "装备");
    }
    /* A glowing tile beside selected text shares its attribute. The lone
     * high byte remains pict, and the 0xff bigtile continuation is skipped. */
    Term_clear();
    Term->pict_hook = record_tile;
    Term_putstr(2, 1, -1, 0xC1, "Ж");
    Term_queue_char(4, 1, 0xC1, (char)0xA1, 0, 0);
    Term_queue_char(5, 1, 0xFF, (char)0xFF, 0, 0);
    Term_fresh();
    assert(glowing_tiles == 1);
    Term->higher_pict = false;
    check_picker();
    int count = check_catalogues(argv[1]);
    if (argc == 3)
        capture_pickers(argv[2]);
    printf("SDL UI fonts, native picker labels, terminal pixels and %d catalogue repertoires passed\n",
        count);
    return 0;
}
'''


def repertoire(path, domains=("strings", "messages", "effects", "narrative", "emberfall")):
    catalogue = json.loads(path.read_text(encoding="utf-8"))
    text = {char for domain in domains
            for entry in catalogue[domain].values() for char in entry
            if not char.isspace()}
    return "".join(sorted(text))


def serial_repertoire(path, group):
    entries = json.loads(path.read_text(encoding="utf-8"))[group]
    return "".join(sorted({ch for entry in entries.values()
                           for row in (entry, entry.get("emberfall", {}))
                           for value in row.values() if isinstance(value, str)
                           for ch in value if not ch.isspace()}))


def guide_repertoire(code):
    def chars(value):
        if isinstance(value, dict):
            for entry in value.values():
                yield from chars(entry)
        elif isinstance(value, list):
            for entry in value:
                yield from chars(entry)
        elif isinstance(value, str):
            yield from (ch for ch in value if not ch.isspace())
    return "".join(sorted({ch for guide in ("reference", "tutorials")
        for ch in chars(json.loads((ROOT / f"lib/help/{guide}.{code}.json").read_bytes()))}))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    checks = parser.add_mutually_exclusive_group()
    checks.add_argument("--samples-only", action="store_true")
    checks.add_argument("--language", choices=LANGUAGES, action="append")
    parser.add_argument("--capture", action="store_true")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "check.c"
    # Exercise the actual renderer on both settings' authored tips. The
    # English reference decides which tips are expected to contain a colour.
    template = (ROOT / "lib/edit/skeleton_note.txt").read_text(encoding="utf-8-sig")
    variants = dict(json.loads((ROOT / "lib/pref/generic_lore_environment.json")
                               .read_bytes())["descriptions"])
    rules = (ROOT / "src/sdl/ui/sdl-hint-quest-menu.c").read_text(encoding="utf-8")
    rules = rules.split("sdl_hint_quest_context_rules[] = {")[1].split("};")[0]
    terms = re.findall(r'\{ "([^"]+)", TERM_', rules)
    pattern = re.compile(r"(?<![\w-])(?:" + "|".join(map(re.escape, terms)) + r")(?![\w-])", re.I)
    tips = [line.split(":", 4)[-1].strip() for line in template.splitlines()
            if line.startswith("M:") and ":TIP:" in line]
    fixtures = [json.dumps(text, ensure_ascii=False) for tip in tips
                for text in (tip, variants[tip]) if pattern.search(text)]
    assert fixtures
    source.write_text(HARNESS.replace("/* HINT_FIXTURES */", ",\n".join(fixtures)), encoding="utf-8")
    objects = shlex.split((BUILD / "CMakeFiles/sil-more.dir/objects1.rsp").read_text())
    response = OUT / "objects.rsp"
    sources = ("src/z-term.c", "src/sdl/render/sdl-text.c", "src/sdl/render/sdl-present.c",
               "src/sdl/render/sdl-fonts.c")
    excluded = ("/src/main.c.obj", "/src/sdl/ui/sdl-question-menu.c.obj",
                "/src/sdl/ui/sdl-hint-quest-menu.c.obj", "/src/sdl/input/sdl-tooltips.c.obj",
                *(f"/{unit}.obj" for unit in sources))
    response.write_text("\n".join(f'"{obj}"' for obj in objects
                                  if not obj.endswith(excluded)), encoding="utf-8")
    env = os.environ.copy()
    env["PATH"] = os.pathsep.join([
        *(str(BUILD / "_deps" / dep) for dep in ("SDL", "SDL_ttf", "SDL_image", "SDL_mixer")),
        "C:/msys64/mingw64/bin", "C:/msys64/usr/bin", env["PATH"],
    ])
    exe = OUT / "check.exe"
    subprocess.run(["C:/msys64/mingw64/bin/cc.exe", "-DUSE_SDL", "-std=c17", "-O0",
                    "@CMakeFiles/sil-more.dir/includes_C.rsp", str(source),
                    *(str(ROOT / unit) for unit in sources), "@" + str(response),
                    "@CMakeFiles/sil-more.dir/linkLibs.rsp", "-Wl,--wrap=sdl_touch_only_device_active",
                    "-o", str(exe)],
                   cwd=BUILD, env=env, check=True)
    locales = () if args.samples_only else args.language or LANGUAGES
    repertoires = {code: repertoire(ROOT / f"lib/help/ui.{code}.json") + guide_repertoire(code)
                   for code in locales}
    repertoires.update({f"messages.{code}": repertoire(
        ROOT / f"lib/help/ui.{code}.json", ("messages", "emberfall")) for code in locales})
    repertoires.update({f"items.{code}": repertoire(
        ROOT / f"lib/help/items.{code}.json", ("names", "descriptions")) for code in locales})
    for group in ("abilities", "monsters", "characters"):
        repertoires.update({f"{group}.{code}": serial_repertoire(
            ROOT / f"lib/help/{group}.{code}.json", group) for code in locales})
    fixtures = OUT / "repertoires.json"
    fixtures.write_text(json.dumps(repertoires, ensure_ascii=False), encoding="utf-8")
    command = [str(exe), str(fixtures)]
    if args.capture:
        command.append(str(OUT))
    subprocess.run(command, cwd=ROOT, env=env, check=True, timeout=60)


if __name__ == "__main__":
    main()
