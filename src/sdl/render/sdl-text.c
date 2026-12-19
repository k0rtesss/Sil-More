#include "angband.h"
#include "support/utf8.h"
#include "ui/status/status-internal.h"
#include "ui/ui-language.h"
#include "sdl/main-sdl-private.h"

/* Measure the original paragraph, never an already clipped copy of a word.
 * The first glyph must make progress even in a very narrow column. */
int sdl_story_line_bytes(TTF_Font* font, cptr text, int len, int width, int byte_limit)
{
    int limit = utf8_safe_prefix_len(text, MIN(len, byte_limit));
    if (limit <= 0) return 0;
    size_t fit = limit;
    if (font && width > 0 && !TTF_MeasureString(font, text, limit, width, NULL, &fit))
        return 0;
    int take = fit ? (int)fit : utf8_sequence_len_n(text, limit);
    if (take < len && text[take] != ' ' && text[take] != '\t') {
        int space = take;
        while (space && text[space - 1] != ' ' && text[space - 1] != '\t')
            --space;
        take = utf8_wrap_boundary(text, len, take, space);
    }
    return take;
}

/* The viewport and scroll values may use pixels, rows or entries.  Keep the
 * rail visible at either end so it also advertises that dragging is possible. */
bool sdl_ui_scroll_indicator_layout(SDL_FRect viewport, float offset,
    float maximum, float visible, SDL_FRect* track, SDL_FRect* thumb)
{
    float dp = sdl_ui_density_scale();
    float width = MAX(3.0f, 3.0f * dp);
    float thumb_h;

    if (track) *track = (SDL_FRect){ 0 };
    if (thumb) *thumb = (SDL_FRect){ 0 };
    if (maximum <= 0 || visible <= 0 || viewport.w < width
        || viewport.h <= 0)
        return false;

    SDL_FRect rail = { viewport.x + viewport.w - width, viewport.y,
        width, viewport.h };
    thumb_h = MIN(viewport.h, MAX(18.0f * dp,
        viewport.h * visible / (visible + maximum)));
    SDL_FRect grip = { rail.x, rail.y + (rail.h - thumb_h)
        * MAX(0.0f, MIN(offset, maximum)) / maximum, width, thumb_h };
    if (track) *track = rail;
    if (thumb) *thumb = grip;
    return true;
}

void sdl_ui_render_scroll_indicator(SDL_FRect viewport, float offset,
    float maximum, float visible)
{
    SDL_FRect track, thumb;
    SDL_BlendMode blend;
    Uint8 r, g, b, a;

    if (!g_state.renderer || !sdl_ui_scroll_indicator_layout(viewport,
            offset, maximum, visible, &track, &thumb))
        return;
    SDL_GetRenderDrawColor(g_state.renderer, &r, &g, &b, &a);
    SDL_GetRenderDrawBlendMode(g_state.renderer, &blend);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, 120, 130, 145, 100);
    SDL_RenderFillRect(g_state.renderer, &track);
    SDL_SetRenderDrawColor(g_state.renderer, 150, 190, 235, 235);
    SDL_RenderFillRect(g_state.renderer, &thumb);
    SDL_SetRenderDrawColor(g_state.renderer, r, g, b, a);
    SDL_SetRenderDrawBlendMode(g_state.renderer, blend);
}

/* Stable proportional UI labels used to be rasterized and uploaded on every
 * present.  Cache white glyph textures and tint them at draw time instead. */
enum {
    SDL_UI_TEXT_CACHE_MAX = 256,
    SDL_UI_TEXT_CACHE_PIXEL_BUDGET = 8 * 1024 * 1024,
    SDL_TEXT_SINGLE_LINE = -1,
    SDL_TEXT_WIDE_GLYPH = -2,
};
static const SDL_Color white_ink = {255, 255, 255, 255};

typedef struct sdl_ui_text_cache_entry {
    bool valid;
    TTF_Font* font;
    SDL_Renderer* renderer;
    int wrap_width;
    TTF_HorizontalAlignment wrap_alignment;
    SDL_Color ink;
    char* text;
    SDL_Texture* texture;
    int width;
    int height;
    int glyph_margin;
    Uint64 last_used;
} sdl_ui_text_cache_entry;

static sdl_ui_text_cache_entry g_ui_text_cache[SDL_UI_TEXT_CACHE_MAX];
static Uint64 g_ui_text_cache_clock;
static size_t g_ui_text_cache_pixels;

/* Adjacent log refreshes share messages and roll tokens. Cache the exact
 * SDL_ttf advance and UTF-8 fit offset, including for a partial line. */
typedef struct {
    TTF_Font* font;
    Uint32 generation;
    int max_width;
    size_t length;
    int width;
    size_t fit;
    char text[512];
} log_measurement;

static log_measurement log_measurements[128];

static bool sdl_measure_log_text(TTF_Font* font, const char* text, size_t len,
    int max_width, int* width, size_t* fit)
{
    if (!len || len > sizeof(log_measurements[0].text))
        return TTF_MeasureString(font, text, len, max_width, width, fit);

    Uint32 hash = SDL_murmur3_32(text, len, (Uint32)max_width);
    log_measurement* entry = &log_measurements[hash % N_ELEMENTS(log_measurements)];
    Uint32 generation = TTF_GetFontGeneration(font);
    if (entry->font != font || entry->generation != generation
        || entry->length != len || entry->max_width != max_width
        || memcmp(entry->text, text, len) != 0) {
        int measured_width;
        size_t measured_fit;
        if (!TTF_MeasureString(font, text, len, max_width,
                &measured_width, &measured_fit))
            return false;
        entry->font = font;
        entry->generation = generation;
        entry->length = len;
        entry->max_width = max_width;
        entry->width = measured_width;
        entry->fit = measured_fit;
        memcpy(entry->text, text, len);
    }
    if (width) *width = entry->width;
    if (fit) *fit = entry->fit;
    return true;
}

static void sdl_ui_text_cache_entry_clear(sdl_ui_text_cache_entry* entry)
{
    if (!entry)
        return;
    if (entry->texture)
        SDL_DestroyTexture(entry->texture);
    if (entry->text)
        SDL_free(entry->text);
    SDL_zero(*entry);
}

void sdl_ui_text_cache_clear(void)
{
    SDL_zeroa(log_measurements);
    sdl_hint_quest_context_cache_clear();
    for (int i = 0; i < SDL_UI_TEXT_CACHE_MAX; i++)
        sdl_ui_text_cache_entry_clear(&g_ui_text_cache[i]);
    g_ui_text_cache_pixels = 0;
    g_ui_text_cache_clock = 0;
}

void sdl_ui_text_cache_clear_font(TTF_Font* font)
{
    if (!font)
        return;

    for (size_t i = 0; i < N_ELEMENTS(log_measurements); ++i)
        if (log_measurements[i].font == font)
            log_measurements[i].font = NULL;

    for (int i = 0; i < SDL_UI_TEXT_CACHE_MAX; i++) {
        sdl_ui_text_cache_entry* entry = &g_ui_text_cache[i];
        size_t pixels;

        if (!entry->valid || entry->font != font)
            continue;
        pixels = (size_t)entry->width * (size_t)entry->height;
        if (g_ui_text_cache_pixels >= pixels)
            g_ui_text_cache_pixels -= pixels;
        else
            g_ui_text_cache_pixels = 0;
        sdl_ui_text_cache_entry_clear(entry);
    }
}

static sdl_ui_text_cache_entry* sdl_ui_text_cache_oldest(void)
{
    sdl_ui_text_cache_entry* oldest = NULL;

    for (int i = 0; i < SDL_UI_TEXT_CACHE_MAX; i++) {
        sdl_ui_text_cache_entry* entry = &g_ui_text_cache[i];

        if (!entry->valid)
            return entry;
        if (!oldest || entry->last_used < oldest->last_used)
            oldest = entry;
    }
    return oldest;
}

static sdl_ui_text_cache_entry* sdl_ui_text_cache_oldest_valid(void)
{
    sdl_ui_text_cache_entry* oldest = NULL;

    for (int i = 0; i < SDL_UI_TEXT_CACHE_MAX; i++) {
        sdl_ui_text_cache_entry* entry = &g_ui_text_cache[i];

        if (!entry->valid || entry->last_used == g_ui_text_cache_clock)
            continue;
        if (!oldest || entry->last_used < oldest->last_used)
            oldest = entry;
    }
    return oldest;
}

/* Regional fonts leave room for leading above and below the em square.
 * Terminal rows already supply the line spacing. For one wide character,
 * remove only transparent rows on both sides, keeping the baseline and
 * the glyph's natural aspect ratio. Scan once when caching the texture. */
static int sdl_wide_glyph_margin(const SDL_Surface* surface)
{
    int limit = (surface->h - surface->w - MAX(2, surface->w / 7)) / 2;
    if (limit <= 0 || SDL_MUSTLOCK(surface)) return 0;
    const SDL_PixelFormatDetails* fmt = SDL_GetPixelFormatDetails(surface->format);
    if (!fmt || fmt->bytes_per_pixel != 4 || !fmt->Amask) return 0;
    const Uint8* pixels = surface->pixels;
    for (int y = 0; y < limit; ++y) {
        const Uint32* top = (const Uint32*)(pixels + y * surface->pitch);
        const Uint32* bottom = (const Uint32*)(pixels + (surface->h - y - 1) * surface->pitch);
        for (int x = 0; x < surface->w; ++x)
            if ((top[x] | bottom[x]) & fmt->Amask) return y;
    }
    return limit;
}

static SDL_Texture* sdl_ui_text_texture_internal(TTF_Font* font,
    cptr text_value, int wrap_width, SDL_Color ink, SDL_Color tint,
    int* out_width, int* out_height)
{
    static SDL_GamepadType cached_prompt_type = SDL_GAMEPAD_TYPE_UNKNOWN;
    SDL_GamepadType prompt_type = sdl_gamepad_prompt_type();
    if (cached_prompt_type != prompt_type) {
        sdl_ui_text_cache_clear();
        cached_prompt_type = prompt_type;
    }
    sdl_ui_text_cache_entry* victim;
    SDL_Surface* surface;
    SDL_Texture* texture;
    char* text_copy;
    size_t pixels;
    TTF_HorizontalAlignment wrap_alignment;

    if (out_width)
        *out_width = 0;
    if (out_height)
        *out_height = 0;
    if (!g_state.renderer || !font || !text_value || !text_value[0])
        return NULL;

    /* A negative width uses SDL_ttf's single-line rasterizer. Zero keeps
     * explicit line breaks, and positive widths also enable soft wrapping. */
    wrap_alignment = wrap_width >= 0 ? TTF_GetFontWrapAlignment(font)
        : TTF_HORIZONTAL_ALIGN_LEFT;

    for (int i = 0; i < SDL_UI_TEXT_CACHE_MAX; i++) {
        sdl_ui_text_cache_entry* entry = &g_ui_text_cache[i];

        if (!entry->valid || entry->font != font
            || entry->renderer != g_state.renderer
            || entry->wrap_width != wrap_width
            || entry->wrap_alignment != wrap_alignment
            || SDL_memcmp(&entry->ink, &ink, sizeof(ink)) != 0
            || strcmp(entry->text, text_value) != 0)
        {
            continue;
        }
        entry->last_used = ++g_ui_text_cache_clock;
        SDL_SetTextureColorMod(entry->texture, tint.r, tint.g, tint.b);
        SDL_SetTextureAlphaMod(entry->texture, tint.a);
        if (out_width)
            *out_width = entry->width;
        if (out_height)
            *out_height = entry->height - 2 * entry->glyph_margin;
        return entry->texture;
    }

    /* Zero width preserves forced verse/stanza breaks without soft wrapping. */
    surface = wrap_width >= 0
        ? TTF_RenderText_Blended_Wrapped(font, text_value, 0, ink,
            wrap_width)
        : TTF_RenderText_Blended(font, text_value, 0, ink);
    if (!surface)
        return NULL;
    sdl_controller_glyphs_paint(font, surface, text_value, MAX(0, wrap_width));
    texture = SDL_CreateTextureFromSurface(g_state.renderer, surface);
    if (!texture) {
        SDL_DestroySurface(surface);
        return NULL;
    }
    text_copy = SDL_strdup(text_value);
    if (!text_copy) {
        SDL_DestroyTexture(texture);
        SDL_DestroySurface(surface);
        return NULL;
    }

    pixels = (size_t)surface->w * (size_t)surface->h;
    while (g_ui_text_cache_pixels + pixels
        > SDL_UI_TEXT_CACHE_PIXEL_BUDGET)
    {
        sdl_ui_text_cache_entry* oldest = sdl_ui_text_cache_oldest_valid();
        size_t old_pixels;

        if (!oldest)
            break;
        old_pixels = (size_t)oldest->width * (size_t)oldest->height;
        if (g_ui_text_cache_pixels >= old_pixels)
            g_ui_text_cache_pixels -= old_pixels;
        sdl_ui_text_cache_entry_clear(oldest);
    }

    victim = sdl_ui_text_cache_oldest();
    if (!victim) {
        SDL_free(text_copy);
        SDL_DestroyTexture(texture);
        SDL_DestroySurface(surface);
        return NULL;
    }
    if (victim->valid) {
        size_t old_pixels = (size_t)victim->width * (size_t)victim->height;

        if (g_ui_text_cache_pixels >= old_pixels)
            g_ui_text_cache_pixels -= old_pixels;
        sdl_ui_text_cache_entry_clear(victim);
    }

    victim->valid = true;
    victim->font = font;
    victim->renderer = g_state.renderer;
    victim->wrap_width = wrap_width;
    victim->wrap_alignment = wrap_alignment;
    victim->ink = ink;
    victim->text = text_copy;
    victim->texture = texture;
    victim->width = surface->w;
    victim->height = surface->h;
    victim->glyph_margin = wrap_width == SDL_TEXT_WIDE_GLYPH ? sdl_wide_glyph_margin(surface) : 0;
    victim->last_used = ++g_ui_text_cache_clock;
    g_ui_text_cache_pixels += pixels;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureColorMod(texture, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(texture, tint.a);
    if (out_width)
        *out_width = surface->w;
    if (out_height)
        *out_height = surface->h - 2 * victim->glyph_margin;
    SDL_DestroySurface(surface);
    return texture;
}

SDL_Texture* sdl_ui_text_texture(TTF_Font* font, cptr text_value,
    SDL_Color color, int* out_width, int* out_height)
{
    text_value = ui_render_text(text_value);
    int wrap_width = text_value && strchr(text_value, '\n') ? 0 : SDL_TEXT_SINGLE_LINE;
    return sdl_ui_text_texture_internal(font, text_value, wrap_width,
        white_ink, color, out_width, out_height);
}

SDL_Texture* sdl_ui_wrapped_text_texture(TTF_Font* font, cptr text_value,
    int wrap_width, SDL_Color color, int* out_width, int* out_height)
{
    text_value = ui_render_text(text_value);
    if (wrap_width < 1)
        wrap_width = 1;
    return sdl_ui_text_texture_internal(font, text_value, wrap_width,
        white_ink, color, out_width, out_height);
}

/* Semantic layouts use renderer pixels. Centering can leave a fractional
 * origin even for native-size text; linear filtering then softens the glyphs.
 * Snap the raster only, keeping layout, clipping and pointer hitboxes intact. */
void sdl_ui_render_text_texture(SDL_Texture* texture,
    const SDL_FRect* source, const SDL_FRect* destination)
{
    SDL_FRect crop = { 0 };
    SDL_FRect aligned;

    if (!texture || !destination)
        return;
    if (source)
        crop = *source;
    else if (!SDL_GetTextureSize(texture, &crop.w, &crop.h))
        return;
    aligned = *destination;
    aligned.x = SDL_roundf(aligned.x);
    aligned.y = SDL_roundf(aligned.y);
    crop.x = SDL_roundf(crop.x);
    crop.y = SDL_roundf(crop.y);
    /* A semantic text raster is never stretched. A bounded viewport crops
     * identical source/destination extents, retaining every visible pixel. */
    aligned.w = crop.w = MIN(crop.w, destination->w);
    aligned.h = crop.h = MIN(crop.h, destination->h);
    if (crop.w > 0.0f && crop.h > 0.0f)
        SDL_RenderTexture(g_state.renderer, texture, &crop, &aligned);
}

void sdl_apply_story_font_state(bool active)
{
    log_trace("Story font state apply: active=%s depth=%d term=%p",
              active ? "true" : "false", g_state.story_font_depth, (void*)Term);
    for (int i = 0; i < MAX_TERM_DATA; i++)
    {
        if (g_views[i].term_ready)
        {
            g_views[i].t.story_font_active = active;
        }
    }
    if (Term)
        Term->story_font_active = active;
}

void sdl_apply_story_grid_state(bool grid)
{
    log_trace("Story grid state apply: grid=%s term=%p",
              grid ? "true" : "false", (void*)Term);
    for (int i = 0; i < MAX_TERM_DATA; i++)
    {
        if (g_views[i].term_ready)
        {
            g_views[i].t.story_font_grid = grid;
        }
    }
    if (Term)
        Term->story_font_grid = grid;
}

void sdl_apply_story_slot_state(int slot)
{
    log_trace("Story slot state apply: slot=%d term=%p", slot, (void*)Term);
    for (int i = 0; i < MAX_TERM_DATA; i++)
    {
        if (g_views[i].term_ready)
        {
            g_views[i].t.story_font_slot = slot;
        }
    }
    if (Term)
        Term->story_font_slot = slot;
}

void sdl_story_font_reset_state(void)
{
    g_state.story_font_depth = 0;
    sdl_apply_story_font_state(false);
    g_state.story_font_grid = false;
    sdl_apply_story_grid_state(false);
    g_state.story_font_slot = 0;
    sdl_apply_story_slot_state(0);
    if (Term)
        Term->story_chunk_active = false;
    log_trace("Story font state hard reset");
}

void sdl_render_mono_text(sdl_view* d, int x, int y, int n, const char* s, SDL_Color col)
{
    if (!d || !d->font_atlas || n <= 0)
        return;

    SDL_SetTextureColorMod(d->font_atlas, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(d->font_atlas, 255);

    for (int i = 0; i < n; i++) {
        int marker_length = sdl_controller_glyph_token_length(s+i,n-i);
        if (marker_length > 0) {
            TTF_Font* font = sdl_story_font_for_height_slot(d->cell_h,
                SDL_STORY_FONT_SLOT_MENU);
            if (font) {
                char marker[16];
                memcpy(marker,s+i,(size_t)marker_length);
                marker[marker_length]='\0';
                SDL_Texture* texture=sdl_ui_text_texture(font,marker,col,NULL,NULL);
                if (texture) {
                    SDL_FRect glyph={(x+i)*d->cell_w,y*d->cell_h,
                        marker_length*d->cell_w,d->cell_h};
                    SDL_RenderTexture(g_state.renderer,texture,NULL,&glyph);
                    i+=marker_length-1;
                    continue;
                }
            }
        }
        unsigned char ch = (unsigned char)s[i];
        int atlas_cell_w = (d->font_atlas_cell_w > 0)
            ? d->font_atlas_cell_w : d->cell_w;
        int atlas_cell_h = (d->font_atlas_cell_h > 0)
            ? d->font_atlas_cell_h : d->cell_h;
        SDL_FRect src = {
            (ch & 15) * atlas_cell_w,
            (ch >> 4) * atlas_cell_h,
            atlas_cell_w,
            atlas_cell_h,
        };
        SDL_FRect dst = {
            (x + i) * d->cell_w,
            y * d->cell_h,
            d->cell_w,
            d->cell_h
        };
        if (use_graphics == GRAPHICS_PSEUDO && solid_walls && (ch == '#' || ch == '%')) {
            SDL_SetRenderDrawColor(g_state.renderer, col.r, col.g, col.b, SDL_ALPHA_OPAQUE);
            SDL_RenderFillRect(g_state.renderer, &dst);
        }
        SDL_RenderTexture(g_state.renderer, d->font_atlas, &src, &dst);
    }
}

void sdl_render_mono_utf8_glyph(TTF_Font* font, float cell_w,
    float cell_h, float origin_x, float origin_y, int x, int y,
    int cell_offset, int cell_span, const char* s, int len, SDL_Color col)
{
    char text_buf[8];
    int width, height;

    if (!font || !s || len <= 0 || len >= (int)sizeof(text_buf)
        || cell_w <= 0.0f || cell_h <= 0.0f)
    {
        return;
    }

    if (cell_span < 1)
        cell_span = 1;

    bool regional_help = sdl_terminal_menu_font() == SDL_MENU_FONT_HELP
        && sdl_tutorial_font_slot(SDL_STORY_FONT_SLOT_TUTORIAL)
            != SDL_STORY_FONT_SLOT_TUTORIAL;
    const char* p = s;
    size_t remaining = (size_t)len;
    if (regional_help || !TTF_FontHasGlyph(font, SDL_StepUTF8(&p, &remaining))) {
        TTF_Font* fallback = sdl_story_font_for_height_slot(
            MAX(1, (int)cell_h), SDL_STORY_FONT_SLOT_MENU);
        if (fallback) {
            font = fallback;
            if (sdl_terminal_menu_font() == SDL_MENU_FONT_MESSAGES
                || (Term && (Term == angband_term[PANE_LOG]
                    || Term == angband_term[PANE_ROLLS])))
                sdl_cover_log_glyphs(font, s, (size_t)len);
        }
    }
    memcpy(text_buf, s, (size_t)len);
    text_buf[len] = '\0';

    /* Let SDL_ttf color the glyph so a color font keeps its intrinsic ink. */
    SDL_Texture* texture = sdl_ui_text_texture_internal(font, text_buf,
        cell_span == 2 ? SDL_TEXT_WIDE_GLYPH : SDL_TEXT_SINGLE_LINE,
        col, white_ink, &width, &height);
    if (!texture)
        return;

    float render_h = cell_h;
    float render_w = (float)width * (render_h / (float)height);
    float max_w = (float)cell_span * cell_w;
    if (render_w > max_w) {
        if (origin_x > 0.0f || g_left_panel_debug_dump_rows) {
            log_debug("left-panel utf8 glyph clamp: term_x=%d y=%d "
                "offset=%d span=%d cell=%.1fx%.1f surf=%dx%d "
                "scaled_w=%.1f max_w=%.1f first_byte=0x%02x",
                x, y, cell_offset, cell_span, (double)cell_w,
                (double)cell_h, width, height, (double)render_w,
                (double)max_w, (unsigned int)(unsigned char)s[0]);
        }
        render_h *= max_w / render_w;
        render_w = max_w;
    }
    SDL_FRect dst = {
        origin_x + (float)(x + cell_offset) * cell_w + (max_w - render_w) * 0.5f,
        origin_y + (float)y * cell_h + (cell_h - render_h) * 0.5f,
        render_w, render_h
    };
    SDL_FRect source = { 0, (texture->h - height) * 0.5f, (float)width, (float)height };
    SDL_RenderTexture(g_state.renderer, texture, height < texture->h ? &source : NULL, &dst);
}

void sdl_render_mono_utf8_text_cells_at(SDL_Texture* atlas,
    int atlas_cell_w, int atlas_cell_h, TTF_Font* font, float cell_w,
    float cell_h, float origin_x, float origin_y, int x, int y, int n,
    const char* s, SDL_Color col)
{
    int byte_pos = 0;
    int cell_offset = 0;

    if (!s || n <= 0 || cell_w <= 0.0f || cell_h <= 0.0f)
        return;

    if (atlas)
    {
        SDL_SetTextureColorMod(atlas, col.r, col.g, col.b);
        SDL_SetTextureAlphaMod(atlas, 255);
    }

    while (byte_pos < n && s[byte_pos] && cell_offset < n)
    {
        unsigned char ch = (unsigned char)s[byte_pos];
        int remaining = n - byte_pos;
        int char_len = utf8_sequence_len_n(s + byte_pos, remaining);
        int char_width;

        if (char_len <= 0)
            break;

        if (ch < 0x80 || char_len == 1)
        {
            if (atlas)
            {
                SDL_FRect src = {
                    (float)((ch & 15) * atlas_cell_w),
                    (float)((ch >> 4) * atlas_cell_h),
                    (float)atlas_cell_w,
                    (float)atlas_cell_h,
                };
                SDL_FRect dst = {
                    origin_x + ((float)(x + cell_offset) * cell_w),
                    origin_y + (float)y * cell_h,
                    cell_w,
                    cell_h,
                };

                if (use_graphics == GRAPHICS_PSEUDO && solid_walls
                    && (ch == '#' || ch == '%'))
                {
                    SDL_SetRenderDrawColor(g_state.renderer, col.r, col.g,
                        col.b, SDL_ALPHA_OPAQUE);
                    SDL_RenderFillRect(g_state.renderer, &dst);
                }

                SDL_RenderTexture(g_state.renderer, atlas, &src, &dst);
            }

            byte_pos++;
            cell_offset++;
            continue;
        }

        char_width = utf8_display_width_n(s + byte_pos, char_len);
        if (char_width <= 0)
        {
            int overlay_offset = (cell_offset > 0) ? (cell_offset - 1) : 0;
            sdl_render_mono_utf8_glyph(font, cell_w, cell_h, origin_x,
                origin_y, x, y, overlay_offset, 1, s + byte_pos, char_len,
                col);
        }
        else
        {
            sdl_render_mono_utf8_glyph(font, cell_w, cell_h, origin_x,
                origin_y, x, y, cell_offset, char_width, s + byte_pos,
                char_len, col);
            cell_offset += char_width;
        }

        byte_pos += char_len;
    }
}

void sdl_render_mono_utf8_text_cells(SDL_Texture* atlas,
    int atlas_cell_w, int atlas_cell_h, TTF_Font* font, float cell_w,
    float cell_h, float origin_x, int x, int y, int n, const char* s,
    SDL_Color col)
{
    sdl_render_mono_utf8_text_cells_at(atlas, atlas_cell_w, atlas_cell_h,
        font, cell_w, cell_h, origin_x, 0.0f, x, y, n, s, col);
}

static void sdl_render_texture_with_clip(SDL_Texture* texture,
    const SDL_FRect* dst, const SDL_FRect* clip)
{
    bool apply_clip;
    bool had_clip;
    SDL_Rect old_clip = { 0 };
    SDL_Rect clip_rect;

    if (!texture || !dst)
        return;

    apply_clip = clip && clip->w > 0.0f && clip->h > 0.0f
        && (dst->x < clip->x || dst->y < clip->y
            || dst->x + dst->w > clip->x + clip->w
            || dst->y + dst->h > clip->y + clip->h);
    if (!apply_clip) {
        SDL_RenderTexture(g_state.renderer, texture, NULL, dst);
        return;
    }

    had_clip = SDL_RenderClipEnabled(g_state.renderer);
    if (had_clip)
        SDL_GetRenderClipRect(g_state.renderer, &old_clip);

    clip_rect.x = (int)clip->x;
    clip_rect.y = (int)clip->y;
    clip_rect.w = (int)(clip->w + 0.5f);
    clip_rect.h = (int)(clip->h + 0.5f);
    if (clip_rect.w < 1)
        clip_rect.w = 1;
    if (clip_rect.h < 1)
        clip_rect.h = 1;

    SDL_SetRenderClipRect(g_state.renderer, &clip_rect);
    SDL_RenderTexture(g_state.renderer, texture, NULL, dst);
    SDL_SetRenderClipRect(g_state.renderer, had_clip ? &old_clip : NULL);
}

void sdl_render_story_text_free(sdl_view* d, TTF_Font* font, int x, int y, int n, const char* s,
    SDL_Color col)
{
    if (!d || !font || !s || n <= 0)
        return;

    char text_buf[256];
    int len = (n < 255) ? n : 255;
    len = utf8_safe_prefix_len(s, len);
    if (len <= 0)
        return;
    memcpy(text_buf, s, len);
    text_buf[len] = '\0';

    int width, height;
    SDL_Texture* texture = sdl_ui_text_texture_internal(font, text_buf,
        SDL_TEXT_SINGLE_LINE, white_ink, col, &width, &height);
    if (!texture)
        return;
    float scale = (float)d->cell_h / (float)height;
    SDL_FRect dst = {x * d->cell_w, y * d->cell_h, width * scale, d->cell_h};
    SDL_FRect clip = {dst.x, dst.y, n * d->cell_w, dst.h};
    sdl_render_texture_with_clip(texture, &dst, &clip);
}

/* Draw one terminated run and return the scale used for its raster. */
static float sdl_draw_story_run_px(sdl_view* d, TTF_Font* font, float x_px,
    int y, const char* text, SDL_Color col, float max_w_px)
{
    int texture_w = 0;
    int texture_h = 0;
    SDL_Texture* text_texture = sdl_ui_text_texture(font, text, col,
        &texture_w, &texture_h);
    if (!text_texture)
        return 0.0f;

    float cell_h_f = (float)d->cell_h;
    float texture_h_f = (float)texture_h;
    float scale = (texture_h_f > 0.0f) ? (cell_h_f / texture_h_f) : 1.0f;
    float render_w = (float)texture_w * scale;

    SDL_FRect dst = {
        x_px,
        (float)(y * d->cell_h),
        render_w,
        cell_h_f
    };
    SDL_FRect clip = {
        x_px,
        (float)(y * d->cell_h),
        max_w_px,
        cell_h_f
    };

    sdl_render_texture_with_clip(text_texture, &dst,
        max_w_px > 0.0f ? &clip : NULL);
    return scale;
}

int sdl_render_story_text_free_px(sdl_view* d, TTF_Font* font, float x_px, int y,
    const char* s, int n, SDL_Color col, float max_w_px)
{
    char text[256];
    int len = utf8_safe_prefix_len(s, MIN(n, (int)sizeof(text) - 1));
    if (!d || !font || !len)
        return 0;
    memcpy(text, s, len);
    text[len] = '\0';
    float scale = sdl_draw_story_run_px(d, font, x_px, y, text, col, max_w_px);
    int width;
    if (!scale || !TTF_MeasureString(font, text, len, 0, &width, NULL))
        return 0;
    float advance = width * scale;
    return (int)(max_w_px > 0 ? MIN(advance, max_w_px) : advance);
}

byte sdl_ui_text_fg_attr(byte attr)
{
    return (attr >= TERM_UI_SELECTED) ? TERM_DARK : attr;
}

byte sdl_ui_text_bg_attr(byte attr)
{
    return (attr >= TERM_UI_SELECTED)
        ? (byte)(attr - TERM_UI_SELECTED)
        : TERM_DARK;
}

SDL_Color sdl_color_from_attr(byte attr)
{
    SDL_Color col = {
        angband_color_table[attr][1],
        angband_color_table[attr][2],
        angband_color_table[attr][3],
        255
    };

    return col;
}

/*
 * Draw a continuous health bar into an already laid-out rectangle.  The fill
 * level is stored as 1..255 in terminal metadata so it survives save/restore
 * and can be rendered consistently by panes and overlays.
 */
void sdl_render_health_bar_rect(const SDL_FRect* rect, byte level,
    byte fill_attr)
{
    SDL_Color fill_color;
    SDL_Color track_color;
    SDL_Color frame_color;
    SDL_FRect fill;
    float inner_w;

    if (!rect || rect->w < 2.0f || rect->h < 2.0f || level == 0)
        return;

    fill_color = sdl_color_from_attr(sdl_ui_text_fg_attr(fill_attr));
    track_color = sdl_color_from_attr(TERM_L_DARK);
    frame_color = sdl_color_from_attr(TERM_SLATE);

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_state.renderer, track_color.r, track_color.g,
        track_color.b, 255);
    SDL_RenderFillRect(g_state.renderer, rect);

    fill = *rect;
    fill.x += 1.0f;
    fill.y += 1.0f;
    inner_w = rect->w - 2.0f;
    fill.w = inner_w * ((float)level / 255.0f);
    fill.h -= 2.0f;
    if (fill.w > 0.0f && fill.h > 0.0f)
    {
        if (fill.w < 1.0f)
            fill.w = 1.0f;
        SDL_SetRenderDrawColor(g_state.renderer, fill_color.r, fill_color.g,
            fill_color.b, 255);
        SDL_RenderFillRect(g_state.renderer, &fill);
    }

    SDL_SetRenderDrawColor(g_state.renderer, frame_color.r, frame_color.g,
        frame_color.b, 255);
    SDL_RenderRect(g_state.renderer, rect);
}

void sdl_fill_cell_span_with_attr(sdl_view* d, int x, int y, int n,
    byte attr)
{
    if (!d || n <= 0)
        return;

    SDL_Color bg = sdl_color_from_attr(sdl_ui_text_bg_attr(attr));
    SDL_FRect clear_rect = {
        x * (float)d->cell_w,
        y * (float)d->cell_h,
        n * (float)d->cell_w,
        (float)d->cell_h
    };

    bg.a = (attr >= TERM_UI_SELECTED) ? 255 : sdl_view_background_alpha(d);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(g_state.renderer, bg.r, bg.g, bg.b, bg.a);
    SDL_RenderFillRect(g_state.renderer, &clear_rect);
    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);
}

/*
 * Word-wrap a message to the overlay log's visible band, measured in pixels
 * with the proportional secondary story font (so it wraps where the text
 * actually reaches the band edge, not by cell count).  Fills out_off/out_len
 * with each segment's byte offset and length and returns the segment count.
 */
int sdl_overlay_log_wrap(const char* msg, int max_segs, int* out_off,
    int* out_len)
{
    sdl_view* d = sdl_view_from_term(Term);
    TTF_Font* font = d ? sdl_story_font_for_view_slot(d,
        STORY_FONT_SLOT_SECONDARY) : NULL;
    int len = msg ? (int)strlen(msg) : 0;
    int wid = Term ? Term->wid : 0;
    int margin;
    float band_px;
    int n = 0;
    int pos = 0;

    if (len <= 0 || max_segs <= 0 || !out_off || !out_len || !d)
        return 0;

    margin = (d && sdl_view_is_overlay_log_pane(d))
        ? sdl_overlay_log_left_margin(wid) : 0;
    band_px = (float)(wid - margin) * (float)d->cell_w
        - SDL_OVERLAY_LOG_TEXT_RIGHT_PAD(d) - SDL_OVERLAY_LOG_TEXT_LEFT_PAD(d);

    if (!font || band_px <= 0.0f)
        return 0; /* The caller can still wrap by terminal cells. */

    sdl_cover_log_glyphs(font, msg, (size_t)len);
    int font_h = TTF_GetFontHeight(font);
    int max_width = MAX(1, (int)(band_px * (font_h > 0 ? font_h : d->cell_h)
        / (float)d->cell_h));
    while (pos < len && n < max_segs)
    {
        int remain = len - pos;
        int limit = utf8_safe_prefix_len(msg + pos, MIN(remain, PANE_LOG_ROW_BYTES - 1));
        size_t fit = 0;
        /* SDL_ttf returns the byte offset of the first cluster that does
         * not fit. Shape each line once instead of shaping every prefix. */
        if (limit > 0 && !sdl_measure_log_text(font, msg + pos, limit,
                max_width, NULL, &fit))
            fit = limit;
        int take = fit ? (int)fit : utf8_sequence_len_n(msg + pos, remain);

        if (take < remain)
        {
            int space = 0;
            for (int k = take; k > 0; --k) {
                if (msg[pos + k - 1] == ' ') {
                    space = k;
                    break;
                }
            }
            take = utf8_wrap_boundary(msg + pos, remain, take, space);
        }

        out_off[n] = pos;
        out_len[n] = take;
        n++;

        pos += take;
        while (pos < len && msg[pos] == ' ')
            pos++;
    }

    return n;
}

static void sdl_render_overlay_log_message_row_px(sdl_view* d, TTF_Font* font,
    int y, byte attr, cptr text)
{
    const int wid = Term->wid;
    int margin;
    float px;
    float right_edge;
    float max_w;
    SDL_Color col;

    sdl_fill_cell_span_with_attr(d, 0, y, wid, TERM_DARK);

    if (!font || !text || !text[0])
        return;

    margin = sdl_view_is_overlay_log_pane(d)
        ? sdl_overlay_log_left_margin(wid) : 0;
    px = (float)margin * (float)d->cell_w + SDL_OVERLAY_LOG_TEXT_LEFT_PAD(d);
    right_edge = (float)wid * (float)d->cell_w;
    max_w = right_edge - px - SDL_OVERLAY_LOG_TEXT_RIGHT_PAD(d);
    if (max_w <= 0.0f)
        return;

    col = sdl_color_from_attr(sdl_ui_text_fg_attr(attr));
    sdl_cover_log_glyphs(font, text, strlen(text));
    sdl_draw_story_run_px(d, font, px, y, text, col, max_w);
}

/*
 * Render a combat-roll row with proportional pixel layout.
 *
 * The portable layer marks these rows with STORY_FLAG_PIXEL_PACK and stashes
 * the full line as semantic tokens (text runs + tiles) in a side buffer, so the
 * line is never truncated by the panel's cell width.  Here we re-pack those
 * tokens tightly in pixels -- text measured with the secondary story font,
 * tiles drawn inline -- left-aligned to the band so it starts where the
 * messages start.
 */
static void sdl_render_combat_roll_row_px(sdl_view* d, TTF_Font* font,
    int y, const combat_roll_token* toks, int ntok)
{
    const int wid = Term->wid;
    const float cell_w_f = (float)d->cell_w;
    const float cell_h_f = (float)d->cell_h;
    int tile_cols = (use_bigtile && !graphics_are_ascii()) ? 2 : 1;
    float tile_w = (float)tile_cols * cell_w_f;
    int margin;
    float right_edge;
    float px;

    /* Clear the row's whole footprint so re-packed pixels leave no stragglers. */
    sdl_fill_cell_span_with_attr(d, 0, y, wid, TERM_DARK);

    if (!font || ntok <= 0 || !toks)
        return;

    /* Left-align the packed line to the visible band. */
    margin = sdl_view_is_overlay_log_pane(d)
        ? sdl_overlay_log_left_margin(wid) : 0;
    px = (float)margin * cell_w_f + SDL_OVERLAY_LOG_TEXT_LEFT_PAD(d);
    right_edge = (float)wid * cell_w_f;
    int font_h = TTF_GetFontHeight(font);
    float advance_scale = font_h > 0 ? cell_h_f / (float)font_h : 1.0f;

    for (int i = 0; i < ntok && px < right_edge; i++)
    {
        const combat_roll_token* t = &toks[i];

        if (t->is_tile)
        {
            SDL_FRect dst = { px, (float)y * cell_h_f, tile_w, cell_h_f };

            sdl_draw_map_tile_layers_at(-1, -1, t->attr, t->tile_char, 0, 0,
                &dst);
            px += tile_w;
        }
        else
        {
            int len = (int)strlen(t->text);
            SDL_Color col;

            if (len <= 0)
                continue;
            col = sdl_color_from_attr(sdl_ui_text_fg_attr(t->attr));
            sdl_draw_story_run_px(d, font, px, y, t->text, col, right_edge - px);
            int advance = 0;
            if (sdl_measure_log_text(font, t->text, len, 0, &advance, NULL))
                px += advance * advance_scale;
        }
    }
}

/* These rows have a pixel layout independent of the fallback terminal cells.
 * Paint all tokens in one pass, including when their color runs change. */
bool sdl_render_overlay_log_row(int y)
{
    sdl_view* d = &g_views[PANE_ROLLS];
    if (Term != &d->t || !d->canvas || y < 0 || y >= Term->hgt
        || !Term->scr || !Term->scr->story || !Term->scr->story[y])
        return false;

    cptr message = NULL;
    byte attr = TERM_WHITE;
    const combat_roll_token* tokens = NULL;
    int count = pane_log_combat_row_tokens(y, &tokens);
    if (!pane_log_overlay_message_row(y, &message, &attr) && count <= 0)
        return false;

    const byte* flags = Term->scr->story[y];
    for (int x = 0; x < Term->wid; ++x) {
        if (!(flags[x] & STORY_FLAG_PIXEL_PACK))
            continue;
        TTF_Font* font = sdl_story_font_for_view_slot(d, STORY_FONT_SLOT_SECONDARY);
        if (!font || !SDL_SetRenderTarget(g_state.renderer, d->canvas))
            return false;
        SDL_SetRenderClipRect(g_state.renderer, NULL);
        if (message)
            sdl_render_overlay_log_message_row_px(d, font, y, attr, message);
        else
            sdl_render_combat_roll_row_px(d, font, y, tokens, count);
        g_state.need_present = true;
        return true;
    }
    return false;
}

void sdl_render_story_row_packed(sdl_view* d, TTF_Font* font, int y, const byte* story_row,
    const char* row_chars, const byte* row_attr)
{
    if (!d || !font || !Term || !story_row || !row_chars || !row_attr)
        return;

    const int wid = Term->wid;
    const float cell_w_f = (float)d->cell_w;

    /* Direct cell redraws (e.g. restoring a soft cursor) bypass the row hook. */
    if (d == &g_views[PANE_ROLLS] && sdl_render_overlay_log_row(y))
        return;

    int x = 0;
    while (x < wid)
    {
        /* Skip non-text cells (tiles) entirely to avoid clearing/overdrawing them. */
        if (term_row_cell_is_tile(row_attr, row_chars, wid, x))
        {
            x++;
            continue;
        }

        byte flags = story_row[x];
        bool use_story = (flags & STORY_FLAG_USE) != 0;
        bool grid_align = (flags & STORY_FLAG_CELL_ALIGN) != 0;
        bool slot2 = (flags & STORY_FLAG_SLOT2) != 0;
        byte attr = row_attr[x];
        TTF_Font* run_font = slot2
            ? sdl_story_font_for_view_slot(d, STORY_FONT_SLOT_SECONDARY) : font;

        if (!run_font)
            run_font = font;

        int run_start = x;

        if (!use_story)
        {
            while (x < wid)
            {
                if (term_row_cell_is_tile(row_attr, row_chars, wid, x))
                    break;
                byte f = story_row[x];
                if ((f & STORY_FLAG_USE) != 0)
                    break;
                if (row_attr[x] != attr)
                    break;
                x++;
            }

            int run_len = x - run_start;
            SDL_Color col = sdl_color_from_attr(sdl_ui_text_fg_attr(attr));
            sdl_fill_cell_span_with_attr(d, run_start, y, run_len, attr);
            if (utf8_has_non_ascii_n(row_chars + run_start, run_len))
            {
                const char* font_path = config.monospace_font[0] != '\0'
                    ? config.monospace_font
                    : "lib/xtra/font/VictorMono-Medium.ttf";
                TTF_Font* mono_font = sdl_acquire_mono_font_cells(font_path,
                    d->cell_w, d->cell_h);

                if (mono_font)
                    sdl_render_mono_utf8_text_cells(d->font_atlas,
                        (d->font_atlas_cell_w > 0) ? d->font_atlas_cell_w : d->cell_w,
                        (d->font_atlas_cell_h > 0) ? d->font_atlas_cell_h : d->cell_h,
                        mono_font, (float)d->cell_w,
                        (float)d->cell_h, 0.0f, run_start, y, run_len,
                        row_chars + run_start, col);
                else
                    sdl_render_mono_text(d, run_start, y, run_len,
                        row_chars + run_start, col);
            }
            else
                sdl_render_mono_text(d, run_start, y, run_len, row_chars + run_start, col);
            continue;
        }

        if (grid_align)
        {
            while (x < wid)
            {
                if (term_row_cell_is_tile(row_attr, row_chars, wid, x))
                    break;
                byte f = story_row[x];
                if ((f & STORY_FLAG_USE) == 0)
                    break;
                if ((f & STORY_FLAG_CELL_ALIGN) == 0)
                    break;
                if (((f & STORY_FLAG_SLOT2) != 0) != slot2)
                    break;
                if (row_attr[x] != attr)
                    break;
                x++;
            }

            int run_len = x - run_start;
            SDL_Color col = sdl_color_from_attr(sdl_ui_text_fg_attr(attr));
            sdl_fill_cell_span_with_attr(d, run_start, y, run_len, attr);
            sdl_render_story_text_grid(d, run_font, run_start, y, run_len, row_chars + run_start, col);
            continue;
        }

        /* Free story region: pack segments by measured pixel width (including spaces). */
        while (x < wid)
        {
            if (term_row_cell_is_tile(row_attr, row_chars, wid, x))
                break;
            byte f = story_row[x];
            if ((f & STORY_FLAG_USE) == 0)
                break;
            if ((f & STORY_FLAG_CELL_ALIGN) != 0)
                break;
            if (((f & STORY_FLAG_SLOT2) != 0) != slot2)
                break;
            x++;
        }

        int region_start = run_start;
        int region_end = x;
        if (region_end <= region_start)
            continue;

        int bg = region_start;
        while (bg < region_end)
        {
            byte bg_attr = row_attr[bg];
            int bg_end = bg + 1;

            while (bg_end < region_end && row_attr[bg_end] == bg_attr)
                bg_end++;

            sdl_fill_cell_span_with_attr(d, bg, y, bg_end - bg, bg_attr);
            bg = bg_end;
        }

        float px_cursor = region_start * cell_w_f;
        float px_end = region_end * cell_w_f;

        int seg = region_start;
        while (seg < region_end)
        {
            if (term_row_cell_is_tile(row_attr, row_chars, wid, seg))
            {
                seg++;
                continue;
            }

            byte seg_attr = row_attr[seg];
            int seg_end = seg + 1;
            while (seg_end < region_end && !term_row_cell_is_tile(row_attr, row_chars, wid, seg_end)
                && row_attr[seg_end] == seg_attr)
            {
                seg_end++;
            }

            int seg_len = seg_end - seg;
            SDL_Color seg_col =
                sdl_color_from_attr(sdl_ui_text_fg_attr(seg_attr));

            float remaining = px_end - px_cursor;
            if (remaining <= 0.0f)
                break;

            int consumed = sdl_render_story_text_free_px(d, run_font, px_cursor, y, row_chars + seg, seg_len, seg_col,
                remaining);
            if (consumed <= 0)
                break;

            px_cursor += (float)consumed;
            seg = seg_end;
        }
    }
}

void sdl_render_story_text_grid(sdl_view* d, TTF_Font* font, int x, int y, int n, const char* s,
    SDL_Color col)
{
    if (!d || !font || !s || n <= 0)
        return;

    if (utf8_has_non_ascii_n(s, n))
    {
        sdl_render_story_text_free(d, font, x, y, n, s, col);
        return;
    }

    float cell_w_f = (float)d->cell_w;
    float cell_h_f = (float)d->cell_h;

    for (int i = 0; i < n; i++) {
        if (!s[i] || s[i] == ' ')
            continue;

        char glyph[2] = {s[i], '\0'};
        int width, height;
        SDL_Texture* texture = sdl_ui_text_texture_internal(font, glyph,
            SDL_TEXT_SINGLE_LINE, col, white_ink, &width, &height);
        if (!texture)
            continue;
        float scaled_w = (float)width * (cell_h_f / (float)height);
        float dst_w = MIN(scaled_w, cell_w_f);
        SDL_FRect dst = {
            (float)((x + i) * d->cell_w) + (cell_w_f - dst_w) * 0.5f,
            (float)(y * d->cell_h), dst_w, cell_h_f
        };
        SDL_RenderTexture(g_state.renderer, texture, NULL, &dst);
    }
}
