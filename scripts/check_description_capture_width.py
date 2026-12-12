#!/usr/bin/env python3
"""Check real description capture wrapping against the modal thumb reservation.

Uses the production SDL layout and terminal text writer at phone sizes. The
thumb stub models its runtime predicate: modal controls appear only after the
interactive overlay becomes active. No player files are loaded.
"""
import inspect
import check_phone_overlays_layout as overlays

HARNESS = overlays.HARNESS[:overlays.HARNESS.index('static void inside(')]
HARNESS = HARNESS.replace('#include "sdl/input/sdl-touch-controls.c"', '')
HARNESS = HARNESS.replace(
    'bool __wrap_sdl_touch_thumb_current_bounds(SDL_FRect *r){return false;}',
    '''bool __wrap_sdl_touch_thumb_current_bounds(SDL_FRect *r){
    if(!g_description_overlay.active || !g_description_overlay.interactive
        || !g_description_overlay.footer_action_count)
        return false;
    if(width<height) *r=(SDL_FRect){40,height-150*density,width-80,100*density};
    else *r=(SDL_FRect){40,130,182,440};
    return true;
}''')
HARNESS += r'''
bool __wrap_sdl_mobile_portrait_layout_active(void) { return width<height; }
static void check_capture(bool interactive) {
    term scratch;
    term *previous=Term;
    char paragraph[2048];
    paragraph[0]='\0';
    for(int i=0;i<12;i++) SDL_strlcat(paragraph,
        "   A simple arrow of ash or birch, iron-headed and fletched for useful service. "
        "The waybread of the Elves is wrapped in leaves of mallorn. ",sizeof(paragraph));
    character_icky=1;
    g_description_overlay=(description_overlay_state){0};
    sdl_description_overlay_set_footer("Space Pick Up  Esc Close",true);
    sdl_description_overlay_add_footer_action(' ',"Space Pick Up");
    sdl_description_overlay_add_footer_action(ESCAPE,"Esc Close");
    int cols=sdl_description_overlay_capture_cols(100,interactive);
    assert(!g_description_overlay.active && !g_description_overlay.interactive);
    assert(g_description_overlay.footer_action_count==2);
    assert(term_init(&scratch,cols,255,16)==0);
    Term_activate(&scratch); text_out_wrap=text_out_indent=0;
    text_out_to_screen(TERM_WHITE,paragraph);
    int rows=scratch.scr->cy+1;
    byte *attrs=calloc(cols*rows,1);
    char *chars=calloc(cols*rows,1);
    assert(attrs&&chars);
    for(int y=0;y<rows;y++)for(int x=0;x<cols;x++) {
        attrs[y*cols+x]=scratch.scr->a[y][x];
        chars[y*cols+x]=scratch.scr->c[y][x];
    }
    g_description_overlay=(description_overlay_state){.active=true,
        .interactive=interactive,.attrs=attrs,.chars=chars,
        .width=cols,.height=rows,.target_cols=cols,.footer_action_count=2};
    description_overlay_layout layout;
    assert(sdl_description_overlay_layout(&layout));
    if(cols>layout.visible_cols) fprintf(stderr,
        "capture %d cols exceeds displayed %d at %dx%d big=%d interactive=%d\n",
        cols,layout.visible_cols,width,height,config.bigger_font,interactive);
    assert(cols<=layout.visible_cols);
    for(int y=0;y<rows;y++)for(int x=layout.visible_cols;x<cols;x++)
        assert(chars[y*cols+x]==' ');
    assert(layout.max_scroll>=0);
    g_description_overlay=(description_overlay_state){0};
    character_icky=0;
    Term_activate(previous);term_nuke(&scratch);free(attrs);free(chars);
}
static SDL_Surface *recall_row_pixels(const description_overlay_layout *layout,
    SDL_Texture *atlas, int atlas_w, int atlas_h, bool colored)
{
    Term_clear();
    Term_gotoxy(2, 0);
    text_out_to_screen(TERM_WHITE, "глубине ");
    text_out_to_screen(colored ? TERM_YELLOW : TERM_WHITE, "1000 футов");
    text_out_to_screen(TERM_WHITE, ".  Об атаках");
    /* An explicit column after an unwritten gap must still line up. */
    Term_putstr(54, 0, -1, TERM_WHITE, "X");
    description_overlay_state overlay = {
        .width = Term->wid, .height = 1,
        .attrs = Term->scr->a[0], .chars = Term->scr->c[0],
    };
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    assert(SDL_RenderClear(g_state.renderer));
    sdl_description_overlay_render_row(&overlay, layout, atlas, atlas_w, atlas_h, 0, 0);
    SDL_Surface *image = SDL_RenderReadPixels(g_state.renderer, NULL);
    assert(image);
    return image;
}

static void check_recall_color_spacing(void)
{
    const int cell = 12, height = 24;
    SDL_Surface *target = SDL_CreateSurface(60 * cell, height, SDL_PIXELFORMAT_RGBA32);
    assert(target);
    g_state.renderer = SDL_CreateSoftwareRenderer(target);
    assert(g_state.renderer);
    SDL_strlcpy(config.monospace_font, "MONO_FIXTURE_PATH", sizeof(config.monospace_font));
    SDL_Texture *atlas = sdl_load_ttf_font_cells(config.monospace_font, cell, height, NULL);
    assert(atlas);
    description_overlay_layout layout = {.cell_w = cell, .cell_h = height};
    SDL_Surface *plain = recall_row_pixels(&layout, atlas, cell, height, false);
    SDL_Surface *colored = recall_row_pixels(&layout, atlas, cell, height, true);
    int yellow_ink = 0, fixed_ink = 0;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < target->w; x++) {
            Uint8 r1, g1, b1, a1, r2, g2, b2, a2;
            assert(SDL_ReadSurfacePixel(plain, x, y, &r1, &g1, &b1, &a1));
            assert(SDL_ReadSurfacePixel(colored, x, y, &r2, &g2, &b2, &a2));
            assert((r1 > 32) == (r2 > 32));
            if (r2 > 64 && g2 > 64 && b2 < 16) {
                /* After indentation and "глубине ", spanning "1000 футов". */
                assert(x >= 10 * cell && x < 20 * cell);
                yellow_ink++;
            }
            if (x >= 54 * cell && x < 55 * cell && r2 > 32)
                fixed_ink++;
        }
    }
    assert(yellow_ink > 0 && fixed_ink > 0);
    SDL_DestroySurface(plain);
    SDL_DestroySurface(colored);
    SDL_DestroyTexture(atlas);
    sdl_ui_text_cache_clear();
    SDL_DestroyRenderer(g_state.renderer);
    g_state.renderer = NULL;
    SDL_DestroySurface(target);
    puts("Colored Cyrillic recall preserves monochrome glyph positions, intentional spaces and fixed columns PASS");
}

static void check_mixed_item_capture(void)
{
    term scratch;
    term *previous = Term;
    text_out_wrap_region region;
    int cols = sdl_description_overlay_capture_cols(100, true);
    int control_rows, control_cols, control_pixels;
    assert(sdl_description_overlay_capture_flow(false, true, false, cols,
        &control_rows, &control_cols, &control_pixels));
    assert(term_init(&scratch, 4 * cols + 1, 120, 16) == 0);
    Term_activate(&scratch);
    text_out_wrap = cols;
    text_out_indent = 0;
    text_out_wrap_region_push(control_rows, control_cols, control_pixels, &region);
    for (int i = 0; i < 4; i++) {
        text_out_to_screen_overlay_mono(TERM_WHITE,
            "Предмет можно держать наготове в разгрузке или убрать в рюкзак. "
            "Дальность метания: ");
        text_out_to_screen_overlay_mono(TERM_YELLOW, "11");
        text_out_to_screen_overlay_mono(TERM_WHITE,
            " кл. (Dagger, 界). Наносит урон при попадании.\n");
    }
    int widest_body = 0, colored_digits = 0;
    for (int y = 0; y < scratch.scr->cy; y++) {
        cptr line = scratch.scr->c[y];
        int used = scratch.wid;
        while (used && (line[used - 1] == ' ' || line[used - 1] == '\0')) used--;
        for (int x = 0; x < used;) {
            int bytes = utf8_sequence_len_n(line + x, used - x);
            assert(bytes > 0);
            if ((unsigned char)line[x] >= 0x80) assert(bytes > 1);
            if (scratch.scr->a[y][x] == TERM_YELLOW && line[x] == '1')
                colored_digits++;
            x += bytes;
        }
        int cells = utf8_display_width_n(line, used);
        assert(cells <= (y < control_rows ? control_cols : cols));
        if (y >= control_rows) widest_body = MAX(widest_body, cells);
    }
    assert(widest_body > 3 * cols / 4 && colored_digits == 8);
    text_out_wrap_region_pop(&region);
    text_out_wrap = 0;
    Term_activate(previous);
    term_nuke(&scratch);

    description_overlay_layout layout = {.visible_cols = 12, .cell_w = 12};
    cptr caption = "Прокрутить страницу";
    int fitted = sdl_description_overlay_fit_footer(NULL, &layout, caption, "1/5");
    assert(fitted == (int)strlen("Прокрути"));
    assert(utf8_display_width_n(caption, fitted) == 8);
    puts("Mixed UTF-8 item rows fill the panel, preserve color and fit beneath controls; the footer leaves room for scrolling PASS");
}

int main(int argc,char **argv){
    assert(argc==6);setbuf(stdout,NULL);log_set_quiet(true);
    width=atoi(argv[1]);height=atoi(argv[2]);density=atof(argv[3]);
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER,"dummy");
    assert(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)&&TTF_Init());
    sdl_config_set_defaults(&config);
    config.main_view_scale=2;
    config.mobile_portrait_mode=width<height;
    SDL_strlcpy(config.story_font2,argv[4],sizeof(config.story_font2));
    SDL_strlcpy(config.story_font,argv[5],sizeof(config.story_font));
    g_state.system_scale=density;
    term base;assert(term_init(&base,100,24,16)==0);Term_activate(&base);
    for(int big=0;big<2;big++) {
        config.bigger_font=big;
        check_capture(true);check_capture(false);
        check_mixed_item_capture();
    }
    check_recall_color_spacing();
    Term_activate(NULL);term_nuke(&base);
    printf("Description %dx%d @%.3f: normal/big modal/inline wrapping and restored state PASS\n",
        width,height,density);
    return 0;
}
'''


def main():
    driver = overlays.runner
    driver.HARNESS = HARNESS.replace('MONO_FIXTURE_PATH',
        (driver.ROOT / 'lib/xtra/font/VictorMono-Medium.ttf').as_posix())
    driver.OUT = driver.ROOT / 'scripts/output/description-capture-check'
    code = inspect.getsource(driver.main)
    code = code.replace('"/src/sdl/ui/sdl-halls-screen.c.obj",',
        '"/src/sdl/ui/sdl-menus.c.obj", "/src/sdl/input/sdl-tooltips.c.obj", '
        '"/src/sdl/ui/sdl-hint-quest-menu.c.obj", "/src/sdl/ui/sdl-pane-menus.c.obj",')
    code = code.replace('--wrap=Term_keypress",',
        '--wrap=Term_keypress,--wrap=SDL_GetTicksNS,--wrap=sdl_overlay_pane_anchor_rect,--wrap=sdl_touch_thumb_current_bounds,--wrap=sdl_mobile_portrait_layout_active,--wrap=sdl_apply_config,--wrap=save_pane_config_to_json,--wrap=sdl_touch_only_device_active,--wrap=player_active_weapon_is_ranged,--wrap=player_quick_throw_available,--wrap=sdl_gamepad_send_key,--wrap=do_cmd_queue_floor_context_action,--wrap=floor_context_collect_square_actions,--wrap=touch_shortcut_context_action",')
    scope = driver.__dict__.copy()
    exec(code, scope)
    scope['main']()


if __name__ == '__main__':
    main()
