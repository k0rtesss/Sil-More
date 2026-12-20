#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "supplies.h"
#include "log/perf.h"
#include "support/screen.h"
#include "support/utf8.h"
#include "ui/ui-language.h"

typedef struct {
    bool valid;
    Uint64 content_hash;
    int content_w;
    int content_h;
} left_panel_render_cache;

static left_panel_render_cache g_left_panel_render_cache;

/* Keep menu text that needs UTF-8 or a proportional font separate from the
 * terminal grid, which owns selection fills, dividers and hit areas. */
typedef struct {
    int col, row;
    byte attr;
    bool align_right;
    char text[UTF8_GRID_ROW_SIZE];
} menu_grid_run;

static struct {
    menu_grid_run* runs;
    int count, capacity, modal_depth;
} menu_grid_text;

bool sdl_menu_grid_text_reset(bool enabled)
{
    const sdl_view* view = &g_views[PANE_MAIN];
    if (menu_grid_text.count)
        g_state.need_present = true;
    menu_grid_text.count = 0;
    if (!enabled || !view->term_ready || Term != &view->t || !view->canvas)
    {
        SDL_free(menu_grid_text.runs);
        menu_grid_text.runs = NULL;
        menu_grid_text.capacity = 0;
        return false;
    }

    /* A row may contain a name, state, and several colored spans. Reserve
     * the usual case once per page and grow for unusually dense rows. */
    int capacity = 4 * view->rows + S_MAX;
    if (capacity > menu_grid_text.capacity)
    {
        menu_grid_run* runs = SDL_realloc(menu_grid_text.runs,
            (size_t)capacity * sizeof(*runs));
        if (!runs)
            return false;
        menu_grid_text.runs = runs;
        menu_grid_text.capacity = capacity;
    }
    menu_grid_text.modal_depth = character_icky;
    return true;
}

bool sdl_menu_grid_text_add_aligned(int col, int row, byte attr, cptr text,
    bool align_right)
{
    if (!menu_grid_text.runs || !text || strlen(text) >= sizeof(menu_grid_text.runs[0].text))
        return false;
    if (menu_grid_text.count >= menu_grid_text.capacity)
    {
        int capacity = menu_grid_text.capacity * 2;
        menu_grid_run* runs = SDL_realloc(menu_grid_text.runs,
            (size_t)capacity * sizeof(*runs));
        if (!runs)
            return false;
        menu_grid_text.runs = runs;
        menu_grid_text.capacity = capacity;
    }
    menu_grid_run* run = &menu_grid_text.runs[menu_grid_text.count++];
    run->col = col;
    run->row = row;
    run->attr = attr;
    run->align_right = align_right;
    SDL_strlcpy(run->text, text, sizeof(run->text));
    g_state.need_present = true;
    return true;
}

bool sdl_menu_grid_text_add(int col, int row, byte attr, cptr text)
{
    return sdl_menu_grid_text_add_aligned(col, row, attr, text, false);
}

static bool sdl_smithing_backdrop(int depth);
static TTF_Font* sdl_smithing_face(int px, int height);

static bool sdl_render_menu_story_text(TTF_Font* font, const menu_grid_run* run,
    SDL_Color ink, const SDL_FRect* rect)
{
    int w, h;
    SDL_Texture* texture = sdl_ui_text_texture(font, run->text, ink, &w, &h);
    if (!texture || w <= 0 || h <= 0)
        return false;

    /* Fit the full shaped run inside its cells, keeping neighboring text
     * and click targets at the positions the menu calculated. */
    float scale = MIN(1.0f, MIN(rect->w / w, rect->h / h));
    SDL_FRect dst = { rect->x, rect->y + SDL_floorf((rect->h - h * scale) / 2),
        w * scale, h * scale };
    if (run->align_right)
        dst.x += SDL_floorf(rect->w - dst.w);
    sdl_ui_render_text_texture(texture, NULL, &dst);
    return true;
}

static void sdl_render_menu_grid_text(const sdl_view* view, bool story_font)
{
    if (!menu_grid_text.count || (menu_grid_text.modal_depth != character_icky
            && !sdl_smithing_backdrop(menu_grid_text.modal_depth)))
        return;
    TTF_Font* story = story_font ? sdl_smithing_face(view->cell_h, view->cell_h) : NULL;
    cptr path = config.monospace_font[0] ? config.monospace_font
        : "lib/xtra/font/VictorMono-Medium.ttf";
    TTF_Font* font = sdl_acquire_mono_font_cells(path, view->cell_w, view->cell_h);
    for (int i = 0; i < menu_grid_text.count; ++i)
    {
        const menu_grid_run* run = &menu_grid_text.runs[i];
        SDL_FRect rect;
        int bytes = (int)strlen(run->text);
        int cells = utf8_display_width_n(run->text, bytes);
        if (!sdl_main_cell_rect(run->col, run->row, cells, 1, &rect)
            || rect.w < cells * view->cell_w)
            continue;
        SDL_Color ink = sdl_color_from_attr(sdl_ui_text_fg_attr(run->attr));
        if (story && sdl_render_menu_story_text(story, run, ink, &rect))
            continue;
        if (font)
            sdl_render_mono_utf8_text_cells_at(view->font_atlas,
                view->font_atlas_cell_w > 0 ? view->font_atlas_cell_w : view->cell_w,
                view->font_atlas_cell_h > 0 ? view->font_atlas_cell_h : view->cell_h,
                font, (float)view->cell_w, (float)view->cell_h, rect.x, rect.y,
                0, 0, bytes, run->text, ink);
    }
}

static struct {
    bool active;
    int modal_depth;
    int tabs_row;
    int body_row;
    int divider_col;
    int summary_row;
    int footer_row;
    int title_end;
} smithing_sheet;

/* A native popup can push a screen without repainting the terminal.
 * The forge's text and artwork still belong to that visible background. */
static bool sdl_smithing_backdrop(int depth)
{
    return smithing_sheet.active && depth == smithing_sheet.modal_depth
        && depth < character_icky
        && (sdl_question_menu_is_active() || g_description_overlay.active);
}

static struct {
    SDL_Rect cells;
    int modal_depth;
    byte attr;
    char glyph;
} smithing_artwork;

void sdl_smithing_artwork_clear(void)
{
    if (smithing_artwork.cells.w == 0)
        return;

    smithing_artwork.cells = (SDL_Rect){ 0 };
    g_state.need_present = true;
}

void sdl_smithing_sheet_set(int tabs_row, int body_row, int divider_col,
    int summary_row, int footer_row, int title_end)
{
    const sdl_view* view = &g_views[PANE_MAIN];

    if (!view->term_ready || Term != &view->t)
        return;

    smithing_sheet.active = true;
    smithing_sheet.modal_depth = character_icky;
    smithing_sheet.tabs_row = tabs_row;
    smithing_sheet.body_row = body_row;
    smithing_sheet.divider_col = divider_col;
    smithing_sheet.summary_row = summary_row;
    smithing_sheet.footer_row = footer_row;
    smithing_sheet.title_end = title_end;
    g_state.need_present = true;
}

void sdl_smithing_sheet_clear(void)
{
    sdl_smithing_artwork_clear();
    if (smithing_sheet.active) {
        smithing_sheet.active = false;
        g_state.need_present = true;
    }
}

static void sdl_smithing_rule(float x, float y, float w, float h, Uint8 alpha)
{
    SDL_Color color = sdl_color_from_attr(TERM_SLATE);
    SDL_SetRenderDrawColor(g_state.renderer, color.r, color.g, color.b, alpha);
    SDL_RenderFillRect(g_state.renderer, &(SDL_FRect){ x, y, w, h });
}

static TTF_Font* sdl_smithing_face(int px, int height)
{
    int slot = config.smithing_story_font ? SDL_STORY_FONT_SLOT_MENU
        : SDL_STORY_FONT_SLOT_DEFAULT;
    TTF_Font* font = sdl_story_font_for_height_slot(px, slot);
    if (font && TTF_GetFontHeight(font) > height) {
        px = MAX(1, px * height / TTF_GetFontHeight(font));
        font = sdl_story_font_for_height_slot(px, slot);
    }
    return font;
}

static bool sdl_smithing_blank(const term_win* scr, int col, int row)
{
    const SDL_Rect* art = &smithing_artwork.cells;
    if ((smithing_artwork.modal_depth == character_icky
            || sdl_smithing_backdrop(smithing_artwork.modal_depth)) &&
        col >= art->x && col < art->x + art->w &&
        row >= art->y && row < art->y + art->h)
        return false;
    return scr->c[row][col] == ' ' && scr->a[row][col] < TERM_UI_SELECTED;
}

/* Reuse a blank cell from the same canvas to match the user's background.
 * The caller checks all neighboring content before clearing the original. */
static void sdl_smithing_replace_ink(const sdl_view* view, int row,
    int length, SDL_Texture* texture, SDL_FRect dst)
{
    const int cw = view->cell_w, ch = view->cell_h;
    SDL_FRect sample = { 0, (float)(row * ch), (float)cw, (float)ch };
    SDL_FRect erase = { dst.x, (float)(view->rect.y + view->margin_y + row * ch),
        (float)(length * cw), (float)ch };
    SDL_RenderTexture(g_state.renderer, view->canvas, &sample, &erase);
    sdl_ui_render_text_texture(texture, NULL, &dst);
}

/* The term still owns the title. Replace the ink only when its displayed
 * cells and adjacent whitespace can accommodate the configured story face. */
static void sdl_render_smithing_title(const sdl_view* view, int cols, int rows,
    float x, float y)
{
    cptr title = ui_text("Smithing");
    const int length = (int)strlen(title);
    const int col = cols >= 72 ? 3 : 2;
    const int row = rows >= 19 ? 1 : 0;
    const term_win* scr = view->t.old;
    const int cw = view->cell_w, ch = view->cell_h;
    int w, h;

    if (!scr || row >= smithing_sheet.tabs_row || col + length > cols
        || memcmp(scr->c[row] + col, title, length) != 0)
        return;

    /* Larger grids leave the row above the heading free for its ascenders. */
    int height = (row + 1) * ch;
    int px = row ? ch * 4 / 3 : ch;
    TTF_Font* font = sdl_smithing_face(px, height);
    SDL_Color ink = sdl_color_from_attr(TERM_WHITE);
    SDL_Texture* texture = font ? sdl_ui_text_texture(font, title, ink, &w, &h) : NULL;
    if (!texture || w <= 0 || h <= 0)
        return;

    float scale = 1.0f;
    if (config.smithing_story_font) {
        /* The forge status may be drawn later, over otherwise blank cells. */
        int width = (MIN(cols, smithing_sheet.title_end) - col) * cw;
        if (width <= 0)
            return;
        scale = MIN(1.0f, MIN((float)width / w, (float)height / h));
    } else if (h > height || w > (cols - col) * cw) {
        return;
    }

    int last = MIN(cols, col + (int)SDL_ceilf(w * scale / cw));
    for (int r = 0; r <= row; ++r) {
        for (int c = (r == row ? col + length : col); c < last; ++c) {
            if (!sdl_smithing_blank(scr, c, r))
                return;
        }
    }

    if (!sdl_smithing_blank(scr, 0, row))
        return;
    SDL_FRect dst = { x + col * cw, y + (row + 1) * ch - h * scale, w * scale, h * scale };
    sdl_smithing_replace_ink(view, row, length, texture, dst);
}

/* Only the labeled cells at the leading margin of either pane are section
 * headings. A range, draft indicator or cost column on the same row owns its
 * original pixels. Leave a full cell of air before such neighboring text. */
static void sdl_render_smithing_section(const sdl_view* view, int row, int col,
    int end, float x, float y)
{
    const byte attr = TERM_WHITE + TERM_SHADE;
    const term_win* scr = view->t.old;
    if (!scr || col >= end || scr->a[row][col] != attr ||
        scr->c[row][col] == ' ' || !sdl_smithing_blank(scr, 0, row))
        return;

    int text_end = col;
    while (text_end < end && scr->a[row][text_end] == attr)
        ++text_end;
    int length = text_end - col;
    char label[96];
    if ((size_t)length >= sizeof(label))
        return;
    memcpy(label, scr->c[row] + col, length);
    label[length] = '\0';

    int free_end = text_end;
    while (free_end < end && sdl_smithing_blank(scr, free_end, row))
        ++free_end;
    if (free_end < end && free_end > text_end)
        --free_end;

    const int cw = view->cell_w, ch = view->cell_h;
    /* Borrow a little leading only from blank rows. Dense compact headings
     * stay entirely inside the registered text row. */
    bool above = row > smithing_sheet.body_row && row != smithing_sheet.summary_row;
    bool below = row + 1 < smithing_sheet.footer_row &&
        row + 1 != smithing_sheet.summary_row;
    for (int i = col; i < free_end && (above || below); ++i) {
        above = above && sdl_smithing_blank(scr, i, row - 1);
        below = below && sdl_smithing_blank(scr, i, row + 1);
    }
    int extra = ch / 4;
    int height = ch + (above || below ? extra : 0);
    TTF_Font* font = sdl_smithing_face(ch, height);
    if (!font)
        return;
    SDL_Color ink = sdl_color_from_attr(TERM_L_BLUE);
    int w, h;
    SDL_Texture* texture = sdl_ui_text_texture(font, label, ink, &w, &h);
    if (!texture || h > height || w > (free_end - col) * cw)
        return;

    int leading = above ? (below ? extra / 2 : extra) : 0;
    SDL_FRect dst = { x + col * cw, y + row * ch - leading + (height - h) / 2,
        (float)w, (float)h };
    sdl_smithing_replace_ink(view, row, length, texture, dst);
    float rule_x = dst.x + dst.w + cw;
    float rule_w = MIN(6 * cw, x + free_end * cw - rule_x);
    if (rule_w >= 2 * cw)
        sdl_smithing_rule(rule_x, y + row * ch + ch / 2, rule_w, 1, 110);
}

static bool sdl_render_smithing_sheet(const sdl_view* view, int cols, int rows)
{
    const int cw = view->cell_w, ch = view->cell_h;
    const float x = (float)(view->rect.x + view->margin_x);
    const float y = (float)(view->rect.y + view->margin_y);
    const float width = (float)(cols * cw);
    const int margin = cols >= 72 ? 3 : cols >= 40 ? 2 : 1;
    const float inset = (float)(margin * cw);
    int tabs = smithing_sheet.tabs_row, body = smithing_sheet.body_row;
    int footer = smithing_sheet.footer_row;
    SDL_BlendMode previous_blend;

    if (!smithing_sheet.active || (smithing_sheet.modal_depth != character_icky
            && !sdl_smithing_backdrop(smithing_sheet.modal_depth))
        || tabs < 0 || tabs >= body || body > footer || footer >= rows)
        return false;

    SDL_GetRenderDrawBlendMode(g_state.renderer, &previous_blend);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    sdl_render_smithing_title(view, cols, rows, x, y);
    int divider = smithing_sheet.divider_col;
    bool split_body = divider > 0 && divider < cols;
    int left_end = (split_body ? divider : cols) - margin;
    for (int row = body; row < footer; ++row) {
        sdl_render_smithing_section(view, row, margin, left_end, x, y);
        if (split_body)
            sdl_render_smithing_section(view, row, divider + margin, cols - margin, x, y);
    }

    float tabs_y = y + tabs * ch, body_y = y + body * ch;
    float footer_y = y + footer * ch;

    /* Use the shared page margins for the rules and the work-order gutter.
     * The divider lives in the empty gap between the two column groups. */
    float rule_width = width - 2 * inset;
    sdl_smithing_rule(x + inset, tabs_y + ch - 1, rule_width, 1, 130);
    sdl_smithing_rule(x + inset, footer_y, rule_width, 1, 106);
    if (split_body) {
        float split = x + divider * cw + cw / 2;
        sdl_smithing_rule(split, body_y, 1, footer_y - body_y, 92);
    } else if (smithing_sheet.summary_row > body && smithing_sheet.summary_row < footer) {
        float split = y + smithing_sheet.summary_row * ch;
        sdl_smithing_rule(x + inset, split, rule_width, 1, 92);
    }
    SDL_SetRenderDrawBlendMode(g_state.renderer, previous_blend);
    return true;
}

bool sdl_smithing_artwork_set(const object_type* object, int col, int row,
    int cols, int rows)
{
    const sdl_view* view = &g_views[PANE_MAIN];
    byte attr;
    char glyph;

    sdl_smithing_artwork_clear();
    if (!object || !object->k_idx || graphics_are_ascii() || !g_state.tileset
        || !view->term_ready || Term != &view->t || col < 0 || row < 0
        || cols <= 0 || rows <= 0
        || col > sdl_main_view_visual_cols(view) - cols
        || row > sdl_main_view_visual_rows(view) - rows)
    {
        return false;
    }

    attr = object_attr(object);
    glyph = object_char(object);
    if (!(attr & TILE_FLAG) || !((byte)glyph & TILE_FLAG))
        return false;

    smithing_artwork.cells = (SDL_Rect){ col, row, cols, rows };
    smithing_artwork.modal_depth = character_icky;
    smithing_artwork.attr = attr;
    smithing_artwork.glyph = glyph;
    g_state.need_present = true;
    return true;
}

static void sdl_render_smithing_artwork(const sdl_view* view, int cols, int rows)
{
    const SDL_Rect* cells = &smithing_artwork.cells;
    int width = cells->w * view->cell_w;
    int height = cells->h * view->cell_h;
    int side = MIN(width, height);
    SDL_FRect dst;

    /* A nested terminal popup owns its screen while the editor waits for input. */
    if (side <= 0 || (character_icky != smithing_artwork.modal_depth
            && !sdl_smithing_backdrop(smithing_artwork.modal_depth))
        || graphics_are_ascii() || cells->x + cells->w > cols
        || cells->y + cells->h > rows)
    {
        return;
    }

    dst = (SDL_FRect){
        .x = (float)(view->rect.x + view->margin_x
            + cells->x * view->cell_w + (width - side) / 2),
        .y = (float)(view->rect.y + view->margin_y
            + cells->y * view->cell_h + (height - side) / 2),
        .w = (float)side,
        .h = (float)side,
    };
    sdl_restore_tileset_mod();
    sdl_draw_tileset_sprite(smithing_artwork.attr, smithing_artwork.glyph,
        &dst, false);
}

void sdl_touch_pane_render(void)
{
    SDL_FRect slot_rects[SDL_TOUCH_PANE_BUTTON_COUNT];
    SDL_FRect pane_rect;
    SDL_Color frame = g_state.palette[TERM_WHITE];
    SDL_Color muted = g_state.palette[TERM_SLATE];
    SDL_Color selected = g_state.palette[TERM_YELLOW];
    SDL_Rect pane;
    int panel = sdl_touch_pane_active_panel();

    if (!sdl_touch_pane_current_rect(&pane))
        return;

    if (!sdl_touch_pane_compute_layout(&pane, slot_rects))
        return;

    pane_rect = (SDL_FRect){
        .x = (float)pane.x,
        .y = (float)pane.y,
        .w = (float)pane.w,
        .h = (float)pane.h,
    };

    SDL_SetRenderDrawColor(g_state.renderer, 12, 12, 12, 255);
    SDL_RenderFillRect(g_state.renderer, &pane_rect);
    if (config.show_pane_borders)
        SDL_SetRenderDrawColor(g_state.renderer, frame.r, frame.g, frame.b, 180);
    else
        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderRect(g_state.renderer, &pane_rect);

    for (int visual_index = 0; visual_index < SDL_TOUCH_PANE_VISIBLE_BUTTON_COUNT; visual_index++) {
        SDL_Color text_color;
        SDL_Color border_color;
        SDL_FRect shadow;
        char label[64];
        char symbol[32];
        int i = sdl_touch_pane_visible_slot_at(visual_index);
        int binding;
        bool toggled;

        if (i < 0)
            continue;
        if (!sdl_touch_pane_slot_visible_in_current_mode(i))
            continue;

        binding = sdl_touch_pane_effective_binding_for_panel(panel, i);
        toggled = ((binding == GAMEPAD_BIND_SHIFT && g_touch_pane_second_panel)
            || (binding == GAMEPAD_BIND_CTRL && sdl_gamepad_ctrl_active())
            || sdl_pointer_attack_binding_toggled(binding));

        shadow = slot_rects[i];
        shadow.x += 2.0f;
        shadow.y += 2.0f;

        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 160);
        SDL_RenderFillRect(g_state.renderer, &shadow);

        if (binding == GAMEPAD_BIND_NONE) {
            SDL_SetRenderDrawColor(g_state.renderer, 26, 26, 26, 255);
            text_color = muted;
            border_color = muted;
        } else if (toggled) {
            SDL_SetRenderDrawColor(g_state.renderer, 34, 34, 34, 255);
            text_color = selected;
            border_color = selected;
        } else {
            SDL_SetRenderDrawColor(g_state.renderer, 34, 34, 34, 255);
            text_color = frame;
            border_color = frame;
        }

        SDL_RenderFillRect(g_state.renderer, &slot_rects[i]);
        SDL_SetRenderDrawColor(g_state.renderer, border_color.r, border_color.g, border_color.b, 220);
        SDL_RenderRect(g_state.renderer, &slot_rects[i]);

        if (sdl_touch_pane_binding_is_direction(binding)) {
            sdl_touch_pane_draw_arrow(&slot_rects[i], binding, text_color);
            continue;
        }

        sdl_touch_pane_display_label_for_slot(panel, i, label, sizeof(label));
        if (i == SDL_TOUCH_PANE_CENTER_SLOT
            && sdl_touch_pane_confirm_binding(binding))
        {
            if (!label[0])
                SDL_strlcpy(label, "Confirm", sizeof(label));
            if (streq(label, "Confirm"))
                SDL_strlcpy(symbol, "(pick)", sizeof(symbol));
            else
                symbol[0] = '\0';
        } else {
            sdl_touch_pane_binding_symbol(binding, symbol, sizeof(symbol));
            if (!config.touch_pane_key_labels_visible
                || sdl_touch_pane_should_hide_symbol(label, symbol))
            {
                symbol[0] = '\0';
            }
        }
        sdl_touch_pane_draw_button_text(&slot_rects[i], label, symbol, text_color);
    }

    if (g_touch_pane_flash_slot >= 0) {
        g_touch_pane_flash_slot = -1;
        g_touch_pane_flash_until = 0;
    }
}

void sdl_restore_render_target(sdl_view* d)
{
    if (d && d->canvas)
        SDL_SetRenderTarget(g_state.renderer, d->canvas);
    else
        SDL_SetRenderTarget(g_state.renderer, NULL);
}

bool sdl_left_panel_ensure_canvas(int width, int height)
{
    int canvas_w;
    int canvas_h;

    if (width <= 0 || height <= 0)
        return false;

    /*
     * The expanded panel's measured height changes as transient status rows
     * appear and disappear. Reuse a canvas that is already large enough
     * instead of destroying and recreating a GPU texture every turn.
     */
    if (g_left_panel_canvas && g_left_panel_canvas_w >= width
        && g_left_panel_canvas_h >= height)
    {
        return true;
    }

    canvas_w = MAX(width, g_left_panel_canvas_w);
    canvas_h = MAX(height, g_left_panel_canvas_h);
    sdl_left_panel_canvas_destroy();
    g_left_panel_render_cache.valid = false;
    g_left_panel_canvas = SDL_CreateTexture(g_state.renderer,
        SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, canvas_w, canvas_h);
    if (!g_left_panel_canvas) {
        log_warn("Could not create left panel texture %dx%d: %s", canvas_w,
            canvas_h, SDL_GetError());
        return false;
    }

    SDL_SetTextureBlendMode(g_left_panel_canvas, SDL_BLENDMODE_NONE);
    SDL_SetTextureScaleMode(g_left_panel_canvas, SDL_SCALEMODE_NEAREST);
    g_left_panel_canvas_w = canvas_w;
    g_left_panel_canvas_h = canvas_h;
    return true;
}

bool sdl_left_panel_cell_is_tile(byte a, char c)
{
    return g_state.use_tiles && g_state.tileset
        && (a & TILE_FLAG) && (((byte)c) & TILE_FLAG);
}

void sdl_left_panel_debug_make_row_text(const term_win* scr, int row,
    int source_col, int end_col, char* out, size_t out_size,
    int* out_visible_width)
{
    int len = 0;
    int visible_col = -1;

    if (out && out_size > 0)
        out[0] = '\0';
    if (out_visible_width)
        *out_visible_width = 0;
    if (!scr || !scr->a || !scr->c || row < 0 || !scr->a[row]
        || !scr->c[row] || !out || out_size == 0)
    {
        return;
    }

    for (int col = source_col; col < end_col
         && len < (int)out_size - 1; col++)
    {
        byte a = scr->a[row][col];
        char c = scr->c[row][col];
        unsigned char uc = (unsigned char)c;

        if (sdl_left_panel_cell_has_visible_content(a, c))
            visible_col = col;

        if ((a == 255) && (uc == 0xFF))
            out[len++] = '~';
        else if (uc == 0)
            out[len++] = ' ';
        else if (uc < 32 || uc > 126)
            out[len++] = '?';
        else
            out[len++] = (char)uc;
    }
    out[len] = '\0';

    if (out_visible_width && visible_col >= source_col)
        *out_visible_width = visible_col - source_col + 1;
}

void sdl_left_panel_debug_log_source_row(const term* t,
    const term_win* scr, int source_row, int source_col, int width,
    int end_col, int dest_col, int dest_row, float content_x, int cell_w,
    int cell_h)
{
    char text[LEFT_PANEL_CONTENT_WID + 1];
    int visible_width = 0;

    if (!g_left_panel_debug_dump_rows || !t || !scr)
        return;

    sdl_left_panel_debug_make_row_text(scr, source_row, source_col, end_col,
        text, sizeof(text), &visible_width);
    log_trace("left-panel row: src_row=%d dst_row=%d src_col=%d "
        "requested_w=%d end_col=%d visible_w=%d dest_col=%d cell=%dx%d "
        "content_x=%.1f text='%s'",
        source_row, dest_row, source_col, width, end_col, visible_width,
        dest_col, cell_w, cell_h, (double)content_x, text);
}

SDL_Color sdl_left_panel_background_color(void)
{
    SDL_Color color = { 0, 0, 0, 255 };

    return color;
}

void sdl_render_mono_text_scaled(SDL_Texture* atlas, int atlas_cell_w,
    int atlas_cell_h, float cell_w, float cell_h, float origin_x,
    float origin_y, int x, int y, int n, const char* s, SDL_Color col)
{
    if (!atlas || atlas_cell_w <= 0 || atlas_cell_h <= 0
        || cell_w <= 0.0f || cell_h <= 0.0f || n <= 0 || !s)
    {
        return;
    }

    SDL_SetTextureColorMod(atlas, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(atlas, 255);

    for (int i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)s[i];
        SDL_FRect src = {
            (float)((ch & 15) * atlas_cell_w),
            (float)((ch >> 4) * atlas_cell_h),
            (float)atlas_cell_w,
            (float)atlas_cell_h,
        };
        SDL_FRect dst = {
            origin_x + ((float)x + (float)i) * cell_w,
            origin_y + (float)y * cell_h,
            cell_w,
            cell_h,
        };

        if (use_graphics == GRAPHICS_PSEUDO && solid_walls
            && (ch == '#' || ch == '%'))
        {
            SDL_SetRenderDrawColor(g_state.renderer, col.r, col.g, col.b,
                SDL_ALPHA_OPAQUE);
            SDL_RenderFillRect(g_state.renderer, &dst);
        }
        SDL_RenderTexture(g_state.renderer, atlas, &src, &dst);
    }
}

byte sdl_left_panel_pane_render_attr_for_cell(int source_col,
    int source_row, byte attr)
{
    int action;

    if (g_main_screen_panel_selected_action == SDL_PANEL_CLICK_NONE
        || !sdl_left_panel_pane_presentation_active())
        return attr;
    if (source_col < 0 || source_col >= LEFT_PANEL_CONTENT_WID
        || source_row < 0)
    {
        return attr;
    }

    action = sdl_visible_character_panel_click_action_at_cell(source_col,
        source_row);
    /* Pass row -1 so the whole block highlights together: any cell whose
     * block action matches the selected action lights up, not just one row. */
    if (action != SDL_PANEL_CLICK_NONE
        && sdl_character_panel_touch_zone_selected(action, -1))
    {
        return TERM_YELLOW;
    }

    return attr;
}

static Uint64 sdl_left_panel_hash_mix(Uint64 hash, Uint64 value)
{
    hash ^= value;
    hash *= 1099511628211ULL;
    return hash;
}

static Uint64 sdl_left_panel_source_hash(const term* source_term,
    const sdl_left_panel_metrics* metrics, int source_rows)
{
    term_win* scr;
    Uint64 hash = 1469598103934665603ULL;
    int cols;
    int rows;

    if (!source_term || !metrics || !source_term->scr)
        return 0;

    scr = source_term->scr;
    cols = MIN(LEFT_PANEL_CONTENT_WID, source_term->wid);
    rows = MIN(source_rows, source_term->hgt);

    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->collapsed);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->compact_row);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->cell_w);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->cell_h);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->content_cols);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->panel_rows);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->top_padding_h);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->bottom_padding_h);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)metrics->compact_segment_count);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)use_bigtile);
    hash = sdl_left_panel_hash_mix(hash, (Uint64)g_state.use_tiles);
    hash = sdl_left_panel_hash_mix(hash,
        sdl_mono_font_atlas_generation_for_cells(sdl_monospace_font_path(),
            metrics->cell_w, metrics->cell_h));
    hash = sdl_left_panel_hash_mix(hash,
        (Uint64)(op_ptr && styled_player_health_bar));
    hash = sdl_left_panel_hash_mix(hash,
        (Uint64)(op_ptr && styled_monster_health_bars));
    if (p_ptr && op_ptr && styled_player_health_bar) {
        hash = sdl_left_panel_hash_mix(hash, (Uint64)p_ptr->chp);
        hash = sdl_left_panel_hash_mix(hash, (Uint64)p_ptr->mhp);
    }
    if (sdl_combat_overlay_in_compact_row()) {
        char label[JEWELRY_PRESET_NAME_MAX + 16];
        int preset = sdl_combat_overlay_jewelry_preset_label(label,
            sizeof(label));
        const object_type* ring = preset >= 0
            ? jewelry_preset_object(preset, JEWELRY_PRESET_SLOT_LEFT) : NULL;
        hash = sdl_left_panel_hash_mix(hash, (Uint64)preset);
        for (const char* ch = label; *ch; ch++)
            hash = sdl_left_panel_hash_mix(hash, (Uint64)(byte)*ch);
        if (ring && ring->k_idx) {
            hash = sdl_left_panel_hash_mix(hash, object_attr(ring));
            hash = sdl_left_panel_hash_mix(hash, (byte)object_char(ring));
        }
    }

    for (int i = 0; i < metrics->compact_segment_count; i++) {
        hash = sdl_left_panel_hash_mix(hash,
            (Uint64)metrics->compact_source_rows[i]);
        hash = sdl_left_panel_hash_mix(hash,
            (Uint64)metrics->compact_widths[i]);
        hash = sdl_left_panel_hash_mix(hash,
            (Uint64)metrics->compact_heights[i]);
        hash = sdl_left_panel_hash_mix(hash,
            (Uint64)metrics->compact_output_cols[i]);
        hash = sdl_left_panel_hash_mix(hash,
            (Uint64)metrics->compact_output_rows[i]);
    }

    for (int row = 0; row < rows; row++) {
        if (!scr->a || !scr->c || !scr->a[row] || !scr->c[row])
            continue;

        for (int col = 0; col < cols; col++) {
            byte attr = sdl_left_panel_pane_render_attr_for_cell(col, row,
                scr->a[row][col]);
            byte ch = (byte)scr->c[row][col];
            byte terrain_attr = (scr->ta && scr->ta[row])
                ? scr->ta[row][col]
                : 0;
            byte terrain_ch = (scr->tc && scr->tc[row])
                ? (byte)scr->tc[row][col]
                : 0;
            byte health = (scr->health && scr->health[row])
                ? scr->health[row][col]
                : 0;

            hash = sdl_left_panel_hash_mix(hash, attr);
            hash = sdl_left_panel_hash_mix(hash, ch);
            hash = sdl_left_panel_hash_mix(hash, terrain_attr);
            hash = sdl_left_panel_hash_mix(hash, terrain_ch);
            hash = sdl_left_panel_hash_mix(hash, health);
        }
    }

    return hash;
}

/*
 * Render a continuous, pixel-accurate health bar on the row beneath the
 * player name in the styled left panel instead of the terminal health row.
 */
static bool sdl_render_left_panel_player_health_bar(int source_row,
    int source_col, int end_col, int dest_col, int dest_row, float content_x,
    float content_y, int cell_w, int cell_h)
{
    const int bar_col = COL_NAME;
    const int bar_cells = 12;
    byte fill_attr;
    SDL_Color fill_color;
    SDL_Color track_color;
    SDL_Color frame_color;
    SDL_FRect bar;
    SDL_FRect fill;
    float inset_x;
    float inset_y;
    float fraction;
    bool flush_top;

    if (!p_ptr || !op_ptr || !styled_player_health_bar || p_ptr->mhp <= 0)
        return false;
    if (source_row != ROW_NAME + 1)
        return false;
    if (source_col > bar_col || end_col < bar_col + bar_cells)
        return false;

    fill_attr = health_attr(p_ptr->chp, p_ptr->mhp);
    fill_attr = sdl_left_panel_pane_render_attr_for_cell(bar_col, source_row,
        fill_attr);
    fill_color = sdl_color_from_attr(sdl_ui_text_fg_attr(fill_attr));
    track_color = sdl_color_from_attr(TERM_L_DARK);
    frame_color = sdl_color_from_attr(TERM_SLATE);

    inset_x = (float)cell_w * 0.12f;
    if (inset_x < 1.0f)
        inset_x = 1.0f;
    flush_top = get_sdl_left_panel_compact_health_bar()
        && sdl_left_panel_pane_collapsed()
        && !sdl_left_panel_compact_row_mode()
        && dest_row == 0;
    inset_y = (float)cell_h * 0.24f;
    if (inset_y < 1.0f)
        inset_y = 1.0f;

    bar.x = content_x
        + (float)(dest_col + bar_col - source_col) * (float)cell_w
        + inset_x;
    bar.y = content_y + (float)dest_row * (float)cell_h
        + (flush_top ? 0.0f : inset_y);
    bar.w = (float)(bar_cells * cell_w) - 2.0f * inset_x;
    bar.h = (float)cell_h - 2.0f * inset_y;
    if (bar.w < 2.0f || bar.h < 2.0f)
        return false;

    SDL_SetRenderDrawColor(g_state.renderer, track_color.r, track_color.g,
        track_color.b, 255);
    SDL_RenderFillRect(g_state.renderer, &bar);

    fraction = (float)p_ptr->chp / (float)p_ptr->mhp;
    if (fraction < 0.0f)
        fraction = 0.0f;
    if (fraction > 1.0f)
        fraction = 1.0f;

    fill = bar;
    fill.x += 1.0f;
    fill.y += 1.0f;
    fill.w = (bar.w - 2.0f) * fraction;
    fill.h -= 2.0f;
    if (fill.w > 0.0f && fill.h > 0.0f) {
        if (fill.w < 1.0f)
            fill.w = 1.0f;
        SDL_SetRenderDrawColor(g_state.renderer, fill_color.r, fill_color.g,
            fill_color.b, 255);
        SDL_RenderFillRect(g_state.renderer, &fill);
    }

    SDL_SetRenderDrawColor(g_state.renderer, frame_color.r, frame_color.g,
        frame_color.b, 255);
    SDL_RenderRect(g_state.renderer, &bar);
    return true;
}

static int sdl_render_left_panel_monster_health_bar(term_win* scr,
    int source_row, int col, int end_col, int out_col, int dest_row,
    float content_x, float content_y, int cell_w, int cell_h,
    SDL_Texture* font_atlas, int atlas_cell_w, int atlas_cell_h)
{
    byte level;
    byte fill_attr = TERM_L_GREEN;
    bool confused = false;
    bool stunned = false;
    int bar_end;
    SDL_FRect bar;

    if (!styled_monster_health_bars || !scr || !scr->health
        || !scr->health[source_row])
    {
        return col;
    }

    level = scr->health[source_row][col];
    if (level == 0)
        return col;

    bar_end = col + 1;
    while (bar_end < end_col
        && scr->health[source_row][bar_end] == level)
    {
        bar_end++;
    }

    for (int c = col; c < bar_end; c++)
    {
        char ch = scr->c[source_row][c];

        if (ch != '-' && ch != ' ')
        {
            fill_attr = sdl_left_panel_pane_render_attr_for_cell(c,
                source_row, scr->a[source_row][c]);
        }
        if (ch == 'c')
            confused = true;
        else if (ch == 's')
            stunned = true;
    }

    bar = (SDL_FRect){
        .x = content_x + (float)out_col * (float)cell_w
            + MAX(1.0f, (float)cell_w * 0.12f),
        .y = content_y + (float)dest_row * (float)cell_h
            + MAX(1.0f, (float)cell_h * 0.24f),
        .w = (float)((bar_end - col) * cell_w)
            - 2.0f * MAX(1.0f, (float)cell_w * 0.12f),
        .h = (float)cell_h
            - 2.0f * MAX(1.0f, (float)cell_h * 0.24f),
    };
    sdl_render_health_bar_rect(&bar, level, fill_attr);

    if (confused || stunned)
    {
        char status[3];
        int len = 0;
        int status_col;
        SDL_Color text_col = sdl_color_from_attr(TERM_WHITE);

        if (confused)
            status[len++] = 'c';
        if (stunned)
            status[len++] = 's';
        status[len] = '\0';
        status_col = out_col + MAX(0, ((bar_end - col) - len) / 2);
        sdl_render_mono_text_scaled(font_atlas, atlas_cell_w, atlas_cell_h,
            (float)cell_w, (float)cell_h, content_x, content_y, status_col,
            dest_row, len, status, text_col);
    }

    return bar_end;
}

void sdl_render_left_panel_source_row_cells(const sdl_view* view,
    const term* source_term, term_win* scr, int source_row, int source_col,
    int width, int dest_col, int dest_row, float content_x, float content_y,
    int cell_w, int cell_h, SDL_Texture* font_atlas, int atlas_cell_w, int atlas_cell_h,
    TTF_Font* mono_font)
{
    const term* t;
    int col;
    int end_col;

    if (!view || !scr || !font_atlas || cell_w <= 0 || cell_h <= 0)
        return;
    if (source_row < 0 || source_col < 0 || width <= 0)
        return;

    t = source_term ? source_term : &view->t;
    if (source_row >= t->hgt)
        return;
    if (!scr->a || !scr->c || !scr->a[source_row] || !scr->c[source_row])
        return;

    end_col = source_col + width;
    if (end_col > t->wid)
        end_col = t->wid;
    if (end_col > LEFT_PANEL_CONTENT_WID)
        end_col = LEFT_PANEL_CONTENT_WID;
    if (end_col <= source_col)
        return;

    sdl_left_panel_debug_log_source_row(t, scr, source_row, source_col,
        width, end_col, dest_col, dest_row, content_x, cell_w, cell_h);

    if (sdl_render_left_panel_player_health_bar(source_row, source_col,
            end_col, dest_col, dest_row, content_x, content_y, cell_w,
            cell_h))
    {
        return;
    }

    col = source_col;
    while (col < end_col) {
        int out_col = dest_col + (col - source_col);
        byte a = scr->a[source_row][col];
        char c = scr->c[source_row][col];
        byte ta = (scr->ta && scr->ta[source_row])
            ? scr->ta[source_row][col]
            : 0;
        char tc = (scr->tc && scr->tc[source_row])
            ? scr->tc[source_row][col]
            : 0;

        if (scr->health && scr->health[source_row]
            && scr->health[source_row][col] != 0
            && styled_monster_health_bars)
        {
            col = sdl_render_left_panel_monster_health_bar(scr, source_row,
                col, end_col, out_col, dest_row, content_x, content_y,
                cell_w, cell_h, font_atlas, atlas_cell_w, atlas_cell_h);
            continue;
        }

        if ((a == 255) && ((byte)c == 0xFF)) {
            col++;
            continue;
        }

        if (g_state.use_tiles && g_state.tileset && term_row_cell_is_tile(
                scr->a[source_row], scr->c[source_row], t->wid, col)) {
            int tile_cols = use_bigtile ? 2 : 1;
            if (col + tile_cols > end_col)
                tile_cols = end_col - col;
            if (tile_cols < 1)
                tile_cols = 1;

            SDL_FRect dst = {
                content_x + (float)(out_col * cell_w),
                content_y + (float)(dest_row * cell_h),
                (float)(tile_cols * cell_w),
                (float)cell_h,
            };

            sdl_draw_map_tile_layers_at(-1, -1, a, c, ta, tc, &dst);
            col += tile_cols;
        } else {
            char buf[LEFT_PANEL_CONTENT_WID + 1];
            int start = col;
            int start_out = out_col;
            int len = 0;
            SDL_Color text_col;

            a = sdl_left_panel_pane_render_attr_for_cell(col, source_row, a);
            text_col = sdl_color_from_attr(sdl_ui_text_fg_attr(a));

            while (col < end_col && len < LEFT_PANEL_CONTENT_WID) {
                byte run_a = scr->a[source_row][col];
                char run_c = scr->c[source_row][col];

                if ((run_a == 255) && ((byte)run_c == 0xFF))
                    break;
                if (g_state.use_tiles && g_state.tileset && term_row_cell_is_tile(
                        scr->a[source_row], scr->c[source_row], t->wid, col))
                    break;
                run_a = sdl_left_panel_pane_render_attr_for_cell(col,
                    source_row, run_a);
                if (run_a != a)
                    break;

                buf[len++] = run_c ? run_c : ' ';
                col++;
            }
            buf[len] = '\0';
            if (len <= 0) {
                if (col == start)
                    col++;
                continue;
            }

            if (a >= TERM_UI_SELECTED) {
                SDL_Color bg = sdl_color_from_attr(sdl_ui_text_bg_attr(a));
                SDL_FRect bg_rect = {
                    content_x + (float)(start_out * cell_w),
                    content_y + (float)(dest_row * cell_h),
                    (float)(len * cell_w),
                    (float)cell_h,
                };

                SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b,
                    255);
                SDL_RenderFillRect(g_state.renderer, &bg_rect);
            }

            if (mono_font && utf8_has_non_ascii_n(buf, len)) {
                sdl_render_mono_utf8_text_cells_at(font_atlas, atlas_cell_w,
                    atlas_cell_h, mono_font, (float)cell_w, (float)cell_h,
                    content_x, content_y, start_out, dest_row, len, buf,
                    text_col);
            } else {
                sdl_render_mono_text_scaled(font_atlas, atlas_cell_w,
                    atlas_cell_h, (float)cell_w, (float)cell_h, content_x,
                    content_y, start_out, dest_row, len, buf, text_col);
            }
        }
    }
}

void sdl_left_panel_debug_log_frame(const sdl_view* view,
    const sdl_left_panel_metrics* metrics, const SDL_FRect* dst_left,
    int visual_cols, int visual_rows, int source_h, int visual_w,
    int canvas_w)
{
    static bool have_last = false;
    static int last_view_cell_w;
    static int last_view_cell_h;
    static int last_cols;
    static int last_rows;
    static int last_visual_cols;
    static int last_visual_rows;
    static int last_source_h;
    static int last_visual_w;
    static int last_canvas_w;
    static int last_cell_w;
    static int last_cell_h;
    static int last_content_cols;
    static int last_content_w;
    static int last_separator_w;
    static int last_total_w;
    static int last_panel_rows;
    static int last_panel_render_h;
    static int last_top_padding_h;
    static int last_bottom_padding_h;
    static int last_corner_h;
    static int last_dst_x;
    static int last_dst_y;
    static int last_dst_w;
    static int last_dst_h;
    static int last_collapsed;
    int dst_x;
    int dst_y;
    int dst_w;
    int dst_h;
    bool changed;

    if (!view || !metrics || !dst_left)
        return;

    dst_x = (int)(dst_left->x + 0.5f);
    dst_y = (int)(dst_left->y + 0.5f);
    dst_w = (int)(dst_left->w + 0.5f);
    dst_h = (int)(dst_left->h + 0.5f);

    changed = !have_last
        || last_view_cell_w != view->cell_w
        || last_view_cell_h != view->cell_h
        || last_cols != view->cols
        || last_rows != view->rows
        || last_visual_cols != visual_cols
        || last_visual_rows != visual_rows
        || last_source_h != source_h
        || last_visual_w != visual_w
        || last_canvas_w != canvas_w
        || last_cell_w != metrics->cell_w
        || last_cell_h != metrics->cell_h
        || last_content_cols != metrics->content_cols
        || last_content_w != metrics->content_w
        || last_separator_w != metrics->separator_w
        || last_total_w != metrics->total_w
        || last_panel_rows != metrics->panel_rows
        || last_panel_render_h != metrics->panel_render_h
        || last_top_padding_h != metrics->top_padding_h
        || last_bottom_padding_h != metrics->bottom_padding_h
        || last_corner_h != metrics->corner_h
        || last_dst_x != dst_x
        || last_dst_y != dst_y
        || last_dst_w != dst_w
        || last_dst_h != dst_h
        || last_collapsed != (metrics->collapsed ? 1 : 0);

    if (!changed)
        return;

    have_last = true;
    last_view_cell_w = view->cell_w;
    last_view_cell_h = view->cell_h;
    last_cols = view->cols;
    last_rows = view->rows;
    last_visual_cols = visual_cols;
    last_visual_rows = visual_rows;
    last_source_h = source_h;
    last_visual_w = visual_w;
    last_canvas_w = canvas_w;
    last_cell_w = metrics->cell_w;
    last_cell_h = metrics->cell_h;
    last_content_cols = metrics->content_cols;
    last_content_w = metrics->content_w;
    last_separator_w = metrics->separator_w;
    last_total_w = metrics->total_w;
    last_panel_rows = metrics->panel_rows;
    last_panel_render_h = metrics->panel_render_h;
    last_top_padding_h = metrics->top_padding_h;
    last_bottom_padding_h = metrics->bottom_padding_h;
    last_corner_h = metrics->corner_h;
    last_dst_x = dst_x;
    last_dst_y = dst_y;
    last_dst_w = dst_w;
    last_dst_h = dst_h;
    last_collapsed = metrics->collapsed ? 1 : 0;
    log_trace("left-panel frame: collapsed=%d compact_row=%d "
        "term=%dx%d visual=%dx%d main_cell=%dx%d pane_cell=%dx%d "
        "source_h=%d visual_w=%d canvas_w=%d content_cols=%d content_w=%d "
        "separator_w=%d total_w=%d panel_rows=%d panel_h=%d "
        "padding_h=%d/%d "
        "corner_h=%d dst=(%d,%d %dx%d) use_tiles=%d use_bigtile=%d",
        metrics->collapsed ? 1 : 0, metrics->compact_row ? 1 : 0,
        view->cols, view->rows, visual_cols, visual_rows, view->cell_w,
        view->cell_h, metrics->cell_w, metrics->cell_h, source_h,
        visual_w, canvas_w, metrics->content_cols, metrics->content_w,
        metrics->separator_w, metrics->total_w, metrics->panel_rows,
        metrics->panel_render_h, metrics->top_padding_h,
        metrics->bottom_padding_h,
        metrics->corner_h,
        dst_x, dst_y, dst_w, dst_h, g_state.use_tiles ? 1 : 0,
        use_bigtile ? 1 : 0);
}

static int sdl_left_panel_source_rows_for_render(
    const sdl_view* view, const sdl_left_panel_metrics* metrics)
{
    int source_rows = sdl_left_panel_pane_rows_for_view(view);

    if (!metrics)
        return source_rows;

    if (source_rows < metrics->panel_rows)
        source_rows = metrics->panel_rows;

    if (metrics->collapsed) {
        for (int i = 0; i < metrics->compact_segment_count; i++) {
            int row_count = metrics->compact_source_rows[i] + 1;

            if (source_rows < row_count)
                source_rows = row_count;
        }
    }

    return source_rows;
}

static void sdl_combat_overlay_render_jewelry_preset_row(int panel_cols,
    int dest_row, const SDL_Rect* content, int cell_w, int cell_h,
    SDL_Texture* font_atlas, int atlas_cell_w, int atlas_cell_h,
    TTF_Font* mono_font);

static bool sdl_render_left_panel_pane_from_cells_with_metrics(
    const sdl_view* view, const SDL_FRect* dst_left,
    const sdl_left_panel_metrics* prepared_metrics)
{
    term_win* scr;
    const char* font_path;
    SDL_Texture* old_target;
    SDL_Texture* font_atlas;
    TTF_Font* mono_font;
    SDL_Rect old_clip;
    bool had_clip;
    bool font_cached = false;
    bool font_exact = false;
    sdl_left_panel_metrics metrics;
    int canvas_w;
    int canvas_h;
    int atlas_cell_w;
    int atlas_cell_h;
    float content_x;
    float content_y;
    SDL_FRect canvas_src;
    const term* source_term;
    int source_rows;
    Uint64 source_hash = 0;

    if (!view || !dst_left || dst_left->w <= 0.0f || dst_left->h <= 0.0f)
        return false;
    if (!view->term_ready || view->cell_w <= 0 || view->cell_h <= 0)
        return false;
    if (prepared_metrics)
        metrics = *prepared_metrics;
    else if (!sdl_left_panel_metrics_for_view(view, &metrics))
        return false;
    if (metrics.content_w <= 0 || metrics.total_w <= 0
        || metrics.corner_h <= 0
        || metrics.cell_w <= 0 || metrics.cell_h <= 0)
    {
        return false;
    }
    content_x = (float)sdl_left_panel_content_x_for_metrics(&metrics);
    content_y = (float)metrics.top_padding_h;

    canvas_w = metrics.total_w;
    canvas_h = metrics.corner_h;
    if (!sdl_left_panel_ensure_canvas(canvas_w, canvas_h))
        return false;

    source_rows = sdl_left_panel_source_rows_for_render(view, &metrics);
    source_term = sdl_left_panel_source_term_for_view(view, source_rows);
    if (!source_term)
        return false;
    scr = source_term->scr;
    source_hash = sdl_left_panel_source_hash(source_term, &metrics,
        source_rows);

    canvas_src = (SDL_FRect){
        .x = 0.0f,
        .y = 0.0f,
        .w = (float)canvas_w,
        .h = (float)canvas_h,
    };
    if (g_left_panel_render_cache.valid
        && g_left_panel_render_cache.content_hash == source_hash
        && g_left_panel_render_cache.content_w == canvas_w
        && g_left_panel_render_cache.content_h == canvas_h)
    {
        SDL_RenderTexture(g_state.renderer, g_left_panel_canvas, &canvas_src,
            dst_left);
        return true;
    }

    atlas_cell_w = metrics.cell_w;
    atlas_cell_h = metrics.cell_h;
    if (atlas_cell_w < 1) atlas_cell_w = 1;
    if (atlas_cell_h < 1) atlas_cell_h = 1;

    font_path = config.monospace_font[0] != '\0'
        ? config.monospace_font
        : "lib/xtra/font/VictorMono-Medium.ttf";
    font_atlas = sdl_acquire_mono_font_atlas_cells_ex(font_path,
        atlas_cell_w, atlas_cell_h, &font_cached, &atlas_cell_w,
        &atlas_cell_h, &font_exact, true);
    if (!font_atlas) {
        return false;
    }
    if (!font_exact)
        sdl_queue_mono_font_atlas_prewarm_cells(font_path, metrics.cell_w,
            metrics.cell_h);
    mono_font = sdl_acquire_mono_font_cells(font_path, atlas_cell_w,
        atlas_cell_h);

    old_target = SDL_GetRenderTarget(g_state.renderer);
    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);

    SDL_SetRenderTarget(g_state.renderer, g_left_panel_canvas);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    {
        SDL_Color bg = sdl_left_panel_background_color();
        SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b, bg.a);
    }
    SDL_RenderClear(g_state.renderer);

    if (metrics.collapsed) {
        for (int i = 0; i < metrics.compact_segment_count; i++) {
            int source_row = metrics.compact_source_rows[i];
            int output_col = metrics.compact_output_cols[i];
            int output_row = metrics.compact_output_rows[i];

            if (source_row == PANE_COMBAT_OVERLAY_JEWELRY_PRESET_ROW) {
                SDL_Rect content = {
                    .x = (int)content_x + output_col * metrics.cell_w,
                    .y = (int)content_y,
                };
                sdl_combat_overlay_render_jewelry_preset_row(
                    metrics.compact_widths[i], output_row, &content,
                    metrics.cell_w, metrics.cell_h, font_atlas,
                    atlas_cell_w, atlas_cell_h, mono_font);
                continue;
            }

            if (metrics.compact_row
                && (config.bigger_font || source_row == ROW_LIGHT)) {
                sdl_left_panel_compact_light_span span;

                if (config.bigger_font
                    ? sdl_left_panel_compact_row_span_for_term(source_term,
                        scr, source_row, &span)
                    : sdl_left_panel_compact_light_span_for_term(source_term,
                        scr, &span))
                {
                    sdl_render_left_panel_source_row_cells(view, source_term,
                        scr, source_row, 0, span.icon_cols, output_col,
                        output_row, content_x, content_y, metrics.cell_w,
                        metrics.cell_h, font_atlas, atlas_cell_w,
                        atlas_cell_h, mono_font);
                    sdl_render_left_panel_source_row_cells(view, source_term,
                        scr, source_row, span.text_start, span.text_width,
                        output_col + span.packed_width - span.text_width,
                        output_row,
                        content_x, content_y, metrics.cell_w, metrics.cell_h,
                        font_atlas, atlas_cell_w, atlas_cell_h, mono_font);
                    continue;
                }
            }

            sdl_render_left_panel_source_row_cells(view, source_term, scr,
                source_row, 0, metrics.compact_widths[i], output_col,
                output_row, content_x, content_y, metrics.cell_w,
                metrics.cell_h,
                font_atlas, atlas_cell_w, atlas_cell_h, mono_font);
        }
    } else {
        int output_row = 0;

        for (int source_row = 0; source_row < metrics.panel_rows; source_row++) {
            if (sdl_left_panel_source_row_hidden(source_row))
                continue;
            if (output_row * metrics.cell_h >= metrics.panel_render_h)
                break;
            sdl_render_left_panel_source_row_cells(view, source_term, scr,
                source_row, 0, metrics.content_cols, 0, output_row, content_x,
                content_y, metrics.cell_w,
                metrics.cell_h, font_atlas, atlas_cell_w, atlas_cell_h,
                mono_font);
            output_row++;
        }
    }
    g_left_panel_debug_dump_rows = false;

    SDL_SetRenderTarget(g_state.renderer, old_target);
    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
    SDL_RenderTexture(g_state.renderer, g_left_panel_canvas, &canvas_src,
        dst_left);
    if (!font_cached)
        SDL_DestroyTexture(font_atlas);
    g_left_panel_render_cache.valid = true;
    g_left_panel_render_cache.content_hash = source_hash;
    g_left_panel_render_cache.content_w = canvas_w;
    g_left_panel_render_cache.content_h = canvas_h;

    return true;
}

bool sdl_render_left_panel_pane_from_cells(const sdl_view* view,
    const SDL_FRect* dst_left)
{
    return sdl_render_left_panel_pane_from_cells_with_metrics(view, dst_left,
        NULL);
}

static void sdl_combat_overlay_render_jewelry_preset_row(int panel_cols,
    int dest_row, const SDL_Rect* content, int cell_w, int cell_h,
    SDL_Texture* font_atlas, int atlas_cell_w, int atlas_cell_h,
    TTF_Font* mono_font)
{
    char full_label[JEWELRY_PRESET_NAME_MAX + 16];
    const object_type* ring;
    int preset = sdl_combat_overlay_jewelry_preset_label(full_label,
        sizeof(full_label));
    int icon_cols;
    int text_cols;

    /* Presets exist, but none matches the currently equipped jewelry. */
    if (preset < 0 || panel_cols <= 0 || !content)
        return;

    ring = jewelry_preset_object(preset, JEWELRY_PRESET_SLOT_LEFT);
    icon_cols = ring && ring->k_idx ? MIN(2, panel_cols) : 0;
    if (icon_cols > 0) {
        byte attr = object_attr(ring);
        char icon = object_char(ring);
        SDL_FRect dst = {
            .x = (float)content->x,
            .y = (float)content->y + (float)(dest_row * cell_h),
            .w = (float)(icon_cols * cell_w),
            .h = (float)cell_h,
        };

        if (sdl_left_panel_cell_is_tile(attr, icon))
            sdl_draw_map_tile_layers_at(-1, -1, attr, icon, 0, 0, &dst);
        else
            sdl_render_mono_text_scaled(font_atlas, atlas_cell_w,
                atlas_cell_h, (float)cell_w, (float)cell_h,
                (float)content->x, (float)content->y, 0, dest_row, 1, &icon,
                sdl_color_from_attr(sdl_ui_text_fg_attr(attr)));
    }

    text_cols = panel_cols - icon_cols;
    if (text_cols <= 0)
        return;
    /* Both the generated label and a player's custom name can be UTF-8.
     * Reserve cells for the ring, then draw only complete glyphs that fit. */
    int bytes = 0;
    while (full_label[bytes]) {
        int len = utf8_sequence_len(full_label + bytes);
        if (len <= 0) break;
        int cells = utf8_display_width_n(full_label + bytes, len);
        if (cells > text_cols) break;
        text_cols -= cells;
        bytes += len;
    }
    sdl_render_mono_utf8_text_cells_at(font_atlas, atlas_cell_w,
        atlas_cell_h, mono_font, (float)cell_w, (float)cell_h,
        (float)content->x, (float)content->y, icon_cols, dest_row, bytes,
        full_label, sdl_color_from_attr(TERM_L_GREEN));
}

void sdl_combat_overlay_pane_render(void)
{
    const sdl_view* view = &g_views[PANE_MAIN];
    SDL_Rect pane;
    SDL_Rect content;
    SDL_FRect pane_rect;
    const char* font_path;
    SDL_Texture* font_atlas;
    TTF_Font* mono_font;
    term_win* scr;
    const term* source_term;
    SDL_Rect old_clip;
    bool had_clip;
    bool font_cached = false;
    bool font_exact = false;
    int cell_h;
    int cell_w;
    int atlas_cell_w;
    int atlas_cell_h;
    int panel_cols;
    int panel_rows;
    int row_count;
    int start_row;
    int source_rows;

    if (!sdl_combat_overlay_pane_current_rect(&pane))
        return;
    if (!sdl_combat_overlay_pane_content_rect(&content))
        return;
    if (!view->term_ready || view->cell_w <= 0 || view->cell_h <= 0)
        return;

    cell_h = sdl_effective_pane_cell_height_for_type(PANE_COMBAT);
    if (cell_h < 1)
        cell_h = 1;
    cell_w = cell_h / 2;
    if (cell_w < 1)
        cell_w = 1;

    panel_cols = content.w / cell_w;
    panel_rows = content.h / cell_h;
    if (panel_cols > PANE_COMBAT_OVERLAY_COLS)
        panel_cols = PANE_COMBAT_OVERLAY_COLS;
    if (panel_cols <= 0 || panel_rows <= 0)
        return;

    row_count = sdl_combat_overlay_visible_row_count(panel_rows);
    start_row = 0;
    if (row_count <= 0 || start_row >= panel_rows)
        return;

    atlas_cell_w = cell_w;
    atlas_cell_h = cell_h;
    font_path = config.monospace_font[0] != '\0'
        ? config.monospace_font
        : "lib/xtra/font/VictorMono-Medium.ttf";
    font_atlas = sdl_acquire_mono_font_atlas_cells_ex(font_path,
        atlas_cell_w, atlas_cell_h, &font_cached, &atlas_cell_w,
        &atlas_cell_h, &font_exact, true);
    if (!font_atlas)
        return;
    if (!font_exact)
        sdl_queue_mono_font_atlas_prewarm_cells(font_path, cell_w, cell_h);
    mono_font = sdl_acquire_mono_font_cells(font_path, atlas_cell_w,
        atlas_cell_h);

    /* Share the retained status source with the left pane. */
    source_rows = ROW_QUIVER + 1;
    source_term = sdl_left_panel_source_term_for_view(view, source_rows);
    if (!source_term) {
        if (!font_cached)
            SDL_DestroyTexture(font_atlas);
        return;
    }
    scr = source_term->scr;

    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);
    SDL_SetRenderClipRect(g_state.renderer, &pane);

    pane_rect = (SDL_FRect){
        .x = (float)pane.x,
        .y = (float)pane.y,
        .w = (float)pane.w,
        .h = (float)pane.h,
    };
    {
        SDL_Color bg = sdl_left_panel_background_color();

        SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b, bg.a);
        SDL_RenderFillRect(g_state.renderer, &pane_rect);
    }

    for (int i = 0; i < row_count; i++) {
        int source_row = -1;
        int dest_row = start_row + i;

        if (dest_row >= panel_rows)
            break;
        if (!sdl_combat_overlay_visible_source_row_at_index(i, panel_rows,
                &source_row))
        {
            continue;
        }

        if (source_row == PANE_COMBAT_OVERLAY_JEWELRY_PRESET_ROW) {
            sdl_combat_overlay_render_jewelry_preset_row(panel_cols, dest_row,
                &content, cell_w, cell_h, font_atlas, atlas_cell_w,
                atlas_cell_h, mono_font);
            continue;
        }

        sdl_render_left_panel_source_row_cells(view, source_term, scr,
            source_row, 0, panel_cols, 0, dest_row, (float)content.x,
            (float)content.y, cell_w, cell_h, font_atlas, atlas_cell_w,
            atlas_cell_h, mono_font);
    }

    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
    if (!font_cached)
        SDL_DestroyTexture(font_atlas);
}

static bool sdl_render_main_view_with_left_panel_metrics(const sdl_view* view,
    const sdl_left_panel_metrics* prepared_metrics)
{
    bool render_styled_left_panel = sdl_left_panel_pane_presentation_active();
    bool skip_terminal_left_panel =
        g_description_overlay.active && g_description_overlay.interactive
        && sdl_left_panel_pane_layout_enabled();
    int visual_cols;
    int visual_rows;
    int source_h;
    int visual_w;
    int canvas_w;
    sdl_left_panel_metrics metrics;
    SDL_FRect src_map;
    SDL_FRect src_left;
    SDL_FRect dst_map;
    SDL_FRect dst_left;
    float grid_x;
    float grid_y;

    if (!render_styled_left_panel && !skip_terminal_left_panel)
        return false;
    if (!view || !view->canvas || !view->term_ready)
        return false;
    if (view->cell_w <= 0 || view->cell_h <= 0)
        return false;
    if (prepared_metrics)
        metrics = *prepared_metrics;
    else if (!sdl_left_panel_metrics_for_view(view, &metrics))
        return false;

    visual_cols = sdl_main_view_visual_cols(view);
    visual_rows = sdl_main_view_visual_rows(view);
    source_h = visual_rows * view->cell_h;
    visual_w = visual_cols * view->cell_w;
    canvas_w = view->cols * view->cell_w;
    if (visual_w < metrics.total_w + (config.bigger_font ? 0 : 1)
        || visual_rows <= 0
        || metrics.corner_h <= 0)
    {
        return false;
    }
    if (canvas_w <= COL_MAP * view->cell_w)
        return false;

    grid_x = (float)(view->rect.x + view->margin_x);
    grid_y = (float)(view->rect.y + view->margin_y);
    if (render_styled_left_panel)
    {
        if (!sdl_left_panel_pane_rect_for_metrics(view, &metrics, &dst_left))
            return false;
        sdl_left_panel_debug_log_frame(view, &metrics, &dst_left, visual_cols,
            visual_rows, source_h, visual_w, canvas_w);
    }

    src_map = (SDL_FRect){
        .x = (float)(COL_MAP * view->cell_w),
        .y = 0.0f,
        .w = (float)visual_w,
        .h = (float)source_h,
    };
    if (src_map.x + src_map.w > (float)canvas_w)
        src_map.w = (float)canvas_w - src_map.x;
    if (src_map.w <= 0.0f || src_map.h <= 0.0f)
        return false;

    dst_map = (SDL_FRect){
        .x = grid_x,
        .y = grid_y,
        .w = src_map.w,
        .h = src_map.h,
    };
    SDL_RenderTexture(g_state.renderer, view->canvas, &src_map, &dst_map);

    if (!render_styled_left_panel)
        return true;

    src_left = (SDL_FRect){
        .x = 0.0f,
        .y = 0.0f,
        .w = (float)(COL_MAP * view->cell_w),
        .h = (float)MIN(source_h, metrics.corner_h),
    };

    if (!sdl_left_panel_pane_runtime_active()
        || !sdl_render_left_panel_pane_from_cells_with_metrics(view, &dst_left,
            &metrics))
    {
        SDL_Color bg = sdl_left_panel_background_color();
        SDL_FRect src_content = src_left;
        SDL_FRect dst_content = dst_left;

        if (g_description_overlay.active && g_description_overlay.interactive)
            return true;

        SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b, bg.a);
        SDL_RenderFillRect(g_state.renderer, &dst_left);

        dst_content.x +=
            (float)sdl_left_panel_content_x_for_metrics(&metrics);
        dst_content.y += (float)metrics.top_padding_h;
        dst_content.w = (float)metrics.content_w;
        dst_content.h = (float)metrics.panel_render_h;
        if (!metrics.collapsed) {
            float source_top = (float)(ROW_NAME * view->cell_h);

            src_content.y += source_top;
            src_content.h -= source_top;
        }
        if (dst_content.y + dst_content.h > dst_left.y + dst_left.h)
            dst_content.h = (dst_left.y + dst_left.h) - dst_content.y;
        if (src_content.h > dst_content.h)
            src_content.h = dst_content.h;
        if (dst_content.w > 0.0f && dst_content.h > 0.0f
            && src_content.w > 0.0f && src_content.h > 0.0f)
        {
            SDL_RenderTexture(g_state.renderer, view->canvas, &src_content,
                &dst_content);
        }
    }

    return true;
}

bool sdl_render_main_view_with_left_panel(const sdl_view* view)
{
    return sdl_render_main_view_with_left_panel_metrics(view, NULL);
}

bool sdl_saved_screen_cell_changed(const term_win* scr,
    const term_win* mem, int x, int y)
{
    if (!scr || !mem || x < 0 || y < 0)
        return false;
    if (!scr->a || !scr->c || !mem->a || !mem->c)
        return false;
    if (!scr->a[y] || !scr->c[y] || !mem->a[y] || !mem->c[y])
        return false;

    if (scr->a[y][x] != mem->a[y][x])
        return true;
    if (scr->c[y][x] != mem->c[y][x])
        return true;
    if (scr->ta && mem->ta && scr->ta[y] && mem->ta[y]
        && scr->ta[y][x] != mem->ta[y][x])
    {
        return true;
    }
    if (scr->tc && mem->tc && scr->tc[y] && mem->tc[y]
        && scr->tc[y][x] != mem->tc[y][x])
    {
        return true;
    }
    if (scr->story && mem->story && scr->story[y] && mem->story[y]
        && scr->story[y][x] != mem->story[y][x])
    {
        return true;
    }
    if (scr->health && mem->health && scr->health[y] && mem->health[y]
        && scr->health[y][x] != mem->health[y][x])
    {
        return true;
    }

    return false;
}

void sdl_redraw_saved_screen_overlay_cells(const sdl_view* view,
    const SDL_FRect* clip_rect)
{
    const term* t;
    term_win* scr;
    term_win* mem;
    int cols;
    int rows;
    int visual_cols;
    int visual_rows;
    float grid_x;
    float grid_y;
    bool had_clip;
    SDL_Rect old_clip;
    SDL_Rect clip;

    if (!view || !clip_rect || !view->canvas)
        return;
    if (view->cell_w <= 0 || view->cell_h <= 0)
        return;

    t = &view->t;
    scr = t->scr;
    mem = t->mem;
    if (!scr || !mem)
        return;

    visual_cols = sdl_main_view_visual_cols(view);
    visual_rows = sdl_main_view_visual_rows(view);
    cols = MIN(COL_MAP, visual_cols);
    rows = MIN(t->hgt, visual_rows);
    if (cols <= 0 || rows <= 0)
        return;

    grid_x = (float)(view->rect.x + view->margin_x);
    grid_y = (float)(view->rect.y + view->margin_y);

    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);
    clip = (SDL_Rect){
        .x = (int)clip_rect->x,
        .y = (int)clip_rect->y,
        .w = (int)(clip_rect->w + 0.5f),
        .h = (int)(clip_rect->h + 0.5f),
    };
    SDL_SetRenderClipRect(g_state.renderer, &clip);

    for (int y = 0; y < rows; y++)
    {
        int x = 0;

        while (x < cols)
        {
            int start;
            int len;
            SDL_FRect src;
            SDL_FRect dst;

            while (x < cols && !sdl_saved_screen_cell_changed(scr, mem, x, y))
                x++;
            if (x >= cols)
                break;

            start = x;
            while (x < cols && sdl_saved_screen_cell_changed(scr, mem, x, y))
                x++;
            len = x - start;

            src = (SDL_FRect){
                .x = (float)(start * view->cell_w),
                .y = (float)(y * view->cell_h),
                .w = (float)(len * view->cell_w),
                .h = (float)view->cell_h,
            };
            dst = (SDL_FRect){
                .x = grid_x + src.x,
                .y = grid_y + src.y,
                .w = src.w,
                .h = src.h,
            };
            SDL_RenderTexture(g_state.renderer, view->canvas, &src, &dst);
        }
    }

    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
}

bool sdl_render_saved_screen_left_panel_backdrop(const sdl_view* view)
{
    sdl_left_panel_metrics metrics;
    SDL_FRect pane_rect;
    SDL_FRect left_rect;
    SDL_FRect map_src;
    int visual_cols;
    int visual_rows;
    int visual_w;
    int visual_h;
    int canvas_w;
    float grid_x;
    float grid_y;

    if (!sdl_saved_screen_left_panel_pane_active())
        return false;
    if (!sdl_left_panel_pane_layout_enabled())
        return false;
    if (!view || !view->canvas || !view->term_ready)
        return false;
    if (!view->t.mem || !view->t.scr)
        return false;
    if (view->cell_w <= 0 || view->cell_h <= 0)
        return false;
    if (!sdl_left_panel_metrics_for_view(view, &metrics))
        return false;

    visual_cols = sdl_main_view_visual_cols(view);
    visual_rows = sdl_main_view_visual_rows(view);
    visual_w = visual_cols * view->cell_w;
    visual_h = visual_rows * view->cell_h;
    canvas_w = view->cols * view->cell_w;
    if (visual_w <= 0 || visual_h <= 0 || canvas_w <= 0)
        return false;

    grid_x = (float)(view->rect.x + view->margin_x);
    grid_y = (float)(view->rect.y + view->margin_y);
    left_rect = (SDL_FRect){
        .x = grid_x,
        .y = grid_y,
        .w = (float)MIN(COL_MAP * view->cell_w, visual_w),
        .h = (float)visual_h,
    };
    if (left_rect.w <= 0.0f || left_rect.h <= 0.0f)
        return false;

    map_src = (SDL_FRect){
        .x = (float)(COL_MAP * view->cell_w),
        .y = 0.0f,
        .w = left_rect.w,
        .h = left_rect.h,
    };
    if (map_src.x + map_src.w > (float)canvas_w)
        map_src.w = (float)canvas_w - map_src.x;

    if (map_src.w > 0.0f && map_src.h > 0.0f)
    {
        SDL_FRect map_dst = left_rect;

        map_dst.w = map_src.w;
        SDL_RenderTexture(g_state.renderer, view->canvas, &map_src, &map_dst);
    }
    else
    {
        SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
        SDL_RenderFillRect(g_state.renderer, &left_rect);
    }

    if (sdl_left_panel_pane_rect_for_metrics(view, &metrics, &pane_rect))
    {
        if (pane_rect.x < left_rect.x)
            pane_rect.x = left_rect.x;
        if (pane_rect.y < left_rect.y)
            pane_rect.y = left_rect.y;
        if (pane_rect.x + pane_rect.w > left_rect.x + left_rect.w)
            pane_rect.w = left_rect.x + left_rect.w - pane_rect.x;
        if (pane_rect.y + pane_rect.h > left_rect.y + left_rect.h)
            pane_rect.h = left_rect.y + left_rect.h - pane_rect.y;
        if (pane_rect.w > 0.0f && pane_rect.h > 0.0f)
            (void)sdl_render_left_panel_pane_from_cells(view, &pane_rect);
    }

    sdl_redraw_saved_screen_overlay_cells(view, &left_rect);
    return true;
}

static void sdl_render_terminal_scroll_indicators(void)
{
    for (int index = 0; index < ui_scroll_area_count(); index++)
    {
        int left, right, top, bottom, offset, maximum;
        SDL_FRect viewport;
        if (!ui_scroll_area_get_indicator(index, &left, &right, &top,
                &bottom, &offset, &maximum))
            continue;
        right = MIN(right, g_views[PANE_MAIN].cols - 1);
        bottom = MIN(bottom, g_views[PANE_MAIN].rows - 1);
        if (sdl_main_cell_rect(left, top, right - left + 1,
                bottom - top + 1, &viewport))
            sdl_ui_render_scroll_indicator(viewport, offset, maximum,
                bottom - top + 1);
    }
}

static void sdl_render_menu_with_font(enum sdl_menu_font menu,
    void (*render)(void))
{
    int previous = sdl_menu_font_set_render_context(menu);
    render();
    sdl_menu_font_set_render_context(previous);
}

static bool sdl_render_current_window_contents(void)
{
    bool show_supporting_panes;
    bool hide_main_menu_supporting_panes;
    bool hide_main_menu_overlays;
    bool layout_matches;
    SDL_Rect layout_screen;
    SDL_Rect side_map_rect;
    bool side_map_visible;
    bool have_left_panel_metrics = false;
    sdl_left_panel_metrics left_panel_metrics;
    SDL_FRect left_panel_rect;
    int visible_views = 0;

    g_sdl_present_generation++;
    if (g_sdl_present_generation == 0)
        g_sdl_present_generation = 1;

    if (g_suppress_layout_refresh_present)
        return false;

    if (sdl_pause_text_screen_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_NARRATIVE, sdl_pause_text_screen_render);
        return true;
    }

    if (sdl_tale_screen_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_NARRATIVE, sdl_tale_screen_render);
        return true;
    }

    if (sdl_poetry_screen_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_NARRATIVE, sdl_poetry_screen_render);
        return true;
    }

    if (sdl_halls_screen_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_SCORES, sdl_halls_screen_render);
        return true;
    }

    if (sdl_hint_quest_menu_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_QUESTS, sdl_hint_quest_menu_render);
        return true;
    }

    if (sdl_welcome_screen_active()) {
        sdl_render_menu_with_font(SDL_MENU_FONT_MAIN, sdl_welcome_screen_render);
        /* The yes/no confirm is modal and must stay visible above any
         * full-screen surface (see sdl_yes_no_prompt_handle_modal_event). */
        sdl_touch_pane_render_yes_no_prompt();
        /* Save recovery can open a shared question overlay while the startup
         * loading surface is still active.  Keep that modal above Loading
         * rather than returning with it hidden behind the welcome screen. */
        sdl_question_menu_render();
        return true;
    }

    if (sdl_character_sheet_screen_active()) {
        sdl_render_menu_with_font(sdl_character_sheet_menu_font(), sdl_character_sheet_screen_render);
        sdl_touch_pane_render_yes_no_prompt();
        /* In-menu value pickers (ui_question_ask_overlay) draw on top of the
         * settings/character-sheet screen without repainting it, so render the
         * question overlay here too; otherwise the early return below skips it
         * and the picker is hidden behind the menu it was opened from. */
        sdl_question_menu_render();
        return true;
    }

    show_supporting_panes = sdl_should_show_supporting_panes();
    hide_main_menu_supporting_panes =
        sdl_main_menu_overlay_hides_supporting_panes();
    hide_main_menu_overlays = g_main_menu_overlay_active;
    layout_matches = sdl_layout_matches_supporting_pane_visibility();
    if (!layout_matches)
        return false;
    if (hide_main_menu_supporting_panes)
        show_supporting_panes = false;

    SDL_SetRenderTarget(g_state.renderer, NULL);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderClear(g_state.renderer);
    layout_screen = sdl_get_layout_screen_rect();
    if ((sdl_left_panel_pane_presentation_active()
            || (g_description_overlay.active
                && g_description_overlay.interactive
                && sdl_left_panel_pane_layout_enabled()))
        && sdl_left_panel_metrics_for_view(&g_views[PANE_MAIN],
            &left_panel_metrics))
    {
        have_left_panel_metrics = true;
    }
    if (sdl_left_panel_pane_presentation_active()
        && have_left_panel_metrics
        && sdl_left_panel_pane_rect_for_metrics(&g_views[PANE_MAIN],
            &left_panel_metrics, &left_panel_rect))
    {
        g_pane_rects[PANE_LEFT_PANEL] = (SDL_Rect){
            .x = (int)left_panel_rect.x,
            .y = (int)left_panel_rect.y,
            .w = (int)left_panel_rect.w,
            .h = (int)left_panel_rect.h,
        };
    } else {
        g_pane_rects[PANE_LEFT_PANEL] = (SDL_Rect){ 0 };
    }
    sdl_apply_top_right_overlay_offset();
    side_map_visible = !hide_main_menu_overlays
        && !hide_main_menu_supporting_panes
        && sdl_side_map_pane_current_rect(&side_map_rect);

    for (int i = 0; i < MAX_TERM_DATA; i++) {
        if (!g_views[i].canvas)
            continue;
        if (!show_supporting_panes && i != PANE_MAIN && i != PANE_TOUCH)
            continue;
        visible_views++;
    }
    if (show_supporting_panes && sdl_left_panel_pane_presentation_active()
        && sdl_rect_has_area(&g_pane_rects[PANE_LEFT_PANEL]))
    {
        visible_views++;
    }
    if (side_map_visible)
        visible_views++;

    for (int i = 0; i < MAX_TERM_DATA; i++) {
        sdl_view* view = &g_views[i];
        float dst_w;
        float dst_h;
        int visual_cols;
        int visual_rows;

        if (!view->canvas)
            continue;
        if (view->cols <= 0 || view->rows <= 0 || view->cell_w <= 0 || view->cell_h <= 0)
            continue;
        if (!show_supporting_panes && i != PANE_MAIN)
            continue;
        if (hide_main_menu_overlays && i == PANE_ROLLS
            && sdl_view_is_overlay_log_pane(view))
        {
            continue;
        }
        /* Hide the message log(s) while an interactive item description popup is
         * open, so it doesn't show through/around the popup. */
        if (g_description_overlay.active && g_description_overlay.interactive
            && (i == PANE_LOG
                || (i == PANE_ROLLS && sdl_view_is_overlay_log_pane(view))))
        {
            continue;
        }
        if (i == PANE_MAIN && show_supporting_panes
            && sdl_render_main_view_with_left_panel_metrics(view,
                have_left_panel_metrics ? &left_panel_metrics : NULL))
            continue;

        visual_cols = (i == PANE_MAIN)
            ? sdl_main_view_visual_cols(view)
            : view->cols;
        visual_rows = (i == PANE_MAIN)
            ? sdl_main_view_visual_rows(view)
            : view->rows;
        dst_w = (float)(visual_cols * view->cell_w);
        dst_h = (float)(visual_rows * view->cell_h);
        if (dst_w <= 0.0f || dst_h <= 0.0f)
            continue;

        /*
         * The overlay log only shows a narrow right-hand band; blit just that
         * sub-rectangle so the transparent left margin reveals the map behind
         * it instead of the pane's translucent background.  Keep a few pixels
         * of panel before the text so it does not touch the left border.
         */
        float src_x = 0.0f;
        float blit_off = 0.0f;
        bool overlay_log = (i == PANE_ROLLS
            && sdl_view_is_overlay_log_pane(view));

        if (overlay_log)
        {
            int pad = view->cell_w / 8;

            if (pad < 2)
                pad = 2;
            blit_off = (float)(sdl_overlay_log_left_margin(view->cols)
                * view->cell_w - pad);
            if (blit_off < 0.0f)
                blit_off = 0.0f;
            src_x = blit_off;
        }

        float band_x = (float)(view->rect.x + view->margin_x) + blit_off;
        float band_w = dst_w - blit_off;
        float src_y = 0.0f;
        float src_h = (float)(visual_rows * view->cell_h);
        float dst_y = (float)(view->rect.y + view->margin_y);
        float blit_h = dst_h;

        if (overlay_log)
        {
            /* Bottom-anchor the content above its single panel-backed bottom
             * margin.  The pane allocation reserves no matching top margin,
             * so the first configured row begins at the top of the band. */
            int bottom_margin = config.bigger_font ? 0
                : pane_log_overlay_vertical_margin_px(view->cell_h);
            float band_top = (float)view->rect.y;
            float band_bottom = (float)(view->rect.y + view->rect.h);

            dst_y = band_bottom - (float)bottom_margin - src_h;
            blit_h = src_h;
            if (dst_y < band_top)
            {
                float clip = band_top - dst_y;

                src_y += clip;
                src_h -= clip;
                blit_h -= clip;
                dst_y = band_top;
            }

            SDL_Color bg = sdl_color_from_attr(TERM_DARK);

            bg.a = sdl_view_background_alpha(view);
            SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b, bg.a);

            if (dst_y > band_top)
                SDL_RenderFillRect(g_state.renderer, &(SDL_FRect){
                    .x = band_x, .y = band_top,
                    .w = band_w, .h = dst_y - band_top });

            float content_bottom = dst_y + blit_h;

            if (content_bottom < band_bottom)
                SDL_RenderFillRect(g_state.renderer, &(SDL_FRect){
                    .x = band_x, .y = content_bottom,
                    .w = band_w, .h = band_bottom - content_bottom });
        }

        SDL_RenderTexture(g_state.renderer, view->canvas, &(SDL_FRect){
            .x = src_x,
            .y = src_y,
            .w = (float)(visual_cols * view->cell_w) - blit_off,
            .h = src_h,
        }, &(SDL_FRect){
            .x = band_x,
            .y = dst_y,
            .w = band_w,
            .h = blit_h,
        });

        if (i == PANE_MAIN)
        {
            bool sheet_visible = !hide_main_menu_overlays &&
                sdl_render_smithing_sheet(view, visual_cols, visual_rows);
            if (!hide_main_menu_overlays)
                sdl_render_smithing_artwork(view, visual_cols, visual_rows);
            if (!sheet_visible)
                (void)sdl_render_saved_screen_left_panel_backdrop(view);
            if (!hide_main_menu_overlays)
                sdl_render_menu_grid_text(view, sheet_visible && config.smithing_story_font);
        }
    }

    if (!hide_main_menu_overlays)
        sdl_render_terminal_scroll_indicators();

    if (!hide_main_menu_overlays) {
        sdl_side_map_pane_render();
        sdl_pointer_aim_render();
        sdl_pointer_attack_render();
        sdl_mouse_path_render();
        sdl_combat_overlay_pane_render();
        sdl_status_pane_render();
        sdl_status_depth_pane_render();
        sdl_depth_menu_pane_render();
        if (!sdl_question_menu_context_hint_active()
            || !sdl_object_tooltip_uses_screen_rect())
            sdl_object_tooltip_render();
        sdl_player_exchange_render();
        sdl_player_action_menu_render();
        sdl_touch_round_render();
    }

    if (visible_views > 1) {
        for (int i = 0; i < MAX_TERM_DATA; i++) {
            sdl_view* view = &g_views[i];
            bool overlay_log;

            if (!view->canvas)
                continue;
            if (!show_supporting_panes && i != PANE_MAIN && i != PANE_TOUCH)
                continue;
            if (hide_main_menu_overlays && i == PANE_ROLLS
                && sdl_view_is_overlay_log_pane(view))
            {
                continue;
            }

            if (i == PANE_TOUCH)
                continue;
            /* Mirror the blit loop: keep the log's border hidden too while an
             * interactive item description popup is open. */
            if (g_description_overlay.active && g_description_overlay.interactive
                && (i == PANE_LOG
                    || (i == PANE_ROLLS && sdl_view_is_overlay_log_pane(view))))
            {
                continue;
            }

            overlay_log = i == PANE_ROLLS
                && sdl_view_is_overlay_log_pane(view);
            if (overlay_log && !get_sdl_show_overlay_log_border())
                continue;

            if (overlay_log || config.show_pane_borders)
                SDL_SetRenderDrawColor(g_state.renderer,
                    255, 255, 255, 128);
            else
                SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);

            /* Draw only internal leading edges.  This keeps separators
             * between panes without painting a frame around the window. */
            SDL_Rect edge_rect = view->rect;
            bool draw_left =
                (layout_screen.w > 0 && view->rect.x > layout_screen.x);
            bool draw_bottom = false;

            /* The overlay log only paints a narrow right-hand band, so inset
             * its border to where that band (and the messages) begin, and close
             * it off with a bottom edge. */
            if (overlay_log)
            {
                int pad = view->cell_w / 8;
                int inset;

                if (pad < 2)
                    pad = 2;
                inset = view->margin_x
                    + sdl_overlay_log_left_margin(view->cols) * view->cell_w
                    - pad;

                if (inset > 0 && inset < view->rect.w)
                {
                    edge_rect.x += inset;
                    edge_rect.w -= inset;
                    draw_left = true;
                }
                draw_bottom = true;
            }

            sdl_draw_pane_edges(&edge_rect,
                draw_left,
                (layout_screen.h > 0 && view->rect.y > layout_screen.y),
                false,
                draw_bottom);
        }

        if (side_map_visible) {
            if (config.show_pane_borders)
                SDL_SetRenderDrawColor(g_state.renderer,
                    255, 255, 255, 128);
            else
                SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
            sdl_draw_pane_edges(&side_map_rect,
                (layout_screen.w > 0 && side_map_rect.x > layout_screen.x),
                (layout_screen.h > 0 && side_map_rect.y > layout_screen.y),
                false,
                false);
        }

    }

    sdl_touch_pane_render();
    if (!hide_main_menu_overlays)
        sdl_touch_zone_render_markers();
    if (!hide_main_menu_overlays)
        sdl_popup_notification_render();
    sdl_touch_hidden_indicator_render();
    /* The Main Menu is the topmost gameplay pane.  Draw it after pane borders
     * and touch controls so neither can obscure its panel or labels. */
    sdl_render_menu_with_font(SDL_MENU_FONT_MAIN, sdl_main_menu_pane_render);
    sdl_touch_pane_render_reset_prompt();
    sdl_render_menu_with_font(SDL_MENU_FONT_LOG_OPTIONS, sdl_log_pane_menu_render);
    sdl_render_menu_with_font(SDL_MENU_FONT_PANE_OPTIONS, sdl_side_pane_menu_render);
    sdl_render_menu_with_font(SDL_MENU_FONT_LOOK, sdl_unified_look_sidebar_render);
    sdl_render_menu_with_font(SDL_MENU_FONT_LOOK, sdl_unified_look_prompt_render);
    sdl_render_menu_with_font(SDL_MENU_FONT_SONGS, sdl_song_menu_render);
    if (!hide_main_menu_overlays)
        sdl_description_overlay_render();
    /* Drawn after the description popup (and its dimming backdrop) so the thumb
     * buttons stay on top and visible while a description is open. */
    if (!hide_main_menu_overlays)
        sdl_touch_thumb_render();
    /* Banner hit testing yields to Quick Touch, so its text must stay below
     * those buttons as well as below modal questions. */
    if (!hide_main_menu_overlays)
        sdl_narrative_banner_render();
    if (!g_touch_tutorial_suppress_runtime_top_panel)
        sdl_touch_top_panel_render();
    /* Question/roll popups are opaque foreground panels.  Keep them above
     * Quick Touch so contextual controls cannot obscure their contents, but
     * keep them out of the native main menu just like other gameplay overlays. */
    if (!hide_main_menu_overlays)
        sdl_question_menu_render();
    if (!hide_main_menu_overlays
        && sdl_question_menu_context_hint_active()
        && sdl_object_tooltip_uses_screen_rect())
        sdl_object_tooltip_render();
    sdl_touch_exit_button_render();

    if (!hide_main_menu_overlays)
        sdl_gamepad_context_focus_render();

    /* Confirmations own input even when gameplay shortcuts remain visible.
     * Keep their buttons above those shortcuts and every gameplay overlay. */
    sdl_touch_pane_render_yes_no_prompt();

    return true;
}

static void sdl_render_command_prompt_row(void)
{
    sdl_view* view = sdl_view_from_term(Term);
    SDL_FRect source;
    SDL_FRect destination;
    SDL_BlendMode old_blend_mode = SDL_BLENDMODE_NONE;

    if (!screen_command_prompt_active() || !view || !view->canvas
        || view->cols <= 0 || view->cell_w <= 0 || view->cell_h <= 0)
        return;

    source = (SDL_FRect){0, 0,
        (float)(view->cols * view->cell_w), (float)view->cell_h};
    destination = (SDL_FRect){
        (float)(view->rect.x + view->margin_x),
        (float)(view->rect.y + view->margin_y), source.w, source.h};
    SDL_SetRenderTarget(g_state.renderer, NULL);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
    SDL_GetRenderDrawBlendMode(g_state.renderer, &old_blend_mode);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(g_state.renderer, &destination);
    SDL_RenderTexture(g_state.renderer, view->canvas, &source, &destination);
    SDL_SetRenderDrawBlendMode(g_state.renderer, old_blend_mode);
}

bool sdl_render_current_window_frame(void)
{
    /* Dismiss gameplay banners before drawing the tutorial's background so
     * even its first frame leaves the highlighted map square visible. */
    sdl_gameplay_tutorial_sync();
    if (!sdl_render_current_window_contents())
        return false;

    /* The legacy command editor writes row zero in the terminal canvas.
     * Repaint that row above the native HUD, including native-screen paths,
     * without changing pane visibility, terminal size, or the input queue. */
    sdl_render_command_prompt_row();
    sdl_menu_font_button_render();

    /* Tutorials own input before native menus and full-screen views. Draw
     * their controls above every completed frame, including the early-return
     * paths, so a menu lesson cannot block input with an invisible card. */
    if (!sdl_controller_keyboard_active())
        sdl_gameplay_tutorial_render();
    sdl_controller_keyboard_render();
    return true;
}

/* When set, the renderer keeps showing the last presented frame.  Used while
 * the program is quitting after the Halls of Mandos score screen so the
 * restored dungeon view is never flashed on screen just before the window
 * closes. */
bool g_sdl_present_suppressed = false;
static int g_sdl_present_batch_depth = 0;

void sdl_set_present_suppressed(bool suppressed)
{
    g_sdl_present_suppressed = suppressed;
}

void sdl_present_batch_begin(void)
{
    g_sdl_present_batch_depth++;
}

void sdl_present_batch_end_deferred(void)
{
    if (g_sdl_present_batch_depth > 0)
        --g_sdl_present_batch_depth;
}

void sdl_present_batch_end(void)
{
    sdl_view* view;

    if (g_sdl_present_batch_depth <= 0)
        return;

    sdl_present_batch_end_deferred();
    if (g_sdl_present_batch_depth > 0)
        return;

    view = sdl_view_from_term(Term);
    if (!view)
        view = &g_views[PANE_MAIN];
    sdl_present_if_needed(view);
}

void sdl_present_if_needed(sdl_view* d)
{
    if (g_sdl_present_suppressed)
    {
        sil_popup_trace_stage("presentation-suppressed");
        return;
    }

    if (g_sdl_present_batch_depth > 0)
    {
        sil_popup_trace_stage("presentation-batched");
        return;
    }

    sdl_narrative_banner_update(SDL_GetTicksNS());
    if (!g_state.need_present)
        return;

    /* Renderers for animated UI may request the following frame.  Consume the
     * current request before rendering so that request is not cleared after
     * the page-curl/notification render has re-armed it. */
    g_state.need_present = false;
    sil_popup_trace_frame_begin();
    Uint64 popup_compose_started = sil_popup_trace_phase_begin();
    sil_perf_stamp compose = sil_perf_begin();
    if (!sdl_render_current_window_frame()) {
        sil_perf_end("render.compose", compose);
        g_state.need_present = true;
        sil_popup_trace_stage("frame-composition-unavailable");
        return;
    }
    sil_perf_end("render.compose", compose);
    sil_popup_trace_phase_end("frame-compose", popup_compose_started);
    sil_popup_trace_stage("frame-compose-complete");
    bool presented;
    SIL_PERF_PHASE("render.present", presented = SDL_RenderPresent(g_state.renderer));
    if (presented)
        sil_popup_trace_presented();
    else
        sil_popup_trace_stage("presentation-failed");
    SIL_PERF_PHASE("render.restore", sdl_restore_render_target(d));
}
