#include "angband.h"
#include "ui/ui-language.h"
#include "metarun-internal.h"

static int metarun_effect_text(bool grid, int row, int width, byte attr, cptr text)
{
    if (!text || !*text) return 0;
    const int col = 4;
    if (!sdl_is_story_font_enabled())
        return menu_text_wrap(grid, col, row, width - col, attr, text);

    if (row >= 0)
    {
        text_out_indent = col;
        text_out_wrap = width;
        Term_gotoxy(col, row);
        text_out_to_screen(attr, text);
    }
    return count_wrapped_lines_story(text, width, col);
}

/* Use the same layout for pagination (row < 0) and rendering. */
static int metarun_effect_block(int id, int stacks, int row, int term_width,
    bool grid)
{
    int width = MAX(5, term_width - 2);
    const curse_type* cu = &cu_info[id];
    bool blessing = stacks < 0;
    bool seen = blessing || CURSE_SEEN(id);
    byte attr = blessing ? TERM_L_GREEN : TERM_L_RED;
    char name[256];
    strnfmt(name, sizeof(name), "%s x%d",
        blessing ? blessing_display_name(id) : curse_display_name(id), abs(stacks));
    int lines = menu_text_wrap(grid, 2, row, width - 2, attr, name);
    lines += metarun_effect_text(grid, row < 0 ? -1 : row + lines, width,
        TERM_SLATE, metarun_effect_lore(cu, blessing, seen));

    if (!seen)
        lines += metarun_effect_text(grid, row < 0 ? -1 : row + lines, width,
            TERM_L_DARK, ui_text("(Effect not yet identified)"));
    else
    {
        u32b power = blessing ? cu->blessing_power : cu->power;
        if (power && cu_text[power])
        {
            char effect[1024];
            strnfmt(effect, sizeof(effect), ui_text("Effect: %s"),
                ui_effect_text(cu_text + power));
            lines += metarun_effect_text(grid, row < 0 ? -1 : row + lines,
                width, attr, effect);
        }
    }
    return lines + 1;
}

/* Show all active curses in a dedicated screen with pagination */
void show_all_active_curses(void)
{
    int term_height, term_width;
    screen_save();
    bool steamdeck = steamdeck_controls_active();
    char accept_label[16] = "";

    if (steamdeck) {
        metarun_prompt_label(steamdeck_confirm_key(), "A", accept_label, sizeof(accept_label));
    }

    /* Get actual terminal dimensions */
    Term_get_size(&term_width, &term_height);

    /* Count active effects and build list */
    int active_count = 0;
    struct active_effect { int id; int stacks; } active[METAR_CURSE_SLOTS * 2];
    for (int id = 0; id < MIN(z_info->cu_max, METAR_CURSE_SLOTS); id++) {
        int curse = CURSE_CURSE_STACK(id);
        int blessing = CURSE_BLESSING_STACK(id);
        if (curse > 0)
            active[active_count++] = (struct active_effect){ id, curse };
        if (blessing > 0)
            active[active_count++] = (struct active_effect){ id, -blessing };
    }

    bool grid = sdl_menu_grid_text_reset(!sdl_is_story_font_enabled());
    if (active_count == 0) {
        Term_clear();
        menu_text_put(grid, 2, 1, TERM_YELLOW, ui_text("=== All Active Effects ==="));
        menu_text_put(grid, 2, 3, TERM_L_DARK, ui_text("No active curses or blessings"));
        if (steamdeck) {
            char hint_buf[64];
            strnfmt(hint_buf, sizeof(hint_buf), ui_text("Press [%s] to return."), accept_label);
            menu_text_put(grid, 2, 5, TERM_L_DARK, hint_buf);
        } else if (sdl_touch_only_device_active()) {
            menu_text_put(grid, 2, 5, TERM_L_DARK, ui_text("Tap to return"));
        } else {
            menu_text_put(grid, 2, 5, TERM_L_DARK, ui_text("Press any key to return."));
        }
        ui_menu_click_begin();
        ui_menu_click_add_full_row('\r', 5);
        metarun_wait_hidden();
        ui_menu_click_clear();
        sdl_menu_grid_text_reset(false);
        screen_load();
        return;
    }

    int available_lines = term_height - 4;
    if (available_lines < 1) available_lines = 1;

    int page_starts[N_ELEMENTS(active)];
    int total_pages = 0;
    int lines_used = 0;
    page_starts[0] = 0;

    for (int i = 0; i < active_count; i++) {
        int block_lines = metarun_effect_block(active[i].id,
            active[i].stacks, -1, term_width, grid);

        if (lines_used > 0 && lines_used + block_lines > available_lines) {
            total_pages++;
            page_starts[total_pages] = i;
            lines_used = 0;
        }

        lines_used += block_lines;
    }

    total_pages++;
    int current_page = 0;

    void (*old_text_out_hook)(byte, cptr) = text_out_hook;
    int old_text_out_indent = text_out_indent;
    int old_text_out_wrap = text_out_wrap;

    while (true) {
        Term_clear();
        if (grid) grid = sdl_menu_grid_text_reset(true);
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);

        /* Title with page info */
        char title_buf[256];
        if (total_pages > 1) {
            snprintf(title_buf, sizeof title_buf, ui_text("=== Active Effects (Page %d/%d) ==="),
                     current_page + 1, total_pages);
        } else {
            SDL_strlcpy(title_buf, ui_text("=== All Active Effects ==="), sizeof title_buf);
        }
        menu_text_put(grid, 2, 1, TERM_YELLOW, title_buf);

        int start_idx = page_starts[current_page];
        int end_idx = (current_page + 1 < total_pages) ? page_starts[current_page + 1] : active_count;

        int row = 3;
        for (int i = start_idx; i < end_idx; i++) {
            row += metarun_effect_block(active[i].id, active[i].stacks,
                row, term_width, grid);
        }

        /* Footer with navigation instructions */
        char footer_buf[100];
        char back_label[16] = "";
        if (steamdeck) {
            /* Steam Deck UI: A=ok, B=back */
            metarun_prompt_label(steamdeck_back_key(), "B", back_label, sizeof(back_label));
            if (total_pages > 1) {
                char prompt_full[100];
                char prompt_short[80];
                const char* variants[2];

                snprintf(prompt_full, sizeof prompt_full,
                         ui_text("D-pad navigate  [%s] ok  [%s] back"),
                         accept_label, back_label);
                snprintf(prompt_short, sizeof prompt_short,
                         ui_text("[%s] ok  [%s] back"), accept_label, back_label);
                variants[0] = prompt_full;
                variants[1] = prompt_short;
                terminal_prompt_pick_variant(footer_buf, sizeof footer_buf,
                    term_width, false, variants, N_ELEMENTS(variants));
            } else {
                snprintf(footer_buf, sizeof footer_buf, ui_text("[%s] ok  [%s] back"),
                         accept_label, back_label);
            }
        } else if (sdl_touch_only_device_active()) {
            SDL_strlcpy(footer_buf, ui_text("Tap to return"), sizeof footer_buf);
        } else {
            if (total_pages > 1) {
                const char* variants[] = {
                    ui_text("Dir left/right pages  Any key returns"),
                    ui_text("Dir pages  Any key returns"),
                    ui_text("Any key returns")
                };
                terminal_prompt_pick_variant(footer_buf, sizeof footer_buf,
                    term_width, false, variants, N_ELEMENTS(variants));
            } else {
                SDL_strlcpy(footer_buf, ui_text("Press any key to return."), sizeof footer_buf);
            }
        }

        menu_text_put(grid, 0, term_height - 1, TERM_L_DARK, footer_buf);
        ui_menu_click_add_text_token(-1, 0, term_height - 1, footer_buf,
            ui_text("back"));
        ui_menu_click_add_text_token(-1, 0, term_height - 1, footer_buf,
            ui_text("return"));
        ui_menu_click_add_text_token(-2, 0, term_height - 1, footer_buf,
            ui_text("right"));
        ui_menu_click_add_text_token(-3, 0, term_height - 1, footer_buf,
            ui_text("left"));
        ui_menu_click_add_text_token(-1, 0, term_height - 1, footer_buf,
            ui_text("ok"));
        Term_fresh();

        /* Get input */
        char key = metarun_inkey_hidden();

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                ui_menu_click_clear();
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;
                else if (clicked_choice == -1)
                    key = ESCAPE;
                else if (clicked_choice == -2)
                    key = '6';
                else if (clicked_choice == -3)
                    key = '4';
            }
        }

        if (key == UI_MENU_CLICK_WAKE_KEY) {
            ui_menu_click_clear();
            continue;
        }

        /* Arrow navigation: 6 = right, 4 = left (keypad directions) */
        if (total_pages > 1 && key == '6') {
            /* Next page */
            current_page = (current_page + 1) % total_pages;
        } else if (total_pages > 1 && key == '4') {
            /* Previous page */
            current_page = (current_page + total_pages - 1) % total_pages;
        } else if (steamdeck && key == steamdeck_back_key()) {
            /* B button = back in Steam Deck mode */
            break;
        } else if (steamdeck && (key == steamdeck_confirm_key() || key == '\r' || key == '\n')) {
            /* A button = confirm/close in Steam Deck mode */
            break;
        } else if (!steamdeck) {
            /* Exit on any key in non-Steam Deck mode */
            break;
        }
    }

    text_out_hook = old_text_out_hook;
    text_out_indent = old_text_out_indent;
    text_out_wrap = old_text_out_wrap;

    ui_menu_click_clear();
    sdl_menu_grid_text_reset(false);
    screen_load();
}

void show_known_curses_menu(void)
{
    do_cmd_knowledge_browser_page(KNOWLEDGE_PAGE_CURSES);
}
