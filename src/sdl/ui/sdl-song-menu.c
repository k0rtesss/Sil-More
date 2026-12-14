/*
 * Song selection overlay: a small centered panel (matching the description
 * overlay chrome) listing the player's songs of power.  The game side fills
 * it from do_cmd_change_song via sdl_song_menu_begin/add_entry/finish and
 * keeps running its own inkey loop; pointer input is fed back through the
 * ui_menu_click pending-choice mechanism, mirroring the unified look
 * sidebar.
 */

#include "angband.h"
#include "sdl/main-sdl-private.h"
#include "ui/ui-language.h"

typedef struct sdl_song_menu_layout_info {
    SDL_FRect panel;
    SDL_FRect title_row;
    SDL_FRect prev;
    SDL_FRect next;
    SDL_FRect controller_hint;
    cptr controller_hint_text;
    SDL_FRect rows[SDL_SONG_MENU_MAX_ENTRIES];
    float divider_y;
    float letter_w;
    float letter_gap;
    int font_px;
    int first_entry;
    int visible_count;
    int previous_entry;
    int next_entry;
    bool has_title;
    bool has_divider;
} sdl_song_menu_layout_info;

static int g_song_menu_first_entry;
static int g_song_menu_last_highlight = -2;

static void sdl_song_menu_draw_text(TTF_Font* font, cptr text,
    SDL_Color color, float x, float y, float max_w, float row_h,
    bool center)
{
    SDL_Texture* texture;
    SDL_FRect src;
    SDL_FRect dst;
    int text_w = 0;
    int text_h = 0;

    if (!font || !text || !text[0] || max_w <= 0.0f || row_h <= 0.0f)
        return;

    texture = sdl_ui_wrapped_text_texture(font, text,
        MAX(1, (int)max_w), color, &text_w, &text_h);
    if (!texture)
        return;

    src = (SDL_FRect){
        .x = 0.0f,
        .y = 0.0f,
        .w = (float)text_w,
        .h = (float)text_h,
    };
    dst = (SDL_FRect){
        .x = x,
        .y = y,
        .w = (float)text_w,
        .h = (float)text_h,
    };

    if (dst.w > max_w)
    {
        dst.w = max_w;
        src.w = max_w;
        if (src.w > (float)text_w)
            src.w = (float)text_w;
    }
    if (center && dst.w < max_w)
        dst.x = x + (max_w - dst.w) * 0.5f;
    dst.y = y + (row_h - dst.h) * 0.5f;

    sdl_ui_render_text_texture(texture, &src, &dst);
}

static float sdl_song_menu_text_width(TTF_Font* font, cptr text,
    int font_px)
{
    int width;

    if (!text || !text[0])
        return 0.0f;

    width = sdl_touch_pane_story_text_width(font, text);
    if (width > 0)
        return (float)width;

    return (float)strlen(text) * (float)font_px * 0.55f;
}

static TTF_Font* sdl_song_menu_title_font(TTF_Font* body_font)
{
    if (sdl_handheld_ui_active() && get_sdl_menu_bigger_font()) {
        TTF_Font* font = sdl_story_font_for_height_slot(
            sdl_menu_role_font_px(SDL_UI_FONT_TITLE), SDL_STORY_FONT_SLOT_DEFAULT);
        if (font)
            return font;
    }
    return body_font;
}

static float sdl_song_menu_text_height(TTF_Font* font, cptr text, float width)
{
    int height = 0;

    (void)sdl_ui_wrapped_text_texture(font, text, MAX(1, (int)width),
        g_state.palette[TERM_WHITE], NULL, &height);
    return (float)height;
}

static int sdl_song_menu_page_end(const float heights[], int first, float room)
{
    int end = first + 1;
    float used = heights[first];

    while (end < g_song_menu.count && used + heights[end] <= room)
        used += heights[end++];
    return end;
}

static int sdl_song_menu_page_start(const float heights[], int end, float room)
{
    int first = end - 1;
    float used = heights[first];

    while (first > 0 && used + heights[first - 1] <= room)
        used += heights[--first];
    return first;
}

static bool sdl_song_menu_layout(sdl_song_menu_layout_info* out)
{
    SDL_Rect anchor;
    TTF_Font* story_font;
    TTF_Font* title_font;
    TTF_Font* mono_font;
    int font_px;
    int margin;
    float pad_x;
    float pad_y;
    float row_h;
    float row_heights[SDL_SONG_MENU_MAX_ENTRIES];
    float entries_h = 0.0f;
    float pager_h = 0.0f;
    float divider_gap;
    float text_w = 0.0f;
    float title_w;
    float letter_w = 0.0f;
    float letter_gap;
    float content_w;
    float panel_w;
    float panel_h;
    float max_panel_w;
    float max_panel_h;
    float available_h;
    float row_y;
    float title_h = 0.0f;
    float header_h = 0.0f;
    float controller_hint_h = 0;

    if (!out)
        return false;
    *out = (sdl_song_menu_layout_info){ 0 };

    if (!g_song_menu.active || g_song_menu.count <= 0)
        return false;
    if (sdl_handheld_ui_active())
        anchor = sdl_get_layout_screen_rect();
    else if (!sdl_overlay_pane_anchor_rect(PANE_DESCRIPTION, &anchor))
        return false;
    anchor = sdl_menu_content_rect(anchor);
    if (!sdl_rect_has_area(&anchor))
        return false;

    font_px = sdl_main_menu_pane_font_px();
    if (sdl_handheld_ui_active()) {
        font_px = get_sdl_menu_bigger_font() ? sdl_menu_role_font_px(SDL_UI_FONT_BODY)
            : (int)((float)font_px * 1.18f + 0.5f);
    }
    story_font = sdl_story_font_for_height_slot(font_px,
        SDL_STORY_FONT_SLOT_MENU);
    if (!story_font)
        return false;
    title_font = sdl_song_menu_title_font(story_font);
    mono_font = sdl_main_menu_mono_font_for_height(font_px);

    for (int i = 0; i < g_song_menu.count; i++)
    {
        const sdl_song_menu_entry_state* entry = &g_song_menu.entries[i];
        float w = sdl_song_menu_text_width(story_font, entry->text,
            font_px);

        if (w > text_w)
            text_w = w;
        if (entry->letter[0])
        {
            w = mono_font
                ? sdl_song_menu_text_width(mono_font, entry->letter,
                      font_px)
                : (float)strlen(entry->letter) * (float)font_px * 0.5f;
            if (w > letter_w)
                letter_w = w;
        }
    }

    out->has_title = (g_song_menu.title[0] != '\0');
    title_w = sdl_song_menu_text_width(title_font, g_song_menu.title, font_px);

    margin = sdl_overlay_margin_px();
    pad_x = sdl_touch_pane_clampf((float)font_px * 0.68f, 10.0f, 18.0f);
    pad_y = sdl_touch_pane_clampf((float)font_px * 0.55f, 8.0f, 16.0f);
    row_h = (float)font_px * 1.24f;
    if (row_h < (float)font_px + 4.0f)
        row_h = (float)font_px + 4.0f;
    row_h = MAX(row_h, (float)TTF_GetFontHeight(story_font) + 4.0f);
    if (mono_font)
        row_h = MAX(row_h, (float)TTF_GetFontHeight(mono_font) + 4.0f);
    if (get_sdl_menu_bigger_font())
        row_h = MAX(44.0f, (float)TTF_GetFontHeight(story_font) * 1.3f);
    if (sdl_handheld_ui_active())
        row_h = MAX(row_h, (float)sdl_ui_min_tap_px());
    divider_gap = sdl_touch_pane_clampf((float)font_px * 0.3f, 3.0f, 8.0f);
    letter_gap = letter_w > 0.0f
        ? sdl_touch_pane_clampf((float)font_px * 0.38f, 5.0f, 10.0f)
        : 0.0f;

    panel_w = MAX(title_w, letter_w + letter_gap + text_w) + pad_x * 2.0f;
    if (panel_w < (float)font_px * 9.0f)
        panel_w = (float)font_px * 9.0f;
    max_panel_w = (float)anchor.w - (float)margin * 2.0f;
    if (max_panel_w < 1.0f)
        max_panel_w = (float)anchor.w;
    if (panel_w > max_panel_w)
        panel_w = max_panel_w;

    content_w = panel_w - pad_x * 2.0f;
    if (content_w <= 0.0f)
        return false;
    if (out->has_title) {
        title_h = MAX(row_h, sdl_song_menu_text_height(title_font,
            g_song_menu.title, content_w) + 6.0f);
        header_h = title_h + divider_gap;
    }

    bool selectable = false;
    for (int i = 0; i < g_song_menu.count; i++) {
        const sdl_song_menu_entry_state* entry = &g_song_menu.entries[i];
        float width = entry->letter[0]
            ? content_w - letter_w - letter_gap : content_w;
        float height = sdl_song_menu_text_height(story_font, entry->text, width);

        row_heights[i] = MAX(row_h, height + 8.0f);
        entries_h += row_heights[i];
        selectable |= entry->choice >= 0;
    }

    out->controller_hint_text = sdl_controller_menu_hint(selectable, false);
    if (out->controller_hint_text[0])
        controller_hint_h = sdl_song_menu_text_height(story_font,
            out->controller_hint_text, content_w) + divider_gap;

    max_panel_h = (float)anchor.h - (float)margin * 2.0f;
    if (max_panel_h < 1.0f)
        max_panel_h = (float)anchor.h;
    available_h = max_panel_h - pad_y * 2.0f - header_h - controller_hint_h;
    panel_h = pad_y * 2.0f + header_h + entries_h + controller_hint_h;
    out->visible_count = g_song_menu.count;

    if (entries_h > available_h && g_song_menu.count > 1) {
        int first = MIN(g_song_menu_first_entry, g_song_menu.count - 1);
        float prev_height = sdl_song_menu_text_height(story_font,
            ui_text("Prev"), content_w * 0.5f);
        float next_height = sdl_song_menu_text_height(story_font,
            ui_text("Next"), content_w * 0.5f);
        int last;

        pager_h = MAX(row_h, 8.0f + MAX(prev_height, next_height));
        available_h -= pager_h;
        last = sdl_song_menu_page_end(row_heights, first, available_h);

        if (g_song_menu_last_highlight != g_song_menu.highlight
            && g_song_menu.highlight >= 0) {
            for (int i = 0; i < g_song_menu.count; i++) {
                if (g_song_menu.entries[i].choice != g_song_menu.highlight)
                    continue;
                if (i < first)
                    first = i;
                else if (i >= last)
                    first = sdl_song_menu_page_start(row_heights, i + 1, available_h);
                last = sdl_song_menu_page_end(row_heights, first, available_h);
                break;
            }
        }
        out->first_entry = g_song_menu_first_entry = first;
        out->visible_count = last - first;
        out->next_entry = last;
        out->previous_entry = first > 0
            ? sdl_song_menu_page_start(row_heights, first, available_h) : 0;
        panel_h = max_panel_h;
    } else {
        g_song_menu_first_entry = 0;
        panel_h = MIN(panel_h, max_panel_h);
    }
    g_song_menu_last_highlight = g_song_menu.highlight;

    out->panel = (SDL_FRect){
        .x = (float)anchor.x + ((float)anchor.w - panel_w) * 0.5f,
        .y = (float)anchor.y + ((float)anchor.h - panel_h) * 0.5f,
        .w = panel_w,
        .h = panel_h,
    };
    out->font_px = font_px;
    if (controller_hint_h > 0)
        out->controller_hint = (SDL_FRect){ out->panel.x + pad_x,
            out->panel.y + out->panel.h - pad_y - controller_hint_h + divider_gap,
            panel_w - pad_x * 2, controller_hint_h - divider_gap };
    out->letter_w = letter_w;
    out->letter_gap = letter_gap;

    row_y = out->panel.y + pad_y;
    if (out->has_title)
    {
        out->title_row = (SDL_FRect){
            .x = out->panel.x + pad_x,
            .y = row_y,
            .w = out->panel.w - pad_x * 2.0f,
            .h = title_h,
        };
        out->divider_y = row_y + title_h + divider_gap * 0.5f;
        out->has_divider = true;
        row_y += title_h + divider_gap;
    }

    for (int i = out->first_entry; i < out->first_entry + out->visible_count; i++)
    {
        out->rows[i] = (SDL_FRect){
            .x = out->panel.x + pad_x,
            .y = row_y,
            .w = content_w,
            .h = row_heights[i],
        };
        row_y += row_heights[i];
    }
    if (pager_h > 0.0f) {
        float y = out->panel.y + out->panel.h - pad_y - controller_hint_h - pager_h;
        float w = content_w * 0.5f;
        out->prev = (SDL_FRect){ out->panel.x + pad_x, y, w, pager_h };
        out->next = (SDL_FRect){ out->prev.x + w, y, w, pager_h };
    }

    return true;
}

void sdl_song_menu_clear(void)
{
    g_song_menu_first_entry = 0;
    g_song_menu_last_highlight = -2;
    if (g_song_menu.active || g_song_menu.count > 0)
        g_state.need_present = true;

    memset(&g_song_menu, 0, sizeof(g_song_menu));
    g_song_menu.highlight = -1;
}

static void sdl_song_menu_copy_text(char* dest, size_t capacity, cptr text)
{
    int len = utf8_safe_prefix_len(text, (int)MIN(strlen(text), capacity - 1));

    SDL_memcpy(dest, text, (size_t)len);
    dest[len] = '\0';
}

void sdl_song_menu_begin(cptr title)
{
    title = ui_render_text(title);
    memset(&g_song_menu, 0, sizeof(g_song_menu));
    g_song_menu.active = true;
    g_song_menu.highlight = -1;
    if (title)
        sdl_song_menu_copy_text(g_song_menu.title, sizeof(g_song_menu.title), title);
    g_state.need_present = true;
}

void sdl_song_menu_add_entry(int choice, cptr letter, cptr text, byte attr)
{
    text = ui_render_text(text);
    sdl_song_menu_entry_state* entry;

    if (!g_song_menu.active)
        return;
    if (g_song_menu.count >= SDL_SONG_MENU_MAX_ENTRIES)
        return;
    if (!text || !text[0])
        return;

    entry = &g_song_menu.entries[g_song_menu.count++];
    memset(entry, 0, sizeof(*entry));
    entry->choice = choice;
    entry->text_attr = attr;
    SDL_strlcpy(entry->letter, letter ? letter : "", sizeof(entry->letter));
    sdl_song_menu_copy_text(entry->text, sizeof(entry->text), text);
    g_state.need_present = true;
}

/* Information-only line: rendered like an entry but never hit-tested. */
void sdl_song_menu_add_text(cptr text, byte attr)
{
    sdl_song_menu_add_entry(-1, "", text, attr);
}

void sdl_song_menu_set_highlight(int choice)
{
    if (!g_song_menu.active)
        return;
    if (g_song_menu.highlight == choice)
        return;

    g_song_menu.highlight = choice;
    g_state.need_present = true;
}

void sdl_song_menu_finish(void)
{
    if (!g_song_menu.active || g_song_menu.count <= 0)
    {
        sdl_song_menu_clear();
        return;
    }

    g_state.need_present = true;
}

void sdl_song_menu_render(void)
{
    sdl_song_menu_layout_info layout;
    SDL_FRect shadow;
    SDL_Color accent = g_state.palette[TERM_L_BLUE];
    TTF_Font* story_font;
    TTF_Font* mono_font;
    SDL_Rect clip;
    int hover_choice = 0;
    bool has_hover_choice;

    if (!sdl_song_menu_layout(&layout))
        return;

    story_font = sdl_story_font_for_height_slot(layout.font_px,
        SDL_STORY_FONT_SLOT_MENU);
    if (!story_font)
        return;
    mono_font = sdl_main_menu_mono_font_for_height(layout.font_px);

    has_hover_choice = ui_menu_click_get_hover_choice(&hover_choice);

    SDL_SetRenderDrawBlendMode(g_state.renderer, SDL_BLENDMODE_BLEND);

    shadow = layout.panel;
    shadow.x += 3.0f;
    shadow.y += 3.0f;
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 118);
    SDL_RenderFillRect(g_state.renderer, &shadow);

    /* Match the description overlay chrome. */
    SDL_SetRenderDrawColor(g_state.renderer, 0, 0, 0, 232);
    SDL_RenderFillRect(g_state.renderer, &layout.panel);
    SDL_SetRenderDrawColor(g_state.renderer, 255, 255, 255, 120);
    SDL_RenderRect(g_state.renderer, &layout.panel);

    clip = (SDL_Rect){
        .x = (int)layout.panel.x,
        .y = (int)layout.panel.y,
        .w = (int)(layout.panel.w + 1.0f),
        .h = (int)(layout.panel.h + 1.0f),
    };
    SDL_SetRenderClipRect(g_state.renderer, &clip);

    if (layout.has_title)
    {
        sdl_song_menu_draw_text(sdl_song_menu_title_font(story_font), g_song_menu.title,
            g_state.palette[TERM_WHITE], layout.title_row.x,
            layout.title_row.y, layout.title_row.w, layout.title_row.h,
            true);
    }
    if (layout.has_divider)
    {
        SDL_FRect divider = (SDL_FRect){
            .x = layout.panel.x,
            .y = layout.divider_y,
            .w = layout.panel.w,
            .h = 1.0f,
        };

        SDL_SetRenderDrawColor(g_state.renderer, 95, 105, 112, 104);
        SDL_RenderFillRect(g_state.renderer, &divider);
    }

    for (int i = 0; i < g_song_menu.count; i++)
    {
        const sdl_song_menu_entry_state* entry = &g_song_menu.entries[i];
        SDL_FRect row = layout.rows[i];
        if (row.w <= 0.0f || row.h <= 0.0f)
            continue;
        bool selectable = (entry->choice >= 0);
        bool selected = selectable && entry->choice == g_song_menu.highlight;
        bool hovered = selectable && has_hover_choice
            && hover_choice == entry->choice;
        SDL_Color letter_color = g_state.palette[
            selected || hovered ? TERM_L_BLUE : TERM_SLATE];
        SDL_Color text_color = g_state.palette[entry->text_attr];
        float indent = entry->letter[0] ? layout.letter_w + layout.letter_gap : 0.0f;

        if (selected || hovered)
        {
            SDL_SetRenderDrawColor(g_state.renderer, 36, 47, 62,
                selected ? 226 : 184);
            SDL_RenderFillRect(g_state.renderer, &row);
            SDL_SetRenderDrawColor(g_state.renderer, accent.r, accent.g,
                accent.b, selected ? 225 : 168);
            SDL_RenderRect(g_state.renderer, &row);
        }

        if (entry->letter[0] && layout.letter_w > 0.0f && mono_font)
        {
            sdl_song_menu_draw_text(mono_font, entry->letter, letter_color,
                row.x, row.y, layout.letter_w, row.h, false);
        }
        sdl_song_menu_draw_text(story_font, entry->text, text_color,
            row.x + indent, row.y, row.w - indent, row.h, false);
    }

    if (layout.prev.w > 0.0f) {
        SDL_Color prev = g_state.palette[layout.first_entry > 0 ? TERM_WHITE : TERM_SLATE];
        SDL_Color next = g_state.palette[layout.next_entry < g_song_menu.count
            ? TERM_WHITE : TERM_SLATE];
        sdl_song_menu_draw_text(story_font, ui_text("Prev"), prev,
            layout.prev.x, layout.prev.y, layout.prev.w, layout.prev.h, true);
        sdl_song_menu_draw_text(story_font, ui_text("Next"), next,
            layout.next.x, layout.next.y, layout.next.w, layout.next.h, true);
    }
    if (layout.controller_hint.h > 0)
        sdl_song_menu_draw_text(story_font, layout.controller_hint_text,
            g_state.palette[TERM_L_WHITE], layout.controller_hint.x,
            layout.controller_hint.y, layout.controller_hint.w,
            layout.controller_hint.h, true);
    SDL_SetRenderClipRect(g_state.renderer, NULL);
}

static int sdl_song_menu_choice_at(const sdl_song_menu_layout_info* layout,
    float x, float y)
{
    for (int i = layout->first_entry;
         i < layout->first_entry + layout->visible_count; i++)
    {
        int choice = g_song_menu.entries[i].choice;
        if (choice >= 0 && sdl_point_in_frect(&layout->rows[i], x, y))
            return choice;
    }

    return -1;
}

bool sdl_song_menu_handle_pointer(float x, float y, int action)
{
    sdl_song_menu_layout_info layout;
    int choice;
    bool wake = false;

    if (!sdl_song_menu_layout(&layout)
        || !sdl_point_in_frect(&layout.panel, x, y))
        return false;
    if (action != UI_MENU_CLICK_HOVER) {
        int first = layout.first_entry;
        if (sdl_point_in_frect(&layout.prev, x, y))
            first = layout.previous_entry;
        else if (sdl_point_in_frect(&layout.next, x, y)
            && layout.next_entry < g_song_menu.count)
            first = layout.next_entry;
        if (first != layout.first_entry) {
            g_song_menu_first_entry = first;
            g_state.need_present = true;
        }
    }
    choice = sdl_song_menu_choice_at(&layout, x, y);
    if (choice < 0)
        return true;

    if (!ui_menu_click_handle_choice_action(choice, action, &wake))
        return true;

    g_state.need_present = true;
    Term_keypress((action == UI_MENU_CLICK_SECONDARY)
        ? UI_MENU_CLICK_WAKE_KEY
        : '\r');
    (void)wake;
    return true;
}

bool sdl_song_menu_handle_hover_pointer(float x, float y)
{
    sdl_song_menu_layout_info layout;
    int choice;
    bool wake = false;

    if (!sdl_song_menu_layout(&layout)
        || !sdl_point_in_frect(&layout.panel, x, y))
        return false;
    choice = sdl_song_menu_choice_at(&layout, x, y);
    if (choice < 0)
    {
        if (ui_menu_click_clear_hover(&wake) && wake)
            Term_keypress(UI_MENU_CLICK_WAKE_KEY);
        return true;
    }

    if (!ui_menu_click_handle_choice_action(choice, UI_MENU_CLICK_HOVER,
            &wake))
    {
        return true;
    }

    g_state.need_present = true;
    if (wake)
        Term_keypress(UI_MENU_CLICK_WAKE_KEY);
    return true;
}
