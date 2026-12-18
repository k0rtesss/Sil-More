#include "angband.h"
#include "achievements.h"
#include "tutorial/tutorial-game.h"
#include "sdl-config.h"
#include "sound-config.h"
#include "sdl-sound.h"

extern struct sound_config g_sound_config;
#include "externs.h"
#include "fs/io_sdl.h"
#include "fs/path.h"
#include "log/log.h"
#include <ctype.h>
#include "h-define.h"
#include "blitz.h"
#include "metarun.h"
#include "score/score_artefact.h"
#include "score/score_guid.h"
#include "score/score_postmortem.h"
#include "pane.h"
#include "cmd/ui/cmd-ui-internal.h"
#include "ui/story_font.h"
#include "ui/question.h"
#include "ui/ui-language.h"
#include "ui/character-dump.h"
#include "thrall_quest.h"

#define MAIN_MENU_LABEL_WIDTH 21
#define MAIN_MENU_SHORTCUT_WIDTH 6

typedef struct main_menu_about_line
{
    byte attr;
    cptr text;
} main_menu_about_line;

typedef struct main_menu_about_span
{
    byte attr;
    cptr text;
} main_menu_about_span;

cptr main_menu_title(int choice)
{
    switch (choice)
    {
    case MAIN_MENU_CHARACTER: return ui_text("Character sheet");
    case MAIN_MENU_INVENTORY: return ui_text("Inventory");
    case MAIN_MENU_SMITHING: return ui_text("Smithing");
    case MAIN_MENU_KNOWLEDGE: return ui_text("Known lore");
    case MAIN_MENU_HINTS_QUESTS: return ui_text("Hints & Quests");
    case MAIN_MENU_HALLS_OF_MANDOS: return ui_text("Halls of Mandos");
    case MAIN_MENU_MAP: return ui_text("Map");
    case MAIN_MENU_LOG_HISTORY: return ui_text("Log & combat history");
    case MAIN_MENU_STORY: return ui_text("The tale so far");
    case MAIN_MENU_STORY_STATS: return ui_text("Tale statistics");
    case MAIN_MENU_BLITZ: return ui_text("Blitz");
    case MAIN_MENU_OPTIONS: return ui_text("Options");
    case MAIN_MENU_HELP: return ui_text("Help");
    case MAIN_MENU_TUTORIAL_CARDS: return ui_text("Tutorial cards");
    case MAIN_MENU_ACHIEVEMENTS: return ui_text("Achievements");
    case MAIN_MENU_ABOUT: return ui_text("About");
    case MAIN_MENU_SAVE: return ui_text("Save");
    case MAIN_MENU_SAVE_QUIT:
        return ui_text(death_spectator_active() ? "Quit" : "Quit with save");
    case MAIN_MENU_RETURN_GAME: return ui_text("Return to game");
    default: return "";
    }
}

int main_menu_keyboard_key(int choice)
{
    switch (choice)
    {
    case MAIN_MENU_CHARACTER: return 'c';
    case MAIN_MENU_INVENTORY: return 'i';
    case MAIN_MENU_SMITHING: return 'f';
    case MAIN_MENU_KNOWLEDGE: return 'a';
    case MAIN_MENU_HINTS_QUESTS: return 't';
    case MAIN_MENU_HALLS_OF_MANDOS: return 'd';
    case MAIN_MENU_MAP: return 'm';
    case MAIN_MENU_LOG_HISTORY: return 'l';
    case MAIN_MENU_STORY: return 'y';
    case MAIN_MENU_STORY_STATS: return 'g';
    case MAIN_MENU_BLITZ: return 'z';
    case MAIN_MENU_OPTIONS: return 'o';
    case MAIN_MENU_HELP: return 'h';
    case MAIN_MENU_TUTORIAL_CARDS: return 'u';
    case MAIN_MENU_ACHIEVEMENTS: return 'v';
    case MAIN_MENU_ABOUT: return 'b';
    case MAIN_MENU_SAVE: return 's';
    case MAIN_MENU_SAVE_QUIT: return 'q';
    case MAIN_MENU_RETURN_GAME: return 'r';
    default: return 0;
    }
}

static size_t main_menu_append_fixed(char* buf, size_t buflen, size_t cur,
    cptr text, int width)
{
    int len = text ? utf8_display_width_n(text, (int)strlen(text)) : 0;

    if (!buf || !buflen || cur >= buflen)
        return cur;

    if (text && text[0])
    {
        size_t written = strnfmt(buf + cur, buflen - cur, "%s", text);
        cur += written;
        if (cur >= buflen)
            cur = buflen - 1;
    }

    while ((len < width) && (cur + 1 < buflen))
    {
        buf[cur++] = ' ';
        len++;
    }

    buf[cur] = '\0';
    return cur;
}

static void main_menu_append_right_aligned_shortcut(char* buf, size_t buflen,
    size_t* cur, cptr text)
{
    int len = text ? (int)strlen(text) : 0;
    int left_pad = 0;

    if (!buf || !buflen || !cur || *cur >= buflen)
        return;

    if (len < MAIN_MENU_SHORTCUT_WIDTH)
        left_pad = MAIN_MENU_SHORTCUT_WIDTH - len;

    while ((left_pad > 0) && (*cur + 1 < buflen))
    {
        buf[(*cur)++] = ' ';
        left_pad--;
    }

    if (text && text[0])
        strnfcat(buf, buflen, cur, "%s", text);

    buf[*cur] = '\0';
}

static bool main_menu_controller_binding_for_choice(int choice, int* type,
    int* id, const char** fallback)
{
    int out_type = GAMEPAD_CAPTURE_BUTTON;
    int out_id = -1;
    const char* out_fallback = "";

    switch (choice)
    {
    case MAIN_MENU_HALLS_OF_MANDOS:
        out_id = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER; /* L1 */
        out_fallback = "L1";
        break;
    case MAIN_MENU_LOG_HISTORY:
        out_id = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER; /* R1 */
        out_fallback = "R1";
        break;
    case MAIN_MENU_HINTS_QUESTS:
        out_id = SDL_GAMEPAD_BUTTON_NORTH;         /* Y */
        out_fallback = "Y";
        break;
    case MAIN_MENU_OPTIONS:
        out_id = SDL_GAMEPAD_BUTTON_BACK;          /* Back/View */
        out_fallback = "Back";
        break;
    case MAIN_MENU_SAVE_QUIT:
        out_id = SDL_GAMEPAD_BUTTON_WEST;          /* X */
        out_fallback = "X";
        break;
    default:
        return false;
    }

    if (type)
        *type = out_type;
    if (id)
        *id = out_id;
    if (fallback)
        *fallback = out_fallback;

    return true;
}

static int main_menu_controller_choice_from_key(int key)
{
    if (!steamdeck_controls_active())
        return 0;

    for (int choice = 1; choice <= MAIN_MENU_MAX; choice++)
    {
        int type = 0;
        int id = 0;
        int binding;

        if (!main_menu_controller_binding_for_choice(choice, &type, &id, NULL))
            continue;

        binding = (type == GAMEPAD_CAPTURE_TRIGGER)
            ? get_sdl_gamepad_trigger_binding(id)
            : get_sdl_gamepad_button_binding(id);

        if ((binding != GAMEPAD_BIND_NONE) && (key == binding))
            return choice;
    }

    return 0;
}

static void main_menu_controller_label(int choice, char* buf, size_t buflen)
{
    int type = 0;
    int id = 0;
    const char* fallback = "";

    if (!buf || !buflen)
        return;

    buf[0] = '\0';

    if (!main_menu_controller_binding_for_choice(choice, &type, &id, &fallback))
        return;

    /* Native main-menu shortcuts use these physical buttons regardless of
     * gameplay remaps, so their labels must not search gameplay bindings. */
    SDL_strlcpy(buf, fallback, buflen);
}

void main_menu_shortcut_label(int choice, char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    buf[0] = '\0';
    if (steamdeck_controls_active())
    {
        main_menu_controller_label(choice, buf, buflen);
        return;
    }

    if (sdl_menu_letters_enabled())
    {
        int key = main_menu_keyboard_key(choice);

        if (key)
            strnfmt(buf, buflen, "%c", key);
    }
}

int main_menu_choice_from_key(int key)
{
    int controller_choice;

    controller_choice = main_menu_controller_choice_from_key(key);
    if (controller_choice > 0)
        return controller_choice;

    if (!sdl_menu_letters_enabled())
        return 0;

    key = tolower((unsigned char)key);
    switch (key)
    {
    case 'c': return MAIN_MENU_CHARACTER;
    case 'i': return MAIN_MENU_INVENTORY;
    case 'f': return MAIN_MENU_SMITHING;
    case 'a': return MAIN_MENU_KNOWLEDGE;
    case 't': return MAIN_MENU_HINTS_QUESTS;
    case 'd': return MAIN_MENU_HALLS_OF_MANDOS;
    case 'm': return MAIN_MENU_MAP;
    case 'l': return MAIN_MENU_LOG_HISTORY;
    case 'y': return MAIN_MENU_STORY;
    case 'g': return MAIN_MENU_STORY_STATS;
    case 'z': return MAIN_MENU_BLITZ;
    case 'o': return MAIN_MENU_OPTIONS;
    case 'h': return MAIN_MENU_HELP;
    case 'u': return MAIN_MENU_TUTORIAL_CARDS;
    case 'v': return MAIN_MENU_ACHIEVEMENTS;
    case 'b': return MAIN_MENU_ABOUT;
    case 's':
        if (death_spectator_active())
            return 0;
        return MAIN_MENU_SAVE;
    case 'q': return MAIN_MENU_SAVE_QUIT;
    case 'r': return MAIN_MENU_RETURN_GAME;
    default: return 0;
    }
}

static void main_menu_format_line(int choice, char* buf, size_t buflen)
{
    char label[24];
    size_t cur;

    if (!buf || !buflen)
        return;

    buf[0] = '\0';
    cur = main_menu_append_fixed(buf, buflen, 0, main_menu_title(choice),
        MAIN_MENU_LABEL_WIDTH);

    main_menu_shortcut_label(choice, label, sizeof(label));
    if (steamdeck_controls_active())
    {
        if (label[0])
        {
            char shortcut[32];
            strnfmt(shortcut, sizeof(shortcut), "[%s]", label);
            main_menu_append_right_aligned_shortcut(buf, buflen, &cur, shortcut);
        }
        else
            main_menu_append_right_aligned_shortcut(buf, buflen, &cur, "");
    }
    else if (label[0])
    {
        strnfcat(buf, buflen, &cur, "(%s)", label);
    }
    else
        main_menu_append_right_aligned_shortcut(buf, buflen, &cur, "");
}

static void main_menu_format_controller_prompt(char* buf, size_t buflen)
{
    char confirm_label[16];
    char back_label[16];

    if (!buf || !buflen)
        return;

    buf[0] = '\0';
    controller_prompt_label(steamdeck_confirm_key(), "A",
        confirm_label, sizeof(confirm_label));
    controller_prompt_label(steamdeck_back_key(), "B",
        back_label, sizeof(back_label));
    strnfmt(buf, buflen, ui_text("D-pad select  %s open  %s back"),
        confirm_label, back_label);
}

static int main_menu_calc_width(void)
{
    int max_w = 0;
    for (int i = 1; i <= MAIN_MENU_MAX; i++)
    {
        char line[80];
        int w;

        main_menu_format_line(i, line, sizeof(line));
        w = utf8_display_width_n(line, (int)strlen(line));
        if (w > max_w)
            max_w = w;
    }
    if (steamdeck_controls_active())
    {
        char prompt[96];
        int w;

        main_menu_format_controller_prompt(prompt, sizeof(prompt));
        w = utf8_display_width_n(prompt, (int)strlen(prompt));
        if (w > max_w)
            max_w = w;
    }
    return max_w;
}

bool main_menu_choice_is_disabled(int choice)
{
    return (choice == MAIN_MENU_SAVE);
}

static int main_menu_about_count_rows(int indent, int wrap_right,
    const main_menu_about_line* lines, const bool* blank_visible)
{
    int total = 0;

    for (int i = 0; lines[i].text; i++)
    {
        if (!lines[i].text[0])
        {
            if (!blank_visible || blank_visible[i])
                total++;
        }
        else
            total += count_wrapped_lines(ui_text(lines[i].text), wrap_right, indent);
    }

    return total;
}

static bool main_menu_about_drop_bottom_blank(bool* blank_visible,
    const main_menu_about_line* lines, int line_count)
{
    for (int i = line_count - 1; i >= 0; i--)
    {
        if (!lines[i].text[0] && blank_visible[i])
        {
            blank_visible[i] = false;
            return true;
        }
    }

    return false;
}

static void main_menu_about_draw_line(int row, int indent, int wrap_right,
    byte attr, cptr text)
{
    int old_wrap = text_out_wrap;
    int old_indent = text_out_indent;

    text_out_wrap = wrap_right;
    text_out_indent = indent;
    Term_gotoxy(indent, row);
    text_out_to_screen(attr, text ? text : "");
    text_out_wrap = old_wrap;
    text_out_indent = old_indent;
}

static void main_menu_about_draw_spans(int row, int indent, int wrap_right,
    const main_menu_about_span* spans, int span_count)
{
    int old_wrap = text_out_wrap;
    int old_indent = text_out_indent;

    text_out_wrap = wrap_right;
    text_out_indent = indent;
    Term_gotoxy(indent, row);
    for (int i = 0; i < span_count; i++)
        text_out_to_screen(spans[i].attr, ui_text(spans[i].text));
    text_out_wrap = old_wrap;
    text_out_indent = old_indent;
}

/* The semantic book owns wrapping, paging and its Back control. Source credit
 * lines remain paragraphs, and the bordered page fills the SDL safe area. */
static void main_menu_about_semantic_attrs(int index,
    const main_menu_about_line* line, byte* attrs, int capacity)
{
    cptr text = line && line->text ? line->text : "";
    int length = MIN((int)strlen(text), capacity);

    SDL_memset(attrs, line ? line->attr : TERM_WHITE, (size_t)length);
    if (index == 0)
    {
        cptr silq = strstr(text, "SilQ");
        int name_len = MIN((int)strlen("Sil-More"), length);

        SDL_memset(attrs, TERM_VIOLET, (size_t)name_len);
        if (silq)
        {
            int start = (int)(silq - text);
            int count = MIN((int)strlen("SilQ"), length - start);
            if (count > 0)
                SDL_memset(attrs + start, TERM_L_BLUE, (size_t)count);
        }
    }
    else if ((index >= 3 && index <= 8) || index == 15)
    {
        cptr colon = strchr(text, ':');
        int label_len = colon ? (int)(colon - text) + 1 : length;

        SDL_memset(attrs, TERM_YELLOW,
            (size_t)MIN(label_len, length));
    }
}

static void main_menu_about_semantic_build(const main_menu_about_line* lines)
{
    sdl_character_sheet_screen_begin_book(ui_text("About Sil-More"));
    sdl_character_sheet_screen_set_font_menu(SDL_MENU_FONT_ABOUT);
    sdl_character_sheet_screen_set_book_full_width(true);
    sdl_character_sheet_screen_set_book_terminal_style(true);
    sdl_character_sheet_screen_set_book_close_button(true);
    sdl_character_sheet_screen_set_book_close_label(ui_text("Back"));
    for (int i = 0; lines[i].text; ++i)
    {
        char blank[] = " ";
        cptr text = lines[i].text[0] ? ui_text(lines[i].text) : blank;
        main_menu_about_line display = { lines[i].attr, text };
        byte attrs[160];
        int length = MIN((int)strlen(text), (int)sizeof(attrs));

        main_menu_about_semantic_attrs(i, &display, attrs,
            (int)sizeof(attrs));
        if (!lines[i].text[0])
            attrs[0] = TERM_WHITE;
        sdl_character_sheet_screen_add_book_paragraph_styled(text, attrs,
            length);
    }
    sdl_character_sheet_screen_commit_book();
}

static bool main_menu_mobile_book_wait(void)
{
    bool saved_hide_cursor = hide_cursor;
    bool completed = false;
    hide_cursor = true;
    while (1)
    {
        int clicked = 0, action = UI_MENU_CLICK_PRIMARY;
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        int key = inkey();
        if (ui_menu_click_take_action(&clicked, &action))
        {
            ui_menu_click_clear();
            if (action == UI_MENU_CLICK_HOVER) continue;
            if (clicked == SDL_SELECT_CLICK_CLOSE) { completed = true; break; }
            if (clicked == SDL_SELECT_CLICK_PAGE_PREV) key = '4';
            else if (clicked == SDL_SELECT_CLICK_PAGE_NEXT) key = '6';
            else continue;
        }
        if (key == UI_MENU_CLICK_WAKE_KEY) continue;
        key = steamdeck_menu_key(key, '4', '6');
        if (sdl_character_sheet_screen_page_turning()) continue;
        if (key == ESCAPE || key == 'q' || key == 'Q') break;
        int page = sdl_character_sheet_screen_select_page();
        int count = sdl_character_sheet_screen_select_page_count();
        if (key == '4' && page > 0)
            sdl_character_sheet_screen_begin_page_turn(-1);
        else if (key == '8' || key == 'k')
            (void)sdl_character_sheet_screen_scroll_book(-1);
        else if (key == '2' || key == 'j')
            (void)sdl_character_sheet_screen_scroll_book(1);
        else if (key == '6' || key == ' ' || key == '\r' || key == '\n')
        {
            if (page < count - 1) sdl_character_sheet_screen_begin_page_turn(1);
            else { completed = true; break; }
        }
    }
    hide_cursor = saved_hide_cursor;
    sdl_character_sheet_screen_hide();
    ui_menu_click_clear();
    return completed;
}

static bool main_menu_about_semantic(const main_menu_about_line* lines)
{
    main_menu_about_semantic_build(lines);
    if (!sdl_character_sheet_screen_active())
        return false;
    (void)main_menu_mobile_book_wait();
    return true;
}

static void main_menu_about(void)
{
    int wid, hgt;
    int menu_w;
    int box_w;
    int box_left;
    int text_indent;
    int wrap_right;
    int body_rows;
    int row_top;
    int row;
    char ch;
    bool saved_hide_cursor;
    bool terminal_scale_pushed = false;
    static const main_menu_about_line about_lines[] = {
        { TERM_WHITE, "Sil-More is an evolution of SilQ, a famous roguelike" },
        { TERM_WHITE, "taking place in the First Age of Beleriand." },
        { TERM_WHITE, "" },
        { TERM_WHITE, "Developers: k0rtess and sinefabula." },
        { TERM_WHITE, "Gamedesigner: k0rtess." },
        { TERM_WHITE, "Tileset: MicroChasm." },
        { TERM_WHITE, "Main music theme: sinefabula." },
        { TERM_WHITE, "Ambient music theme: West Wind." },
        { TERM_WHITE, "Logo: sinefabula." },
        { TERM_WHITE, "" },
        { TERM_WHITE, "Our love to Maedhros aka Carcharos for playing so much," },
        { TERM_WHITE, "finding those pescy bugs and giving cool ideas." },
        { TERM_L_BLUE, "Special thanks to original Sil and SilQ" },
        { TERM_L_BLUE, "developers: half, Scatha and Quirk." },
        { TERM_WHITE, "" },
        { TERM_WHITE, "Honorable mentions:" },
        { TERM_WHITE, "Sound: Kenney, qubodup, TomMusic, LeoHPaz." },
        { TERM_WHITE, "Walls: Wolffius, Pine Druid, Backterria, Ninjikin." },
        { TERM_WHITE, "" },
        { TERM_L_RED, "And our deep love to Tolkien and his timeless creations." },
        { TERM_WHITE, "" },
        { 0, NULL }
    };

    if (p_ptr && p_ptr->playing)
        sdl_music_play_death();

    screen_save();
    screen_push_supporting_panes_hidden();

    if (main_menu_about_semantic(about_lines))
        goto about_cleanup;

    /* Renderer-less fallback for tests and non-SDL emergency paths. */
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_ABOUT);
    terminal_scale_pushed = true;

about_font_redraw:
    Term_get_size(&wid, &hgt);
    if (wid < 1)
        wid = 80;
    if (hgt < 1)
        hgt = 24;

    menu_w = main_menu_calc_width();
    box_w = MIN(MAX(menu_w + 24, 68), 76);
    if (box_w > (wid > 2 ? wid - 2 : wid))
        box_w = (wid > 2) ? (wid - 2) : wid;
    if (box_w < 1)
        box_w = 1;

    box_left = (wid - box_w) / 2;
    if (box_left < 0)
        box_left = 0;

    text_indent = box_left + 2;
    wrap_right = box_left + box_w - 1;

    Term_clear();

    {
        int line_count = 0;
        bool blank_visible[sizeof(about_lines) / sizeof(about_lines[0])] = { false };
        int max_body_rows;

        while (about_lines[line_count].text)
            line_count++;

        for (int i = 0; i < line_count; i++)
            blank_visible[i] = true;

        body_rows = main_menu_about_count_rows(text_indent, wrap_right,
            about_lines, blank_visible);

        max_body_rows = (hgt > 2) ? (hgt - 2) : 0;
        while ((body_rows > max_body_rows)
            && main_menu_about_drop_bottom_blank(blank_visible, about_lines,
                line_count))
        {
            body_rows -= 1;
        }

        row_top = (hgt > body_rows + 2) ? 1 : 0;

        {
            int panel_h = body_rows + 2;
            if (panel_h > hgt - row_top)
                panel_h = hgt - row_top;
            for (int i = 0; i < panel_h; i++)
            {
                int y = row_top + i;
                if (y >= 0 && y < hgt)
                    Term_erase(box_left, y, box_w);
            }
        }

        {
            cptr title = ui_text("About Sil-More");
            int title_x = box_left + MAX((box_w - utf8_display_width_n(title, (int)strlen(title))) / 2 - 2, 0);
            Term_putstr(title_x, row_top, -1, TERM_YELLOW, title);
        }

        row = row_top + 1;
        for (int i = 0; i < line_count; i++)
        {
            cptr text = ui_text(about_lines[i].text);

            if (!text[0])
            {
                if (blank_visible[i])
                    row++;
                continue;
            }

            main_menu_about_draw_line(row, text_indent, wrap_right,
                about_lines[i].attr, text);

            if (i == 0)
            {
                static const main_menu_about_span intro_label_spans[] = {
                    { TERM_VIOLET, "Sil-More" },
                    { TERM_WHITE, " is an evolution of " },
                    { TERM_L_BLUE, "SilQ" },
                    { TERM_WHITE, ", a famous roguelike" },
                };
                main_menu_about_draw_spans(row, text_indent, wrap_right,
                    intro_label_spans,
                    (int)(sizeof(intro_label_spans)
                        / sizeof(intro_label_spans[0])));
            }
            else if ((i >= 3) && (i <= 8))
            {
                static const main_menu_about_span label_spans[][2] = {
                    {
                        { TERM_YELLOW, "Developers:" },
                        { TERM_WHITE, " k0rtess and sinefabula." },
                    },
                    {
                        { TERM_YELLOW, "Gamedesigner:" },
                        { TERM_WHITE, " k0rtess." },
                    },
                    {
                        { TERM_YELLOW, "Tileset:" },
                        { TERM_WHITE, " MicroChasm." },
                    },
                    {
                        { TERM_YELLOW, "Main music theme:" },
                        { TERM_WHITE, " sinefabula." },
                    },
                    {
                        { TERM_YELLOW, "Ambient music theme:" },
                        { TERM_WHITE, " West Wind." },
                    },
                    {
                        { TERM_YELLOW, "Logo:" },
                        { TERM_WHITE, " sinefabula." },
                    },
                };
                int label_index = i - 3;
                main_menu_about_draw_spans(row, text_indent, wrap_right,
                    label_spans[label_index], 2);
            }
            else if (i == 15)
            {
                static const main_menu_about_span mentions_spans[] = {
                    { TERM_YELLOW, "Honorable mentions:" },
                };
                main_menu_about_draw_spans(row, text_indent, wrap_right,
                    mentions_spans, 1);
            }

            row += count_wrapped_lines(text, wrap_right, text_indent);
        }
    }

    if (row >= hgt)
        row = hgt - 1;

    if (steamdeck_controls_active())
    {
        char back_label[16];
        char prompt_buf[48];

        controller_prompt_label(steamdeck_back_key(), "B", back_label,
            sizeof(back_label));
        SDL_utf8strlcpy(prompt_buf, format(ui_text("[%s] return"), back_label),
            sizeof(prompt_buf));
        Term_putstr(text_indent, row, -1, TERM_L_WHITE, prompt_buf);
    }
    else
    {
        Term_putstr(text_indent, row, -1, TERM_L_WHITE,
            ui_text("[Press any key to return]"));
    }
    Term_fresh();

    flush();
    saved_hide_cursor = hide_cursor;
    hide_cursor = true;
    ch = inkey();
    hide_cursor = saved_hide_cursor;
    if (ch == UI_MENU_CLICK_WAKE_KEY)
        goto about_font_redraw;
    (void)ch;

about_cleanup:
    if (terminal_scale_pushed)
        sdl_pop_terminal_menu_scale();
    screen_pop_supporting_panes_hidden();
    screen_load();

    /* Font changes can clip the saved terminal grid. Repair the restored
     * gameplay view before publishing it, while leaving nested owners alone. */
    if (character_generated && character_dungeon && !character_icky)
    {
        p_ptr->redraw |= PR_MAP | PR_BASIC | PR_EXTRA;
        handle_stuff();
    }
    Term_fresh();

    if (p_ptr && p_ptr->playing)
        sdl_music_stop_main();
}

static hint_quest_page do_cmd_hint_messages(bool* out_pending_look,
    int* out_look_y,
    int* out_look_x, bool* out_pending_map, int* out_map_y,
    int* out_map_x);
static hint_quest_page do_cmd_thrall_quests(bool* out_pending_look,
    int* out_look_y, int* out_look_x, bool* out_pending_map,
    int* out_map_y, int* out_map_x);

static void do_cmd_log_history_menu(void)
{
    do_cmd_messages_with_filter(LOG_HISTORY_FILTER_ALL);
}

enum {
    LOG_HISTORY_CLICK_FILTER_ALL = -20001,
    LOG_HISTORY_CLICK_FILTER_MESSAGES = -20002,
    LOG_HISTORY_CLICK_FILTER_COMBAT = -20003,
    LOG_HISTORY_CLICK_FILTER_NOTES = -20004
};

#define LOG_HISTORY_PREV_FILTER_KEY '['
#define LOG_HISTORY_NEXT_FILTER_KEY ']'

typedef enum log_history_entry_kind
{
    LOG_HISTORY_ENTRY_MESSAGE,
    LOG_HISTORY_ENTRY_COMBAT
} log_history_entry_kind;

typedef struct log_history_entry
{
    log_history_entry_kind kind;
    u32b sequence;
    int tie_breaker;
    s16b message_age;
    int history_idx;
    int roll_idx;
    combat_roll* roll;
} log_history_entry;

#define LOG_HISTORY_MAX_ENTRIES \
    (MESSAGE_MAX + ((MAX_COMBAT_HISTORY + 1) * MAX_COMBAT_ROLLS))

static log_history_entry log_history_entries[LOG_HISTORY_MAX_ENTRIES];
static bool log_history_grid;

static int log_history_clamp_filter(int filter)
{
    if ((filter < LOG_HISTORY_FILTER_ALL)
        || (filter > LOG_HISTORY_FILTER_NOTES))
    {
        return LOG_HISTORY_FILTER_ALL;
    }

    return filter;
}

static cptr log_history_filter_label(int filter)
{
    switch (filter)
    {
    case LOG_HISTORY_FILTER_MESSAGES:
        return ui_text("Log");
    case LOG_HISTORY_FILTER_COMBAT:
        return ui_text("Combat");
    case LOG_HISTORY_FILTER_NOTES:
        return ui_text("Notes");
    default:
        return ui_text("All");
    }
}

static bool log_history_filter_includes_messages(int filter)
{
    return (filter == LOG_HISTORY_FILTER_ALL)
        || (filter == LOG_HISTORY_FILTER_MESSAGES);
}

static bool log_history_filter_includes_combat(int filter)
{
    return (filter == LOG_HISTORY_FILTER_ALL)
        || (filter == LOG_HISTORY_FILTER_COMBAT);
}

static int log_history_click_to_filter(int click_choice)
{
    switch (click_choice)
    {
    case LOG_HISTORY_CLICK_FILTER_MESSAGES:
        return LOG_HISTORY_FILTER_MESSAGES;
    case LOG_HISTORY_CLICK_FILTER_COMBAT:
        return LOG_HISTORY_FILTER_COMBAT;
    case LOG_HISTORY_CLICK_FILTER_NOTES:
        return LOG_HISTORY_FILTER_NOTES;
    default:
        return LOG_HISTORY_FILTER_ALL;
    }
}

static int log_history_filter_to_click(int filter)
{
    switch (filter)
    {
    case LOG_HISTORY_FILTER_MESSAGES:
        return LOG_HISTORY_CLICK_FILTER_MESSAGES;
    case LOG_HISTORY_FILTER_COMBAT:
        return LOG_HISTORY_CLICK_FILTER_COMBAT;
    case LOG_HISTORY_FILTER_NOTES:
        return LOG_HISTORY_CLICK_FILTER_NOTES;
    default:
        return LOG_HISTORY_CLICK_FILTER_ALL;
    }
}

static int log_history_next_filter(int filter)
{
    switch (filter)
    {
    case LOG_HISTORY_FILTER_ALL:
        return LOG_HISTORY_FILTER_MESSAGES;
    case LOG_HISTORY_FILTER_MESSAGES:
        return LOG_HISTORY_FILTER_COMBAT;
    case LOG_HISTORY_FILTER_COMBAT:
        return LOG_HISTORY_FILTER_NOTES;
    default:
        return LOG_HISTORY_FILTER_ALL;
    }
}

static int log_history_previous_filter(int filter)
{
    switch (filter)
    {
    case LOG_HISTORY_FILTER_ALL:
        return LOG_HISTORY_FILTER_NOTES;
    case LOG_HISTORY_FILTER_MESSAGES:
        return LOG_HISTORY_FILTER_ALL;
    case LOG_HISTORY_FILTER_COMBAT:
        return LOG_HISTORY_FILTER_MESSAGES;
    default:
        return LOG_HISTORY_FILTER_COMBAT;
    }
}

static int log_history_entry_compare_newest_first(const void* a, const void* b)
{
    const log_history_entry* entry_a = (const log_history_entry*)a;
    const log_history_entry* entry_b = (const log_history_entry*)b;

    if (entry_a->sequence < entry_b->sequence)
        return 1;
    if (entry_a->sequence > entry_b->sequence)
        return -1;

    if (entry_a->tie_breaker < entry_b->tie_breaker)
        return 1;
    if (entry_a->tie_breaker > entry_b->tie_breaker)
        return -1;

    return (int)entry_a->kind - (int)entry_b->kind;
}

static int log_history_collect_entries(log_history_entry* entries,
    int max_entries, int filter)
{
    int count = 0;

    if (log_history_filter_includes_messages(filter))
    {
        s16b num = message_num();

        for (s16b age = 0; (age < num) && (count < max_entries); age++)
        {
            entries[count].kind = LOG_HISTORY_ENTRY_MESSAGE;
            entries[count].sequence = message_sequence(age);
            if (entries[count].sequence == 0)
                entries[count].sequence = (u32b)(num - age);
            entries[count].tie_breaker = num - age;
            entries[count].message_age = age;
            entries[count].history_idx = -1;
            entries[count].roll_idx = -1;
            entries[count].roll = NULL;
            count++;
        }
    }

    if (log_history_filter_includes_combat(filter))
    {
        for (int r = 0; (r < combat_number) && (count < max_entries)
             && (r < MAX_COMBAT_ROLLS); r++)
        {
            combat_roll* roll = &combat_rolls[0][r];

            if (roll->att_type == COMBAT_ROLL_NONE)
                continue;

            entries[count].kind = LOG_HISTORY_ENTRY_COMBAT;
            entries[count].sequence = roll->sequence;
            if (entries[count].sequence == 0)
                entries[count].sequence = (u32b)turn;
            entries[count].tie_breaker = r;
            entries[count].message_age = -1;
            entries[count].history_idx = -1;
            entries[count].roll_idx = r;
            entries[count].roll = roll;
            count++;
        }

        for (int h = 0; (h < combat_history_count) && (count < max_entries);
             h++)
        {
            int hist_idx =
                (combat_history_head - h + MAX_COMBAT_HISTORY)
                % MAX_COMBAT_HISTORY;
            combat_history_round* round = &combat_history[hist_idx];
            int rolls = round->num_rolls;

            if (rolls > MAX_COMBAT_ROLLS)
                rolls = MAX_COMBAT_ROLLS;

            for (int r = 0; (r < rolls) && (count < max_entries); r++)
            {
                combat_roll* roll = &round->rolls[r];

                if (roll->att_type == COMBAT_ROLL_NONE)
                    continue;

                entries[count].kind = LOG_HISTORY_ENTRY_COMBAT;
                entries[count].sequence = roll->sequence;
                if (entries[count].sequence == 0)
                    entries[count].sequence = (u32b)round->turn_count;
                entries[count].tie_breaker = r;
                entries[count].message_age = -1;
                entries[count].history_idx = hist_idx;
                entries[count].roll_idx = r;
                entries[count].roll = roll;
                count++;
            }
        }
    }

    qsort(entries, count, sizeof(log_history_entry),
        log_history_entry_compare_newest_first);

    return count;
}

typedef struct log_history_note_line
{
    const char* text;
    int len;
} log_history_note_line;

#define LOG_HISTORY_MAX_NOTE_LINES 4096

static log_history_note_line log_history_note_lines[LOG_HISTORY_MAX_NOTE_LINES];

/*
 * Split the player's notes file into displayable lines in chronological order
 * (the character header first, then notes oldest-to-newest).  Unlike the
 * message/combat log this is read top-down like a document, so the lines are
 * kept in buffer order. The viewer owns its localized copy until closed.
 */
static int log_history_collect_notes(cptr journal)
{
    int count = 0;
    const char* line = journal ? journal : notes_buffer;
    const char* p = line;

    for (;; p++)
    {
        if (*p == '\n' || *p == '\0')
        {
            int len = (int)(p - line);

            if (len > 0 && count < LOG_HISTORY_MAX_NOTE_LINES)
            {
                log_history_note_lines[count].text = line;
                log_history_note_lines[count].len = len;
                count++;
            }
            if (*p == '\0')
                break;
            line = p + 1;
        }
    }

    return count;
}

static int log_history_draw_filter(int row, int col, cptr label, int filter,
    int active_filter, int hover_filter, bool compact)
{
    char token[32];
    int click_choice = log_history_filter_to_click(filter);
    byte attr = TERM_YELLOW;

    if (compact)
    {
        SDL_strlcpy(token, label, sizeof(token));
        if (filter == active_filter)
            attr = TERM_L_GREEN;
    }
    else if (filter == active_filter)
        strnfmt(token, sizeof(token), "[%s]", label);
    else
        strnfmt(token, sizeof(token), " %s ", label);

    if (hover_filter == filter)
        attr = TERM_YELLOW + TERM_SHADE;

    Term_putstr(col, row, -1, attr, token);
    ui_menu_click_add(click_choice, col, row, (int)strlen(token));

    return col + (int)strlen(token) + 1;
}

typedef struct log_history_filter_control {
    cptr label;
    int filter;
    int row;
    int col;
} log_history_filter_control;

static int log_history_filter_layout(int term_wid,
    log_history_filter_control controls[4])
{
    const log_history_filter_control defaults[4] = {
        {ui_text("All"), LOG_HISTORY_FILTER_ALL, 0, 0},
        {ui_text("Log"), LOG_HISTORY_FILTER_MESSAGES, 0, 0},
        {ui_text("Combat"), LOG_HISTORY_FILTER_COMBAT, 0, 0},
        {ui_text("Notes"), LOG_HISTORY_FILTER_NOTES, 0, 0}
    };
    int row = 1;
    int prefix_width = (int)strlen(ui_text("Filter: "));
    int col;
    int ignored_wid, hgt;
    Term_get_size(&ignored_wid, &hgt);
    int prompt_row = hgt - 1 - sdl_touch_menu_button_reserved_rows();

    if (term_wid < 1)
        term_wid = 80;
    for (int compact = 0; compact < 2; compact++)
    {
        row = compact ? 0 : 1;
        col = compact ? 0 : prefix_width;
        for (int i = 0; i < 4; i++)
        {
            /* The grid and click spans advance by the bytes Term_putstr stores. */
            int width = (int)strlen(defaults[i].label) + (compact ? 0 : 2);
            int available = term_wid;
#ifdef USE_SDL
            available = sdl_menu_font_button_available_columns(row, term_wid);
#endif
            if (col + width > available)
            {
                row++;
                col = 0;
            }
            controls[i] = defaults[i];
            controls[i].row = row;
            controls[i].col = col;
            col += width + 1;
        }
        /* Keep the title and prefix unless removing them is necessary to
         * leave a summary row and at least one body row above the prompt. */
        if (row + 2 < prompt_row)
            break;
    }
    return row;
}

static void log_history_draw_filters(int active_filter, int hover_filter,
    int term_wid)
{
    log_history_filter_control controls[4];
    int last_row = log_history_filter_layout(term_wid, controls);

    bool compact = controls[0].row == 0;
    for (int row = 0; row <= last_row; row++)
        Term_erase(0, row, 255);

    if (!compact)
    {
        Term_putstr(0, 0, term_wid, TERM_L_WHITE + TERM_SHADE, ui_text("Logs"));
        Term_putstr(0, 1, -1, TERM_WHITE, ui_text("Filter: "));
    }
    for (int i = 0; i < 4; i++)
        (void)log_history_draw_filter(controls[i].row, controls[i].col,
            controls[i].label, controls[i].filter, active_filter, hover_filter,
            compact);
}

static bool log_history_filter_key(char ch)
{
    return (ch == 'e') || (ch == 'E') || (ch == 'i') || (ch == 'I')
        || (ch == '\t') || (ch == 'f') || (ch == 'F');
}

/* Keep the overlay's text, colors and sprites together while wrapping.  The
 * printable placeholders reserve sprite cells without treating tile bytes as
 * text.  Search descriptions are separate from this display representation. */
typedef struct log_history_combat_line
{
    char text[256];
    byte attrs[256];
    char icons[256];
    bool is_tile[256];
} log_history_combat_line;

static void log_history_build_combat_line(const combat_roll* roll,
    log_history_combat_line* line)
{
    combat_roll_token tokens[COMBAT_ROLL_MAX_TOKENS];
    int count = combat_roll_emit_tokens(roll, tokens, N_ELEMENTS(tokens));
    int tile_width = use_bigtile && !graphics_are_ascii() ? 2 : 1;
    int col = 0;

    memset(line, 0, sizeof(*line));
    for (int i = 0; i < count; i++)
    {
        const combat_roll_token* token = &tokens[i];
        int width = token->is_tile ? tile_width : (int)strlen(token->text);

        if (col + width >= (int)sizeof(line->text))
            break;
        if (token->is_tile)
        {
            memset(line->text + col, '?', tile_width);
            line->attrs[col] = token->attr;
            line->icons[col] = token->tile_char;
            line->is_tile[col] = true;
            if (tile_width > 1)
                line->attrs[col + 1] = 255;
        }
        else
        {
            memcpy(line->text + col, token->text, width);
            memset(line->attrs + col, token->attr, width);
        }
        col += width;
    }
}

static void log_history_draw_combat_span(const log_history_combat_line* line,
    int start, int length, int row, int offset, cptr highlight)
{
    int tile_width = use_bigtile && !graphics_are_ascii() ? 2 : 1;
    int highlight_len = highlight ? (int)strlen(highlight) : 0;
    int highlight_end = 0;
    int wid, hgt;

    Term_get_size(&wid, &hgt);
    if (row < 0 || row >= hgt)
        return;

    for (int pos = 0; pos < start + length; pos++)
    {
        int col = pos - start - offset;
        if (highlight_len && !strncmp(line->text + pos, highlight, highlight_len))
            highlight_end = pos + highlight_len;
        if (pos < start)
            continue;

        if (line->is_tile[pos])
        {
            /* A sprite and its double-width continuation stay together. */
            if (col >= 0 && col + tile_width <= wid
                && pos + tile_width <= start + length)
            {
                byte attr = line->attrs[pos];
                char chr = line->icons[pos];
                Term_queue_char(col, row, attr, chr, 0, 0);
                if (tile_width > 1)
                {
                    bool graphical = (attr & 0x80) && ((byte)chr & 0x80);
                    Term_queue_char(col + 1, row,
                        graphical ? 255 : TERM_WHITE,
                        graphical ? -1 : ' ', 0, 0);
                }
            }
            pos += tile_width - 1;
        }
        else if (line->attrs[pos] != 255 && col >= 0 && col < wid)
        {
            byte attr = pos < highlight_end ? TERM_YELLOW : line->attrs[pos];
            Term_queue_char(col, row, attr, line->text[pos], 0, 0);
        }
    }
}

static void log_history_format_damage_dice(const combat_roll* roll,
    char* buf, size_t buflen)
{
    bool first = roll->dd > 0 && roll->ds > 0;
    bool second = roll->dd2 > 0 && roll->ds2 > 0;

    if (first && second)
        strnfmt(buf, buflen, "(%dd%d+%dd%d)", roll->dd, roll->ds,
            roll->dd2, roll->ds2);
    else if (second)
        strnfmt(buf, buflen, "(%dd%d)", roll->dd2, roll->ds2);
    else
        strnfmt(buf, buflen, "(%dd%d)", roll->dd, roll->ds);
}

static void log_history_draw_combat_entry(const log_history_entry* entry,
    int row, int offset)
{
    log_history_combat_line line;

    log_history_build_combat_line(entry->roll, &line);
    log_history_draw_combat_span(&line, 0, (int)strlen(line.text), row, offset,
        NULL);
}

static void log_history_entry_search_text(const log_history_entry* entry,
    char* out, size_t out_sz)
{
    if (entry->kind == LOG_HISTORY_ENTRY_MESSAGE)
    {
        SDL_utf8strlcpy(out, ui_render_text(message_str(entry->message_age)), out_sz);
    }
    else
    {
        combat_roll* roll = entry->roll;
        int net_att = roll->att_roll + roll->att - roll->evn_roll - roll->evn;
        int net_dam = roll->dam - roll->prot;
        char dice[48];
        char attacker[3] = { '?', '\0', '\0' };
        char defender[3] = { '?', '\0', '\0' };

        /* Keep graphical sprite indices out of searchable text. */
        if (!(roll->attacker_attr & 0x80)
            && !((byte)roll->attacker_char & 0x80))
            attacker[0] = roll->attacker_char;
        if (!(roll->defender_attr & 0x80)
            && !((byte)roll->defender_char & 0x80))
            defender[0] = roll->defender_char;
        if (use_bigtile && !graphics_are_ascii())
        {
            attacker[1] = '?';
            defender[1] = '?';
        }

        if (net_dam < 0)
            net_dam = 0;

        log_history_format_damage_dice(roll, dice, sizeof(dice));
        strnfmt(out, out_sz,
            "Combat %s to %s att %+d hit %d evn %+d damage %s net %d "
            "protection %d",
            attacker, defender, roll->att, net_att,
            roll->evn, dice, net_dam, roll->prot);
    }
}

static void log_history_wrapped_entry_text(int filter, int idx, char* out,
    size_t out_sz, byte* attr)
{
    if (!out || out_sz == 0 || !attr)
        return;

    out[0] = '\0';
    *attr = TERM_WHITE;

    if (filter == LOG_HISTORY_FILTER_NOTES)
    {
        const log_history_note_line* nl = &log_history_note_lines[idx];
        int len = utf8_safe_prefix_len(nl->text, MIN(nl->len, (int)out_sz - 1));

        memcpy(out, nl->text, len);
        out[len] = '\0';
        return;
    }

    if (log_history_entries[idx].kind == LOG_HISTORY_ENTRY_MESSAGE)
    {
        s16b age = log_history_entries[idx].message_age;

        SDL_utf8strlcpy(out, ui_render_text(message_str(age)), out_sz);
        *attr = message_color(age);
        return;
    }

    log_history_combat_line line;
    log_history_build_combat_line(log_history_entries[idx].roll, &line);
    SDL_strlcpy(out, line.text, out_sz);
}

static bool log_history_wrap_next(cptr* cursor, int width, char* line,
    size_t size, bool terminal_bytes)
{
    cptr text = *cursor;
    int take = 0, cols = 0, space = -1;
    if (!text || !*text || size < 2) return false;
    width = MAX(1, width - 1);
    while (text[take] && text[take] != '\n')
    {
        int bytes = utf8_sequence_len(text + take);
        /* Combat and the plain terminal store one byte per cell. The SDL
         * menu grid positions prose by displayed columns instead. */
        int cells = terminal_bytes ? bytes : utf8_display_width_n(text + take, bytes);
        if (cols + cells > width) break;
        if (text[take] == ' ') space = take;
        take += bytes;
        cols += cells;
    }
    if (text[take] && text[take] != '\n' && text[take] != ' ')
    {
        /* A turn and depth may be the only spaces in an entire note.
         * Keep its first words on that row whenever they fit. */
        if (!terminal_bytes)
            take = utf8_wrap_boundary(text, (int)strlen(text), take, space);
        else if (space > 0)
            take = space;
    }
    if (!take && text[take] != '\n') take = utf8_sequence_len(text);
    int copy = MIN(take, (int)size - 1);
    copy = utf8_safe_prefix_len(text, copy);
    memcpy(line, text, copy);
    line[copy] = '\0';
    text += take;
    if (*text == '\n') ++text;
    else while (*text == ' ') ++text;
    *cursor = text;
    return true;
}

static int log_history_wrapped_entry_rows(int filter, int idx, int width)
{
    char text[1024];
    byte attr;

    log_history_wrapped_entry_text(filter, idx, text, sizeof(text), &attr);
    cptr cursor = text;
    char line[1024];
    int rows = 0;
    bool combat = filter != LOG_HISTORY_FILTER_NOTES
        && log_history_entries[idx].kind == LOG_HISTORY_ENTRY_COMBAT;
    while (log_history_wrap_next(&cursor, width, line, sizeof(line),
            combat || !log_history_grid))
        ++rows;
    return MAX(rows, 1);
}

/* Draw a span of an already measured row. Passing it through text_out_to_screen()
 * would wrap UTF-8 a second time by bytes and erase adjacent entries. */
static int log_history_draw_wrapped_text(int row, int col, byte attr,
    cptr text, int length)
{
#ifdef USE_SDL
    if (log_history_grid && utf8_has_non_ascii_n(text, length))
    {
        while (length > 0)
        {
            char run[256];
            int len = utf8_safe_prefix_len(text, MIN(length, (int)sizeof(run) - 1));
            if (!len) break;
            memcpy(run, text, len);
            run[len] = '\0';
            if (!sdl_menu_grid_text_add(col, row, attr, run))
                Term_queue_chars(col, row, len, attr, run);
            col += utf8_display_width_n(run, len);
            text += len;
            length -= len;
        }
        return col;
    }
#endif
    Term_queue_chars(col, row, length, attr, text);
    return col + length;
}

static void log_history_draw_wrapped_combat(const log_history_entry* entry,
    int row, int width, cptr highlight, int first_line, int max_rows)
{
    log_history_combat_line line;
    char wrapped[256];
    int index = 0;
    int drawn = 0;

    log_history_build_combat_line(entry->roll, &line);
    cptr cursor = line.text;
    while (drawn < max_rows)
    {
        int start = (int)(cursor - line.text);
        if (!log_history_wrap_next(&cursor, width, wrapped, sizeof(wrapped), true))
            break;
        if (index++ < first_line)
            continue;

        log_history_draw_combat_span(&line, start, (int)strlen(wrapped),
            row + drawn, 0, highlight);
        drawn++;
    }
}

static int log_history_wrapped_last_page_start(int filter, int count,
    int width, int available_rows)
{
    int top = count;
    int used_rows = 0;

    while (top > 0)
    {
        int rows = log_history_wrapped_entry_rows(filter, top - 1, width);

        if (used_rows > 0 && used_rows + rows > available_rows)
            break;
        top--;
        used_rows += rows;
        if (used_rows >= available_rows)
            break;
    }

    return top;
}

static bool hint_quest_tab_key(char ch)
{
    return (ch == '\t');
}

static hint_quest_page hint_quest_adjacent_page(hint_quest_page page,
    int direction)
{
    if (direction < 0)
    {
        if (page == HINT_QUEST_PAGE_HINTS)
            return HINT_QUEST_PAGE_THRALLS;
        return (hint_quest_page)(page - 1);
    }

    if (page == HINT_QUEST_PAGE_THRALLS)
        return HINT_QUEST_PAGE_HINTS;
    return (hint_quest_page)(page + 1);
}

static bool hint_quest_handle_tab_navigation(char ch, bool* tabs_focus,
    bool can_focus_tabs, hint_quest_page current_page,
    hint_quest_page* next_page)
{
    int d = target_dir(ch);

    if (!tabs_focus || !next_page)
        return false;

    if (!*tabs_focus)
    {
        if (can_focus_tabs && d && !ddx[d] && (ddy[d] < 0))
        {
            *tabs_focus = true;
            return true;
        }

        return false;
    }

    if (d)
    {
        if (ddx[d])
        {
            *next_page = hint_quest_adjacent_page(current_page, ddx[d]);
            return true;
        }
        if (ddy[d] > 0)
        {
            *tabs_focus = false;
            return true;
        }
        if (ddy[d] < 0)
            return true;
    }

    return false;
}

static void do_cmd_hint_quest_menu(hint_quest_page initial_page,
    bool* out_pending_look, int* out_look_y, int* out_look_x,
    bool* out_pending_map, int* out_map_y, int* out_map_x)
{
    hint_quest_page page = initial_page;
    bool pending_look = false;
    int look_y = -1;
    int look_x = -1;
    bool pending_map = false;
    int map_y = -1;
    int map_x = -1;

    screen_save();
    screen_push_supporting_panes_hidden();

    while (page != HINT_QUEST_PAGE_EXIT)
    {
        tutorial_game_menu(page == HINT_QUEST_PAGE_QUESTS ? "quests"
            : page == HINT_QUEST_PAGE_THRALLS ? "thralls" : "hints",
            page == HINT_QUEST_PAGE_QUESTS ? "Read your objectives, progress and consequences here."
            : page == HINT_QUEST_PAGE_THRALLS ? "Review encountered thralls and their requests. Read the objective before deciding how to help."
            : "Review messages and tips you have already received. Tabs open Quests and Thralls.");
        if (page == HINT_QUEST_PAGE_QUESTS)
        {
            page = do_cmd_quest_status_page();
        }
        else if (page == HINT_QUEST_PAGE_THRALLS)
        {
            page = do_cmd_thrall_quests(&pending_look, &look_y, &look_x,
                &pending_map, &map_y, &map_x);
        }
        else
        {
            page = do_cmd_hint_messages(&pending_look, &look_y, &look_x,
                &pending_map, &map_y, &map_x);
        }

        if (pending_look || pending_map)
            break;
    }

    sdl_hint_quest_menu_hide();
    screen_pop_supporting_panes_hidden();
    screen_load();

    if (out_pending_look)
        *out_pending_look = pending_look;
    if (out_look_y)
        *out_look_y = look_y;
    if (out_look_x)
        *out_look_x = look_x;
    if (out_pending_map)
        *out_pending_map = pending_map;
    if (out_map_y)
        *out_map_y = map_y;
    if (out_map_x)
        *out_map_x = map_x;
}

/*
 * Explain Blitz mode, then (on confirmation) save the current story game and
 * arm a relaunch into Blitz.  An existing living Blitz character is resumed;
 * otherwise character creation starts a new run.  The current play_game()
 * session is ended via quit_to_menu so the engine comes back up in Blitz mode
 * (see blitz_launch_requested() handling in initial_menu() and close_game()).
 */
static void main_menu_blitz_text_line(int* row, int wrap, byte attr, cptr text)
{
    text = ui_text(text);
    Term_gotoxy(2, *row);
    text_out_c(attr, text);
    *row += count_wrapped_lines(text, wrap, 2) + 1;
}

static void main_menu_blitz_intro_mobile_build(void)
{
    static const main_menu_about_line lines[] = {
        { TERM_L_WHITE, "Blitz is a self-contained run, played entirely apart from your tale." },
        { TERM_WHITE, "Use it to play outside of your metaprogress, or to practise freely: nothing you do in Blitz touches your normal tale, saves or score." },
        { TERM_WHITE, "Blitz keeps its own separate character and score files, so your tale character stays safe and can be resumed at any time." },
        { TERM_WHITE, "If you already have a living Blitz character, it will be resumed." },
        { TERM_SLATE, "Switching to Blitz will save your current tale game first." }
    };
    sdl_character_sheet_screen_begin_book(ui_text("Blitz Mode"));
    sdl_character_sheet_screen_set_book_close_button(true);
    sdl_character_sheet_screen_set_book_close_label("Continue");
    for (size_t i = 0; i < N_ELEMENTS(lines); ++i)
        sdl_character_sheet_screen_add_book_paragraph_colored(ui_text(lines[i].text), lines[i].attr);
    sdl_character_sheet_screen_commit_book();
}

static void log_history_draw_wrapped_slice(int row, int width, byte attr,
    cptr text, cptr highlight, int first_line, int max_rows)
{
    cptr cursor = text;
    int highlight_len = highlight ? (int)strlen(highlight) : 0;
    cptr match = highlight_len ? strstr(text, highlight) : NULL;
    char line[1024];
    int index = 0, drawn = 0;
    while (drawn < max_rows)
    {
        cptr start = cursor;
        if (!log_history_wrap_next(&cursor, width, line, sizeof(line), !log_history_grid))
            break;
        if (index++ < first_line) continue;

        /* Match against the whole entry so a phrase can span wrapped rows. */
        cptr end = start + strlen(line);
        int col = 0;
        while (start < end)
        {
            while (match && match + highlight_len <= start)
                match = strstr(match + highlight_len, highlight);
            bool marked = match && match <= start;
            cptr next = !match ? end : MIN(end, marked ? match + highlight_len : match);
            col = log_history_draw_wrapped_text(row + drawn, col,
                marked ? TERM_YELLOW : attr, start, (int)(next - start));
            start = next;
        }
        ++drawn;
    }
}

static void log_history_layout(int hgt, int* top, int* bottom, int* prompt)
{
    int wid, ignored_hgt;
    log_history_filter_control controls[4];
    Term_get_size(&wid, &ignored_hgt);
    int body_top = log_history_filter_layout(wid, controls) + 2;
    /* Touch actions and menu zoom controls occupy the footer at both font
     * sizes. On non-touch devices the reservation is zero. */
    *prompt = MAX(0, hgt - 1 - sdl_touch_menu_button_reserved_rows());
    *bottom = MAX(0, *prompt - 2);
    *top = body_top;
    if (*bottom < *top) *bottom = *prompt - 1;
}

static bool main_menu_blitz_confirm_mobile(void)
{
    const ui_question_option choices[] = {
        { 'y', ui_text("Yes, save and switch"), TERM_L_GREEN, false },
        { 'n', ui_text("No, return to tale"), TERM_WHITE, false }
    };
    main_menu_blitz_intro_mobile_build();
    if (!main_menu_mobile_book_wait()) return false;
    return ui_question_ask_overlay(ui_text("Switch to Blitz?"),
        ui_text("Save your story game and switch to Blitz now?"),
        choices, N_ELEMENTS(choices), UI_QUESTION_GLOBAL,
        UI_QUESTION_GLOBAL, 1) == 0;
}

static void do_cmd_start_blitz(void)
{
    int wid = 80;
    int hgt = 24;
    int row = 2;
    int wrap;
    bool confirmed;

    if (run_mode_is_blitz())
    {
        msg_print(log_text("You are already playing a Blitz run."));
        return;
    }

    if (!p_ptr || !p_ptr->playing || p_ptr->is_dead
        || death_spectator_active())
    {
        msg_print(log_text("You cannot start a Blitz run right now."));
        return;
    }

    screen_save();
    /* Hide panes BEFORE pushing the menu scale so it is measured from the full
     * screen, matching the inventory/supply menu rather than the smaller
     * window-mode scale. */
    screen_push_supporting_panes_hidden();
    screen_push_touch_pane_hidden();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_BIRTH);

    if (get_sdl_menu_bigger_font() && sdl_touch_only_device_active())
        confirmed = main_menu_blitz_confirm_mobile();
    else
    {
        Term_clear();
        Term_get_size(&wid, &hgt);
        if (wid < 1)
            wid = 80;
        if (hgt < 1)
            hgt = 24;

        wrap = MAX(20, wid - 4);
        c_put_str(TERM_YELLOW, ui_text("Blitz Mode"), row, MAX((wid - (int)strlen(ui_text("Blitz Mode"))) / 2, 0));
        row += 2;

        text_out_hook = text_out_to_screen;
        text_out_wrap = wrap;
        text_out_indent = 2;

        main_menu_blitz_text_line(&row, wrap, TERM_L_WHITE,
            "Blitz is a self-contained run, played entirely apart from your "
            "tale.");
        main_menu_blitz_text_line(&row, wrap, TERM_WHITE,
            "Use it to play outside of your metaprogress, or to practise freely: "
            "nothing you do in Blitz touches your normal tale, saves or score.");
        main_menu_blitz_text_line(&row, wrap, TERM_WHITE,
            "Blitz keeps its own separate character and score files, so your tale "
            "character stays safe and can be resumed at any time.");
        main_menu_blitz_text_line(&row, wrap, TERM_WHITE,
            "If you already have a living Blitz character, it will be resumed.");
        main_menu_blitz_text_line(&row, wrap, TERM_SLATE,
            "Switching to Blitz will save your current tale game first.");

        Term_fresh();
        confirmed = get_check_lower(ui_text("Save your story game and switch to Blitz now? "));
    }

    if (!confirmed)
    {
        sdl_pop_terminal_menu_scale();
        screen_pop_touch_pane_hidden();
        screen_pop_supporting_panes_hidden();
        screen_load();
        return;
    }

    sdl_pop_terminal_menu_scale();
    screen_pop_touch_pane_hidden();
    screen_pop_supporting_panes_hidden();
    screen_load();

    /* Persist the story game before leaving its session. */
    save_game_quietly = true;
    do_cmd_save_game();

    /* Arm the Blitz relaunch and end the current (story) session so the game
     * comes back up directly in Blitz mode. */
    blitz_request_launch();
    p_ptr->quit_to_menu = true;
    p_ptr->playing = false;
    p_ptr->leaving = true;
    (void)Term_flush();
}

static bool do_cmd_main_menu_execute_choice_impl(int actiontype,
    bool* pending_hint_look, int* pending_hint_look_y,
    int* pending_hint_look_x, bool* pending_hint_map,
    int* pending_hint_map_y, int* pending_hint_map_x)
{
    switch (actiontype)
    {
    case MAIN_MENU_CHARACTER: // Character sheet (c)
    {
        do_cmd_character_sheet();
        return true;
    }
    case MAIN_MENU_INVENTORY: // Inventory (i)
    {
        do_cmd_inven_direct();
        return true;
    }
    case MAIN_MENU_SMITHING: // Smithing (f)
    {
        do_cmd_smithing_screen();
        return true;
    }
    case MAIN_MENU_KNOWLEDGE: // Known lore (a)
    {
        do_cmd_knowledge_browser_page(g_knowledge_last_page);
        return true;
    }
    case MAIN_MENU_HINTS_QUESTS: // Hints & Quests (t)
    {
        do_cmd_hint_quest_menu(HINT_QUEST_PAGE_HINTS, pending_hint_look,
            pending_hint_look_y, pending_hint_look_x, pending_hint_map,
            pending_hint_map_y, pending_hint_map_x);
        return true;
    }
    case MAIN_MENU_HALLS_OF_MANDOS: // Halls of Mandos (d)
    {
        log_info("main menu: opening Halls of Mandos view");
        screen_save();
        screen_push_supporting_panes_hidden();
        if (death_spectator_active())
        {
            high_score final_score;
            const char* postmortem_path = score_postmortem_path();

            if (create_score(&final_score) == 0)
            {
                if (postmortem_path[0])
                {
                    show_scores_interactive_highlight_from_file(
                        postmortem_path, &final_score);
                }
                else
                    show_scores_interactive_highlight(&final_score);
            }
            else
                show_scores_interactive();
        }
        else
            show_scores_interactive();
        screen_pop_supporting_panes_hidden();
        screen_load();
        return true;
    }
    case MAIN_MENU_MAP: // Map (m)
    {
        do_cmd_view_map();
        return true;
    }
    case MAIN_MENU_LOG_HISTORY: // Log & combat history (l)
    {
        do_cmd_log_history_menu();
        return true;
    }
    case MAIN_MENU_STORY: // The tale so far (y)
    {
        /* Save screen before showing story */
        screen_save();
        print_story(15, 1);
        /* Load screen after story */
        screen_load();
        return true;
    }
    case MAIN_MENU_STORY_STATS: // Tale statistics (g)
    {
        print_metarun_stats();
        return true;
    }
    case MAIN_MENU_BLITZ: // Blitz (z)
    {
        do_cmd_start_blitz();
        return true;
    }
    case MAIN_MENU_OPTIONS: // Options (o)
    {
        do_cmd_options();
        return true;
    }
    case MAIN_MENU_HELP: // Help (h)
    {
        do_cmd_help_menu();
        return true;
    }
    case MAIN_MENU_TUTORIAL_CARDS: // Tutorial cards (u)
    {
        tutorial_game_archive();
        return true;
    }
    case MAIN_MENU_ABOUT: // About (b)
    {
        main_menu_about();
        return true;
    }
    case MAIN_MENU_ACHIEVEMENTS:
    {
        sil_achievements_show();
        return true;
    }
    case MAIN_MENU_SAVE: // Save (s)
    {
        do_cmd_save_game();
        return true;
    }
    case MAIN_MENU_SAVE_QUIT: // Quit with save (q)
    {
        if (death_spectator_active())
        {
            log_info("main menu: death spectator quit requested");
            death_spectator_request_exit();
            return true;
        }

        log_info("main menu: quit with save requested (playing=%d leaving=%d icky=%d)",
            p_ptr->playing ? 1 : 0, p_ptr->leaving ? 1 : 0,
            character_icky);

        /* Exit the application after the save/score screen. */
        p_ptr->quit_to_menu = false;

        /* Stop accepting normal gameplay/menu input while the quit completes. */
        p_ptr->leaving = true;
        p_ptr->playing = false;
        log_debug("main menu: quit state armed before save (playing=%d leaving=%d quit_to_menu=%d)",
            p_ptr->playing ? 1 : 0, p_ptr->leaving ? 1 : 0,
            p_ptr->quit_to_menu ? 1 : 0);
        (void)Term_flush();

        do_cmd_save_game();
        (void)Term_flush();
        log_debug("main menu: quit save completed (playing=%d leaving=%d saved=%d)",
            p_ptr->playing ? 1 : 0, p_ptr->leaving ? 1 : 0,
            character_saved ? 1 : 0);

        return true;
    }
    case MAIN_MENU_RETURN_GAME: // Return to game (r)
    case -1:
        return true;
    default:
        return false;
    }
}

bool do_cmd_main_menu_execute_choice(int actiontype)
{
    if (!tutorial_game_action_allowed("open-menu", NULL)) return false;
    if (actiontype==MAIN_MENU_BLITZ
        && !tutorial_game_action_allowed("switch-run", NULL)) return false;
    bool pending_hint_look = false;
    int pending_hint_look_y = -1;
    int pending_hint_look_x = -1;
    bool pending_hint_map = false;
    int pending_hint_map_y = -1;
    int pending_hint_map_x = -1;
    bool executed;

    /* Quick Access can execute a main-menu action without opening the SDL
     * menu overlay first.  Context shortcut popups are map-only, so do not
     * carry one into the screen opened by this action. */
    sdl_question_menu_clear_context_hint();

    if (death_spectator_active() && main_menu_choice_is_disabled(actiontype))
    {
        msg_print("You can no longer take that action.");
        return false;
    }

    executed = do_cmd_main_menu_execute_choice_impl(actiontype,
        &pending_hint_look, &pending_hint_look_y, &pending_hint_look_x,
        &pending_hint_map, &pending_hint_map_y, &pending_hint_map_x);

    ui_menu_click_clear();
    ui_scroll_area_clear();

    if (pending_hint_map)
    {
        do_cmd_redraw();
        sdl_minimap_focus(pending_hint_map_y, pending_hint_map_x);
        do_cmd_view_map();
    }
    else if (pending_hint_look)
    {
        do_cmd_redraw();
        do_cmd_look_at(pending_hint_look_y, pending_hint_look_x);
    }

    /* Modal actions can finish inside the outer command wait. Restore local
     * loops now, without requiring the player to spend a turn or move. */
    sdl_sound_update_environment();
    return executed;
}

/*
 * Brings up a menu for choosing some of the game's more abstruse options.
 */
void do_cmd_main_menu(void)
{
    sdl_main_menu_overlay_begin();
}

static bool hint_message_has_source(const hint_message_meta* meta)
{
    return meta && meta->source_y >= 0 && meta->source_x >= 0
        && meta->source_y < p_ptr->cur_map_hgt && meta->source_x < p_ptr->cur_map_wid;
}

typedef enum hint_message_action {
    HINT_MESSAGE_ACTION_NONE = 0,
    HINT_MESSAGE_ACTION_LOOK,
    HINT_MESSAGE_ACTION_MAP,
    HINT_MESSAGE_ACTION_OPEN_HINTS,
    HINT_MESSAGE_ACTION_OPEN_QUESTS,
    HINT_MESSAGE_ACTION_OPEN_THRALLS
} hint_message_action;

enum {
    HINT_MESSAGE_CLICK_TOGGLE_TIPS = -1,
    HINT_MESSAGE_CLICK_BACK = -2,
    HINT_MESSAGE_CLICK_LOOK = -3,
    HINT_MESSAGE_CLICK_MAP = -4,
    HINT_MESSAGE_CLICK_CONTINUE = -5,
    HINT_MESSAGE_CLICK_STORY = -6,
    HINT_MESSAGE_CLICK_ENTRY_BASE = 1000
};

static hint_message_action hint_message_tab_action(int choice)
{
    switch (choice)
    {
    case HINT_QUEST_CLICK_HINTS_TAB:
        return HINT_MESSAGE_ACTION_OPEN_HINTS;
    case HINT_QUEST_CLICK_QUESTS_TAB:
        return HINT_MESSAGE_ACTION_OPEN_QUESTS;
    case HINT_QUEST_CLICK_THRALLS_TAB:
        return HINT_MESSAGE_ACTION_OPEN_THRALLS;
    default:
        return HINT_MESSAGE_ACTION_NONE;
    }
}

static hint_message_action hint_message_controller_tab_action(int ch,
    hint_quest_page current)
{
    if (!steamdeck_controls_active() || (ch != '[' && ch != ']'))
        return HINT_MESSAGE_ACTION_NONE;
    hint_quest_page next = hint_quest_adjacent_page(current, ch == '[' ? -1 : 1);
    return next == HINT_QUEST_PAGE_HINTS ? HINT_MESSAGE_ACTION_OPEN_HINTS
        : next == HINT_QUEST_PAGE_QUESTS ? HINT_MESSAGE_ACTION_OPEN_QUESTS
        : HINT_MESSAGE_ACTION_OPEN_THRALLS;
}

static void hint_message_add_button(int choice, cptr label, byte attr)
{
    cptr button = "";
    if (steamdeck_controls_active())
        switch (choice)
        {
        case HINT_MESSAGE_CLICK_CONTINUE: button = "<A> "; break;
        case HINT_MESSAGE_CLICK_BACK: button = "<B> "; break;
        case HINT_MESSAGE_CLICK_LOOK: button = "<X> "; break;
        case HINT_MESSAGE_CLICK_MAP: button = "<View> "; break;
        case HINT_MESSAGE_CLICK_TOGGLE_TIPS: button = "<Y> "; break;
        case HINT_MESSAGE_CLICK_STORY: button = "<Y> "; break;
        default: break;
        }
    sdl_hint_quest_menu_add_button(choice,
        format("%s%s", button, ui_text(label)), attr);
}

static hint_quest_page hint_message_action_page(hint_message_action action)
{
    switch (action)
    {
    case HINT_MESSAGE_ACTION_OPEN_HINTS:
        return HINT_QUEST_PAGE_HINTS;
    case HINT_MESSAGE_ACTION_OPEN_QUESTS:
        return HINT_QUEST_PAGE_QUESTS;
    case HINT_MESSAGE_ACTION_OPEN_THRALLS:
        return HINT_QUEST_PAGE_THRALLS;
    default:
        return HINT_QUEST_PAGE_EXIT;
    }
}

static void hint_message_open_map_at(int y, int x)
{
    sdl_minimap_focus(y, x);
    do_cmd_view_map();
}

static const char* hint_message_saved_title(int index)
{
    byte line_count = hint_messages_message_line_count(index);
    for (int li = 0; li < line_count; ++li)
    {
        const char* line = hint_messages_message_line(index, li);
        if (line && line[0])
            return line;
    }

    return "";
}

static cptr hint_message_title(int index)
{
    cptr saved = hint_message_saved_title(index);
    if (!prefix(saved, "Hint: ")) return ui_text(saved);
    cptr first = saved + strlen("Hint: ");
    cptr next = strstr(first, " & ");
    if (!next)
        return format(ui_text("Hint: %s"), ui_story_text(first));
    char part[100];
    SDL_strlcpy(part, first, MIN(sizeof(part), (size_t)(next - first) + 1));
    return format(ui_text("Hint: %s & %s"), ui_story_text(part), ui_story_text(next + 3));
}

static bool hint_message_is_skeleton_body_separator(const char* line)
{
    return streq(line, "A second warning follows:")
        || streq(line, "Another line follows:")
        || streq(line, "More scratched below:")
        || streq(line, "Another warning follows:");
}

static void hint_message_body_text(int index, char* out, size_t out_sz)
{
    byte line_count = hint_messages_message_line_count(index);
    bool skipped_title = false;
    char platform_text[2048];

    if (!out || out_sz == 0)
        return;
    out[0] = '\0';

    for (int li = 0; li < line_count; ++li)
    {
        const char* source = hint_messages_message_line(index, li);
        char line[100];
        size_t len;

        if (!source)
            continue;
        while (*source == ' ' || *source == '\t')
            source++;
        strnfmt(line, sizeof(line), "%s", source);
        len = strlen(line);
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\t'))
            line[--len] = '\0';
        if (!line[0])
            continue;

        if (!skipped_title)
        {
            skipped_title = true;
            continue;
        }
        if (out[0])
        {
            SDL_strlcat(out,
                hint_message_is_skeleton_body_separator(line)
                    ? "\n\n" : " ",
                out_sz);
        }
        SDL_strlcat(out, line, out_sz);
    }

    hint_text_for_current_platform(out, platform_text, sizeof(platform_text));
    SDL_strlcpy(out, platform_text, out_sz);
}

static int skeleton_tip_template_count(void)
{
    int count = 0;

    if (!skeleton_note_info || !skeleton_note_text || !z_info)
        return 0;

    for (int i = 0; i < z_info->skeleton_note_max; ++i)
    {
        const skeleton_note_template* tip = &skeleton_note_info[i];

        if (tip->role != SKELETON_NOTE_ROLE_HINT || tip->hint != SKEL_HINT_TIP)
            continue;
        if (tip->weight == 0 || tip->text == 0)
            continue;

        count++;
    }

    return count;
}

static const skeleton_note_template* skeleton_tip_template_by_index(int index)
{
    int seen = 0;

    if (index < 0 || !skeleton_note_info || !skeleton_note_text || !z_info)
        return NULL;

    for (int i = 0; i < z_info->skeleton_note_max; ++i)
    {
        const skeleton_note_template* tip = &skeleton_note_info[i];

        if (tip->role != SKELETON_NOTE_ROLE_HINT || tip->hint != SKEL_HINT_TIP)
            continue;
        if (tip->weight == 0 || tip->text == 0)
            continue;

        if (seen == index)
            return tip;

        seen++;
    }

    return NULL;
}

static bool skeleton_tip_text_by_index(int index, char* buf, size_t buf_sz)
{
    const skeleton_note_template* tip = skeleton_tip_template_by_index(index);
    const char* main_text;
    const char* extra_text = NULL;
    char canonical_text[1024];

    if (!buf || buf_sz == 0)
        return false;

    buf[0] = '\0';

    if (!tip || !skeleton_note_text)
        return false;

    main_text = skeleton_note_text + tip->text;
    if (tip->extra_text)
        extra_text = skeleton_note_text + tip->extra_text;

    if (extra_text && extra_text[0])
    {
        strnfmt(canonical_text, sizeof(canonical_text), "%s %s", main_text,
            extra_text);
    }
    else
    {
        strnfmt(canonical_text, sizeof(canonical_text), "%s", main_text);
    }

    hint_text_for_current_platform(canonical_text, buf, buf_sz);
    return (buf[0] != '\0');
}

static hint_message_action skeleton_tip_show(int index)
{
    char tip_text[1024];
    char ch;
    hint_message_action action = HINT_MESSAGE_ACTION_NONE;

    if (!skeleton_tip_text_by_index(index, tip_text, sizeof(tip_text)))
        return HINT_MESSAGE_ACTION_NONE;

    while (1)
    {
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
        sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_HINTS, "Hints & Quests",
            ui_text("Survival Tip"), true, true, 0);
        sdl_hint_quest_menu_add_contextual_block(tip_text, TERM_WHITE, 0, 0);
        hint_message_add_button(HINT_MESSAGE_CLICK_CONTINUE,
            "Continue", TERM_L_WHITE);
        hint_message_add_button(HINT_MESSAGE_CLICK_BACK, "Back",
            TERM_L_WHITE);
        sdl_hint_quest_menu_finish();
        Term_fresh();

        hide_cursor = true;
        ch = inkey();
        hide_cursor = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;

                action = hint_message_tab_action(clicked_choice);
                break;
            }
            if (ch == UI_MENU_CLICK_WAKE_KEY)
                continue;
        }
        ch = (char)steamdeck_menu_key(ch, 0, 0);
        action = hint_message_controller_tab_action(ch, HINT_QUEST_PAGE_HINTS);
        if (action != HINT_MESSAGE_ACTION_NONE)
            break;
        if (hint_quest_tab_key(ch))
            action = HINT_MESSAGE_ACTION_OPEN_QUESTS;
        break;
    }

    ui_menu_click_clear();
    if (action == HINT_MESSAGE_ACTION_NONE
        || action == HINT_MESSAGE_ACTION_OPEN_HINTS)
    {
        sdl_hint_quest_menu_prepare_leaf_turn(HINT_QUEST_PAGE_HINTS, -1);
    }
    return action;
}

static hint_message_action hint_message_show_internal(int index, int* source_y, int* source_x,
    bool standalone)
{
    char ch;
    char body_text[2048];
    hint_message_meta meta;
    byte stored_line_count;
    hint_message_action action = HINT_MESSAGE_ACTION_NONE;
    bool tutorial;
    bool steamdeck = steamdeck_controls_active();

    hint_messages_ensure_level_state();
    stored_line_count = hint_messages_message_line_count(index);
    if (!stored_line_count)
        return HINT_MESSAGE_ACTION_NONE;

    hint_messages_message_meta(index, &meta);
    hint_message_body_text(index, body_text, sizeof(body_text));
    tutorial = SDL_strcasestr(hint_message_saved_title(index), "Survival Tip")
        || SDL_strcasestr(hint_message_saved_title(index), "Tutorial");
    if (standalone)
        screen_save();

    while (1)
    {
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
        sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_HINTS, "Hints & Quests",
            ui_text("Hint Message"), true, true, 0);
        sdl_hint_quest_menu_add_block(
            hint_message_title(index), TERM_L_WHITE, 0, 0);
        if (tutorial)
        {
            sdl_hint_quest_menu_add_contextual_block(body_text, TERM_WHITE,
                0, 0);
        }
        else
        {
            sdl_hint_quest_menu_add_block(body_text, TERM_WHITE, 0, 0);
        }
        hint_message_add_button(HINT_MESSAGE_CLICK_CONTINUE,
            "Continue", TERM_L_WHITE);
        if (hint_message_has_source(&meta))
        {
            hint_message_add_button(HINT_MESSAGE_CLICK_LOOK, "Look",
                TERM_L_BLUE);
            hint_message_add_button(HINT_MESSAGE_CLICK_MAP, "Map",
                TERM_L_BLUE);
        }
        hint_message_add_button(HINT_MESSAGE_CLICK_BACK, "Back",
            TERM_L_WHITE);
        sdl_hint_quest_menu_finish();
        Term_fresh();

        hide_cursor = true;
        ch = inkey();
        hide_cursor = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;

                action = hint_message_tab_action(clicked_choice);
                if (action != HINT_MESSAGE_ACTION_NONE)
                    break;

                if (clicked_choice == HINT_MESSAGE_CLICK_LOOK
                    && hint_message_has_source(&meta))
                {
                    if (source_y)
                        *source_y = meta.source_y;
                    if (source_x)
                        *source_x = meta.source_x;
                    action = HINT_MESSAGE_ACTION_LOOK;
                    break;
                }

                if (clicked_choice == HINT_MESSAGE_CLICK_MAP
                    && hint_message_has_source(&meta))
                {
                    if (source_y)
                        *source_y = meta.source_y;
                    if (source_x)
                        *source_x = meta.source_x;
                    action = HINT_MESSAGE_ACTION_MAP;
                    break;
                }

                break;
            }
            if (ch == UI_MENU_CLICK_WAKE_KEY)
                continue;
        }
        ch = (char)steamdeck_menu_key(ch, 0, 0);

        action = hint_message_controller_tab_action(ch, HINT_QUEST_PAGE_HINTS);
        if (action != HINT_MESSAGE_ACTION_NONE)
            break;
        if (hint_quest_tab_key(ch))
        {
            action = HINT_MESSAGE_ACTION_OPEN_QUESTS;
            break;
        }

        if (steamdeck && ch == steamdeck_back_key())
            break;

        if ((ch == 'l' || ch == 'L'
                || (steamdeck && ch == steamdeck_alt_action_key()))
            && hint_message_has_source(&meta))
        {
            if (source_y)
                *source_y = meta.source_y;
            if (source_x)
                *source_x = meta.source_x;
            action = HINT_MESSAGE_ACTION_LOOK;
            break;
        }

        if ((ch == 'm' || ch == 'M'
                || (steamdeck && ch == steamdeck_info_key()))
            && hint_message_has_source(&meta))
        {
            if (source_y)
                *source_y = meta.source_y;
            if (source_x)
                *source_x = meta.source_x;
            action = HINT_MESSAGE_ACTION_MAP;
            break;
        }

        break;
    }

    ui_menu_click_clear();
    if (standalone || action == HINT_MESSAGE_ACTION_LOOK
        || action == HINT_MESSAGE_ACTION_MAP)
    {
        sdl_hint_quest_menu_hide();
    }
    else if (action == HINT_MESSAGE_ACTION_NONE
        || action == HINT_MESSAGE_ACTION_OPEN_HINTS)
    {
        sdl_hint_quest_menu_prepare_leaf_turn(HINT_QUEST_PAGE_HINTS, -1);
    }
    if (standalone)
        screen_load();

    return action;
}

void show_hint_message_screen(int index)
{
    int look_y = -1;
    int look_x = -1;
    hint_message_action action;
    hint_quest_page page;

    action = hint_message_show_internal(index, &look_y, &look_x, true);
    page = hint_message_action_page(action);
    if (page != HINT_QUEST_PAGE_EXIT)
    {
        bool pending_look = false;
        bool pending_map = false;
        int pending_y = -1;
        int pending_x = -1;
        int pending_map_y = -1;
        int pending_map_x = -1;

        do_cmd_hint_quest_menu(page, &pending_look, &pending_y, &pending_x,
            &pending_map, &pending_map_y, &pending_map_x);
        if (pending_map)
        {
            action = HINT_MESSAGE_ACTION_MAP;
            look_y = pending_map_y;
            look_x = pending_map_x;
        }
        else if (pending_look)
        {
            action = HINT_MESSAGE_ACTION_LOOK;
            look_y = pending_y;
            look_x = pending_x;
        }
        else
        {
            action = HINT_MESSAGE_ACTION_NONE;
        }
    }

    if (action == HINT_MESSAGE_ACTION_LOOK)
    {
        do_cmd_redraw();
        do_cmd_look_at(look_y, look_x);
    }
    else if (action == HINT_MESSAGE_ACTION_MAP)
    {
        do_cmd_redraw();
        hint_message_open_map_at(look_y, look_x);
    }
}

static void hint_message_pixel_list_text(int index, char* out,
    size_t out_sz)
{
    hint_message_meta meta;

    if (!out || !out_sz)
        return;
    strnfmt(out, out_sz, "%d. %s", index + 1, hint_message_title(index));
    hint_messages_message_meta(index, &meta);
    if (meta.cue_count <= 0)
        return;

    SDL_strlcat(out, "  [", out_sz);
    for (int cue = 0; cue < meta.cue_count; ++cue)
    {
        if (cue > 0)
            SDL_strlcat(out, "; ", out_sz);
        if (meta.cue_dists[cue][0])
            SDL_strlcat(out, hint_message_value(meta.cue_dists[cue]), out_sz);
        if (meta.cue_dists[cue][0] && meta.cue_dirs[cue][0])
            SDL_strlcat(out, " ", out_sz);
        if (meta.cue_dirs[cue][0])
            SDL_strlcat(out, ui_text(meta.cue_dirs[cue]), out_sz);
    }
    SDL_strlcat(out, "]", out_sz);
}

static hint_quest_page do_cmd_hint_messages(bool* out_pending_look,
    int* out_look_y,
    int* out_look_x, bool* out_pending_map, int* out_map_y,
    int* out_map_x)
{
    char ch;
    bool pending_look = false;
    int look_y = -1;
    int look_x = -1;
    bool pending_map = false;
    int map_y = -1;
    int map_x = -1;
    hint_quest_page next_page = HINT_QUEST_PAGE_EXIT;
    bool show_all_tips = false;
    bool tabs_focus = false;
    bool steamdeck = steamdeck_controls_active();

    /* Clear any active banner before opening hint messages */
    if (dismiss_active_narrative_banner()) {
        do_cmd_redraw();
    }

    hint_messages_ensure_level_state();

    int level_n = (int)hint_messages_count_for_save();
    int tip_n = skeleton_tip_template_count();
    int sel = 0;
    show_all_tips = false;

    while (1)
    {
        int n = show_all_tips ? tip_n : level_n;
        char section[128];

        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);

        if (n > 0)
        {
            if (sel < 0)
                sel = 0;
            if (sel >= n)
                sel = n - 1;
        }
        else
        {
            sel = 0;
        }

        strnfmt(section, sizeof(section), ui_text(show_all_tips
                ? "All Tutorial Hints (%d)" : "Hint Messages (%d)"), n);

        sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_HINTS, "Hints & Quests",
            section, true, false,
            n > 0 ? HINT_MESSAGE_CLICK_ENTRY_BASE + sel : 0);

        if (n <= 0)
        {
            sdl_hint_quest_menu_add_block(
                ui_text(show_all_tips ? "No tutorial hints are available."
                    : "You recall no hint messages on this level."),
                TERM_SLATE, 0, 0);
        }
        for (int idx = 0; idx < n; ++idx)
        {
            char entry[1024];

            if (show_all_tips)
            {
                char tip[768];

                if (!skeleton_tip_text_by_index(idx, tip, sizeof(tip)))
                    tip[0] = '\0';
                strnfmt(entry, sizeof(entry), "%d. %s", idx + 1, tip);
            }
            else
                hint_message_pixel_list_text(idx, entry, sizeof(entry));
            if (show_all_tips)
            {
                sdl_hint_quest_menu_add_contextual_block(entry, TERM_WHITE, 0,
                    HINT_MESSAGE_CLICK_ENTRY_BASE + idx);
            }
            else
            {
                sdl_hint_quest_menu_add_block(entry, TERM_WHITE, 0,
                    HINT_MESSAGE_CLICK_ENTRY_BASE + idx);
            }
        }

        if (tip_n > 0)
            hint_message_add_button(HINT_MESSAGE_CLICK_TOGGLE_TIPS,
                show_all_tips ? "Level Hints" : "All Tips", TERM_L_WHITE);
        if (!show_all_tips && n > 0)
        {
            hint_message_meta meta;

            hint_messages_message_meta(sel, &meta);
            if (hint_message_has_source(&meta))
            {
                hint_message_add_button(HINT_MESSAGE_CLICK_LOOK,
                    "Look", TERM_L_BLUE);
                hint_message_add_button(HINT_MESSAGE_CLICK_MAP,
                    "Map", TERM_L_BLUE);
            }
        }
        hint_message_add_button(HINT_MESSAGE_CLICK_BACK, "Back",
            TERM_L_WHITE);
        sdl_hint_quest_menu_finish();

        Term_fresh();
        {
            bool saved_hide_cursor = hide_cursor;

            hide_cursor = true;
            ch = inkey();
            hide_cursor = saved_hide_cursor;
        }
        bool click_generated_command = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if (clicked_choice == HINT_QUEST_CLICK_QUESTS_TAB)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }
                    next_page = HINT_QUEST_PAGE_QUESTS;
                    break;
                }
                else if (clicked_choice == HINT_QUEST_CLICK_THRALLS_TAB)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }
                    next_page = HINT_QUEST_PAGE_THRALLS;
                    break;
                }
                else if (clicked_choice == HINT_QUEST_CLICK_HINTS_TAB)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }
                    continue;
                }
                else if (clicked_choice >= HINT_MESSAGE_CLICK_ENTRY_BASE)
                {
                    int clicked_idx =
                        clicked_choice - HINT_MESSAGE_CLICK_ENTRY_BASE;
                    if (clicked_idx >= 0 && clicked_idx < n)
                    {
                        if (click_action == UI_MENU_CLICK_HOVER)
                        {
                            tabs_focus = false;
                        }
                        sel = clicked_idx;
                        if (click_action == UI_MENU_CLICK_HOVER)
                            continue;
                        ch = '\r';
                        click_generated_command = true;
                    }
                    else if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }
                }
                else
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }

                    switch (clicked_choice)
                    {
                    case HINT_MESSAGE_CLICK_TOGGLE_TIPS:
                        ch = 'h';
                        click_generated_command = true;
                        break;
                    case HINT_MESSAGE_CLICK_LOOK:
                        ch = 'l';
                        click_generated_command = true;
                        break;
                    case HINT_MESSAGE_CLICK_MAP:
                        ch = 'm';
                        click_generated_command = true;
                        break;
                    case HINT_MESSAGE_CLICK_BACK:
                        ch = ESCAPE;
                        click_generated_command = true;
                        break;
                    case HINT_MESSAGE_CLICK_CONTINUE:
                        ch = '\r';
                        click_generated_command = true;
                        break;
                    default:
                        break;
                    }
                }
            }
            else if (ch == UI_MENU_CLICK_WAKE_KEY)
            {
                continue;
            }
        }

        if (!click_generated_command)
            ch = (char)steamdeck_menu_key(ch, '[', ']');

        if (next_page != HINT_QUEST_PAGE_EXIT)
            break;

        if (ch == '[' || ch == ']')
        {
            next_page = hint_quest_adjacent_page(HINT_QUEST_PAGE_HINTS,
                ch == '[' ? -1 : 1);
            break;
        }
        if (hint_quest_tab_key(ch))
        {
            next_page = HINT_QUEST_PAGE_QUESTS;
            break;
        }

        if (hint_quest_handle_tab_navigation(ch, &tabs_focus,
                (n <= 0) || (sel == 0), HINT_QUEST_PAGE_HINTS,
                &next_page))
        {
            if (next_page != HINT_QUEST_PAGE_EXIT)
                break;
            continue;
        }

        if (ch == ESCAPE || (steamdeck && ch == steamdeck_back_key()))
            break;

        if ((!steamdeck && (ch == 'h' || ch == 'H'))
            || (steamdeck && ch == steamdeck_secondary_key()))
        {
            if (tip_n <= 0)
            {
                bell(NULL);
                continue;
            }

            show_all_tips = !show_all_tips;
            sel = 0;
            continue;
        }

        if (n <= 0)
        {
            bell(NULL);
            continue;
        }

        if (ch == '8')
        {
            sel = (sel > 0) ? (sel - 1) : (n - 1);
            continue;
        }

        if (ch == '2')
        {
            sel = (sel + 1 < n) ? (sel + 1) : 0;
            continue;
        }

        if ((ch == '\r') || (ch == '\n') || (ch == ' ') || (ch == '6')
            || (steamdeck && ch == steamdeck_confirm_key()))
        {
            int selected_look_y = -1;
            int selected_look_x = -1;
            hint_message_action action = HINT_MESSAGE_ACTION_NONE;
            hint_quest_page selected_page;

            sdl_hint_quest_menu_prepare_leaf_turn(
                HINT_QUEST_PAGE_HINTS, 1);

            if (show_all_tips)
            {
                action = skeleton_tip_show(sel);
            }
            else
            {
                action = hint_message_show_internal(sel, &selected_look_y,
                    &selected_look_x, false);
                if (action == HINT_MESSAGE_ACTION_LOOK)
                {
                    pending_look = true;
                    look_y = selected_look_y;
                    look_x = selected_look_x;
                    break;
                }
                if (action == HINT_MESSAGE_ACTION_MAP)
                {
                    pending_map = true;
                    map_y = selected_look_y;
                    map_x = selected_look_x;
                    break;
                }
            }

            selected_page = hint_message_action_page(action);
            if (selected_page != HINT_QUEST_PAGE_EXIT
                && selected_page != HINT_QUEST_PAGE_HINTS)
            {
                next_page = selected_page;
                break;
            }
            continue;
        }

        if (ch == 'l' || ch == 'L'
            || (steamdeck && ch == steamdeck_alt_action_key()))
        {
            hint_message_meta meta;

            if (show_all_tips)
            {
                bell(NULL);
                continue;
            }

            hint_messages_message_meta(sel, &meta);
            if (hint_message_has_source(&meta))
            {
                pending_look = true;
                look_y = meta.source_y;
                look_x = meta.source_x;
                break;
            }

            bell(NULL);
            continue;
        }

        if (ch == 'm' || ch == 'M'
            || (steamdeck && ch == steamdeck_info_key()))
        {
            hint_message_meta meta;

            if (show_all_tips)
            {
                bell(NULL);
                continue;
            }

            hint_messages_message_meta(sel, &meta);
            if (hint_message_has_source(&meta))
            {
                pending_map = true;
                map_y = meta.source_y;
                map_x = meta.source_x;
                break;
            }

            bell(NULL);
            continue;
        }

        bell(NULL);
    }

    ui_menu_click_clear();
    if (next_page != HINT_QUEST_PAGE_EXIT && !pending_look && !pending_map)
        sdl_hint_quest_menu_prepare_page_turn(next_page);
    else
        sdl_hint_quest_menu_hide();

    if (out_pending_look)
        *out_pending_look = pending_look;
    if (out_look_y)
        *out_look_y = look_y;
    if (out_look_x)
        *out_look_x = look_x;
    if (out_pending_map)
        *out_pending_map = pending_map;
    if (out_map_y)
        *out_map_y = map_y;
    if (out_map_x)
        *out_map_x = map_x;

    return next_page;
}

static int thrall_quest_collect(s16b entries[], int limit)
{
    int count = 0;

    if (!entries || limit <= 0)
        return 0;

    for (int m_idx = 1; m_idx < mon_max && count < limit; ++m_idx)
    {
        monster_type* m_ptr = &mon_list[m_idx];

        if (!m_ptr->r_idx || !is_alert_thrall(m_ptr))
            continue;
        if (!m_ptr->thrall_quest_requested
            || m_ptr->thrall_quest_item == THRALL_QUEST_NONE)
        {
            continue;
        }
        if (m_ptr->thrall_quest_completed == THRALL_QUEST_STATE_REWARDED
            && !minimum_text_mode)
            continue;

        entries[count++] = (s16b)m_idx;
    }

    return count;
}

static cptr thrall_quest_giver_name(const monster_type* m_ptr)
{
    return (m_ptr && m_ptr->r_idx == R_IDX_ALERT_ELF_THRALL)
        ? ui_text("elven thrall") : ui_text("human thrall");
}

static void thrall_quest_format_goal(const monster_type* m_ptr, char* buf,
    size_t buflen, bool include_inventory_status)
{
    cptr giver;
    cptr item;

    if (!buf || !buflen)
        return;
    if (!m_ptr)
    {
        SDL_strlcpy(buf, ui_text("The thrall quest is no longer available."), buflen);
        return;
    }

    giver = thrall_quest_giver_name(m_ptr);
    item = get_thrall_quest_item_name(m_ptr->thrall_quest_item);

    if (minimum_text_mode
        && m_ptr->thrall_quest_completed == THRALL_QUEST_STATE_REWARDED)
    {
        strnfmt(buf, buflen, ui_text("Completed. Reward: %d XP and a chosen service."),
            THRALL_QUEST_COMPLETION_EXP);
    }
    else if (m_ptr->thrall_quest_completed == THRALL_QUEST_STATE_REWARD_PENDING)
    {
        if (minimum_text_mode)
            strnfmt(buf, buflen,
                ui_text("Completed. Reward: %d XP received; return to the %s for a service."),
                THRALL_QUEST_COMPLETION_EXP, giver);
        else
            strnfmt(buf, buflen,
                ui_text("Return to the %s and choose the aid he will grant you."), giver);
    }
    else
    {
        if (minimum_text_mode)
            strnfmt(buf, buflen,
                ui_text("Objective: Give %s to the %s. Reward: %d XP and a chosen service."),
                item, giver, THRALL_QUEST_COMPLETION_EXP);
        else
            strnfmt(buf, buflen, ui_text("Bring %s to the %s."), item, giver);
        if (include_inventory_status
            && player_has_thrall_quest_item(m_ptr->thrall_quest_item) >= 0)
        {
            SDL_strlcat(buf, ui_text(" You carry the requested item."), buflen);
        }
    }
}

static hint_message_action thrall_quest_show_internal(int m_idx,
    int* source_y, int* source_x)
{
    char ch;
    char title[96];
    char goal[320];
    hint_message_action action = HINT_MESSAGE_ACTION_NONE;
    bool steamdeck = steamdeck_controls_active();
    monster_type* m_ptr;

    if (m_idx <= 0 || m_idx >= mon_max)
        return HINT_MESSAGE_ACTION_NONE;
    m_ptr = &mon_list[m_idx];
    if (!m_ptr->r_idx || !is_alert_thrall(m_ptr))
        return HINT_MESSAGE_ACTION_NONE;

    strnfmt(title, sizeof(title), ui_text("Thrall Quest: %s"),
        m_ptr->r_idx == R_IDX_ALERT_ELF_THRALL
            ? ui_text("Elven Thrall") : ui_text("Human Thrall"));
    thrall_quest_format_goal(m_ptr, goal, sizeof(goal), true);

    while (true)
    {
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
        sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_THRALLS, "Hints & Quests",
            title, true, true, 0);
        sdl_hint_quest_menu_add_contextual_block(goal, TERM_WHITE, 0, 0);
        sdl_hint_quest_menu_add_contextual_block(
            ui_text("Location: on this dungeon level. Use Look or Map to find the thrall."),
            TERM_SLATE, 0, 0);
        hint_message_add_button(HINT_MESSAGE_CLICK_CONTINUE,
            "Continue", TERM_L_WHITE);
        hint_message_add_button(HINT_MESSAGE_CLICK_LOOK, "Look",
            TERM_L_BLUE);
        hint_message_add_button(HINT_MESSAGE_CLICK_MAP, "Map",
            TERM_L_BLUE);
        if (minimum_text_mode)
            hint_message_add_button(HINT_MESSAGE_CLICK_STORY,
                steamdeck ? "Story" : "s Story", TERM_L_BLUE);
        hint_message_add_button(HINT_MESSAGE_CLICK_BACK, "Back",
            TERM_L_WHITE);
        sdl_hint_quest_menu_finish();
        Term_fresh();

        hide_cursor = true;
        ch = inkey();
        hide_cursor = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if (click_action == UI_MENU_CLICK_HOVER)
                    continue;

                if (minimum_text_mode && clicked_choice == HINT_MESSAGE_CLICK_STORY)
                {
                    ui_menu_click_clear();
                    sdl_hint_quest_menu_hide();
                    thrall_quest_show_request_story(m_ptr);
                    continue;
                }
                action = hint_message_tab_action(clicked_choice);
                if (action != HINT_MESSAGE_ACTION_NONE)
                    break;

                if (clicked_choice == HINT_MESSAGE_CLICK_LOOK)
                    action = HINT_MESSAGE_ACTION_LOOK;
                else if (clicked_choice == HINT_MESSAGE_CLICK_MAP)
                    action = HINT_MESSAGE_ACTION_MAP;
                break;
            }
            if (ch == UI_MENU_CLICK_WAKE_KEY)
                continue;
        }

        if (minimum_text_mode && (ch == 's' || ch == 'S'
            || (steamdeck && ch == steamdeck_secondary_key())))
        {
            ui_menu_click_clear();
            sdl_hint_quest_menu_hide();
            thrall_quest_show_request_story(m_ptr);
            continue;
        }
        ch = (char)steamdeck_menu_key(ch, 0, 0);
        action = hint_message_controller_tab_action(ch, HINT_QUEST_PAGE_THRALLS);
        if (action != HINT_MESSAGE_ACTION_NONE)
            break;
        if (hint_quest_tab_key(ch))
        {
            action = HINT_MESSAGE_ACTION_OPEN_HINTS;
            break;
        }
        if (steamdeck && ch == steamdeck_back_key())
            break;
        if (ch == 'l' || ch == 'L'
            || (steamdeck && ch == steamdeck_alt_action_key()))
        {
            action = HINT_MESSAGE_ACTION_LOOK;
            break;
        }
        if (ch == 'm' || ch == 'M'
            || (steamdeck && ch == steamdeck_info_key()))
        {
            action = HINT_MESSAGE_ACTION_MAP;
            break;
        }
        break;
    }

    if (action == HINT_MESSAGE_ACTION_LOOK
        || action == HINT_MESSAGE_ACTION_MAP)
    {
        if (source_y)
            *source_y = m_ptr->fy;
        if (source_x)
            *source_x = m_ptr->fx;
    }

    ui_menu_click_clear();
    if (action == HINT_MESSAGE_ACTION_LOOK
        || action == HINT_MESSAGE_ACTION_MAP)
    {
        sdl_hint_quest_menu_hide();
    }
    else if (action == HINT_MESSAGE_ACTION_NONE
        || action == HINT_MESSAGE_ACTION_OPEN_THRALLS)
    {
        sdl_hint_quest_menu_prepare_leaf_turn(HINT_QUEST_PAGE_THRALLS, -1);
    }
    return action;
}

static hint_quest_page do_cmd_thrall_quests(bool* out_pending_look,
    int* out_look_y, int* out_look_x, bool* out_pending_map,
    int* out_map_y, int* out_map_x)
{
    s16b entries[MAX_MONSTERS];
    int count = thrall_quest_collect(entries, N_ELEMENTS(entries));
    int sel = 0;
    bool tabs_focus = false;
    bool pending_look = false;
    bool pending_map = false;
    int look_y = -1;
    int look_x = -1;
    int map_y = -1;
    int map_x = -1;
    hint_quest_page next_page = HINT_QUEST_PAGE_EXIT;
    bool steamdeck = steamdeck_controls_active();

    while (true)
    {
        char section[128];
        char ch;

        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);

        if (count > 0)
        {
            sel = MAX(0, MIN(sel, count - 1));
        }
        else
        {
            sel = 0;
        }

        strnfmt(section, sizeof(section), ui_text("Thrall Quests (%d)"), count);
        sdl_hint_quest_menu_begin(HINT_QUEST_PAGE_THRALLS,
            "Hints & Quests", section, true, false,
            count > 0 ? HINT_MESSAGE_CLICK_ENTRY_BASE + sel : 0);

        if (count <= 0)
        {
            sdl_hint_quest_menu_add_block(
                ui_text("No active thrall requests on this level."), TERM_SLATE,
                0, 0);
        }
        for (int idx = 0; idx < count; ++idx)
        {
            char goal[256];
            char entry[320];

            thrall_quest_format_goal(&mon_list[entries[idx]], goal,
                sizeof(goal), false);
            strnfmt(entry, sizeof(entry), "%d. %s", idx + 1, goal);
            sdl_hint_quest_menu_add_contextual_block(entry, TERM_WHITE, 0,
                HINT_MESSAGE_CLICK_ENTRY_BASE + idx);
        }
        if (count > 0)
        {
            hint_message_add_button(HINT_MESSAGE_CLICK_LOOK, "Look",
                TERM_L_BLUE);
            hint_message_add_button(HINT_MESSAGE_CLICK_MAP, "Map",
                TERM_L_BLUE);
        }
        hint_message_add_button(HINT_MESSAGE_CLICK_BACK, "Back",
            TERM_L_WHITE);
        sdl_hint_quest_menu_finish();

        Term_fresh();
        hide_cursor = true;
        ch = inkey();
        hide_cursor = false;

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;
            bool generated_command = false;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if (clicked_choice == HINT_QUEST_CLICK_HINTS_TAB
                    || clicked_choice == HINT_QUEST_CLICK_QUESTS_TAB)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                        continue;
                    }
                    next_page = (clicked_choice == HINT_QUEST_CLICK_HINTS_TAB)
                        ? HINT_QUEST_PAGE_HINTS : HINT_QUEST_PAGE_QUESTS;
                    break;
                }
                if (clicked_choice == HINT_QUEST_CLICK_THRALLS_TAB)
                {
                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        tabs_focus = false;
                    }
                    continue;
                }
                if (clicked_choice >= HINT_MESSAGE_CLICK_ENTRY_BASE)
                {
                    int idx = clicked_choice - HINT_MESSAGE_CLICK_ENTRY_BASE;

                    if (idx >= 0 && idx < count)
                    {
                        sel = idx;
                        if (click_action == UI_MENU_CLICK_HOVER)
                            continue;
                        ch = '\r';
                        generated_command = true;
                    }
                }
                else if (click_action == UI_MENU_CLICK_HOVER)
                {
                    tabs_focus = false;
                    continue;
                }
                else if (clicked_choice == HINT_MESSAGE_CLICK_LOOK)
                {
                    ch = 'l';
                    generated_command = true;
                }
                else if (clicked_choice == HINT_MESSAGE_CLICK_MAP)
                {
                    ch = 'm';
                    generated_command = true;
                }
                else if (clicked_choice == HINT_MESSAGE_CLICK_BACK)
                {
                    ch = ESCAPE;
                    generated_command = true;
                }
            }
            else if (ch == UI_MENU_CLICK_WAKE_KEY)
            {
                continue;
            }

            if (!generated_command)
                ch = (char)steamdeck_menu_key(ch, '[', ']');
        }

        if (ch == '[' || ch == ']')
        {
            next_page = hint_quest_adjacent_page(HINT_QUEST_PAGE_THRALLS,
                ch == '[' ? -1 : 1);
            break;
        }
        if (hint_quest_tab_key(ch))
        {
            next_page = HINT_QUEST_PAGE_HINTS;
            break;
        }
        if (hint_quest_handle_tab_navigation(ch, &tabs_focus,
                count <= 0 || sel == 0, HINT_QUEST_PAGE_THRALLS,
                &next_page))
        {
            if (next_page != HINT_QUEST_PAGE_EXIT)
                break;
            continue;
        }
        if (ch == ESCAPE || (steamdeck && ch == steamdeck_back_key()))
            break;
        if (count <= 0)
        {
            bell(NULL);
            continue;
        }
        if (ch == '8')
        {
            sel = (sel > 0) ? sel - 1 : count - 1;
            continue;
        }
        if (ch == '2')
        {
            sel = (sel + 1 < count) ? sel + 1 : 0;
            continue;
        }
        if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '6'
            || (steamdeck && ch == steamdeck_confirm_key()))
        {
            int y = -1;
            int x = -1;
            hint_message_action action;
            hint_quest_page selected_page;

            sdl_hint_quest_menu_prepare_leaf_turn(
                HINT_QUEST_PAGE_THRALLS, 1);
            action = thrall_quest_show_internal(entries[sel], &y, &x);

            if (action == HINT_MESSAGE_ACTION_LOOK)
            {
                pending_look = true;
                look_y = y;
                look_x = x;
                break;
            }
            if (action == HINT_MESSAGE_ACTION_MAP)
            {
                pending_map = true;
                map_y = y;
                map_x = x;
                break;
            }

            selected_page = hint_message_action_page(action);
            if (selected_page != HINT_QUEST_PAGE_EXIT
                && selected_page != HINT_QUEST_PAGE_THRALLS)
            {
                next_page = selected_page;
                break;
            }
            continue;
        }
        if (ch == 'l' || ch == 'L'
            || (steamdeck && ch == steamdeck_alt_action_key()))
        {
            monster_type* m_ptr = &mon_list[entries[sel]];

            pending_look = true;
            look_y = m_ptr->fy;
            look_x = m_ptr->fx;
            break;
        }
        if (ch == 'm' || ch == 'M'
            || (steamdeck && ch == steamdeck_info_key()))
        {
            monster_type* m_ptr = &mon_list[entries[sel]];

            pending_map = true;
            map_y = m_ptr->fy;
            map_x = m_ptr->fx;
            break;
        }
        bell(NULL);
    }

    ui_menu_click_clear();
    if (next_page != HINT_QUEST_PAGE_EXIT && !pending_look && !pending_map)
        sdl_hint_quest_menu_prepare_page_turn(next_page);
    else
        sdl_hint_quest_menu_hide();
    if (out_pending_look)
        *out_pending_look = pending_look;
    if (out_look_y)
        *out_look_y = look_y;
    if (out_look_x)
        *out_look_x = look_x;
    if (out_pending_map)
        *out_pending_map = pending_map;
    if (out_map_y)
        *out_map_y = map_y;
    if (out_map_x)
        *out_map_x = map_x;
    return next_page;
}

/*
 * Show previous messages to the user
 *
 * The screen format uses line 0 and 23 for headers and prompts,
 * skips line 1 and 22, and uses line 2 thru 21 for old messages.
 *
 * This command shows you which commands you are viewing, and allows
 * you to "search" for strings in the recall.
 *
 * Long messages wrap to the available width and pagination accounts for the
 * resulting variable-height entries.
 *
 * Attempt to only hilite the matching portions of the string.
 */
void do_cmd_messages_with_filter(int initial_filter)
{
    tutorial_game_menu("messages", "Review recorded messages and combat rolls. Filters change which past events are shown.");
    char ch;

    int i, j, n;
    int wid, hgt;
    char prompt[160];

    char shower[80];
    char finder[80];
    int filter = log_history_clamp_filter(initial_filter);
    char* journal = NULL;
    int hover_filter = -1;
    int entry_line_top = 0;

    /* Clear any active banner before opening message history */
    if (dismiss_active_narrative_banner()) {
        do_cmd_redraw();
    }

    /* Wipe finder */
    SDL_strlcpy(finder, "", sizeof(finder));

    /* Wipe shower */
    SDL_strlcpy(shower, "", sizeof(shower));

    /* Total messages */
    n = 0;

    /* Start on first message */
    i = 0;

    /* Save screen */
    screen_save();
    screen_push_supporting_panes_hidden();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_MESSAGES);

    /* Get size after any hidden-pane layout change */
    Term_get_size(&wid, &hgt);

    /* Process requests until done */
    while (1)
    {
        int body_top;
        int body_bottom;
        int prompt_row;
        int visible_rows;
        int max_i;
        int page_rows;
        int range_first;
        int range_last;
        int old_i;
        int used_rows = 0;

        /* Font toggles and rotation can resize the terminal while this
         * browser remains open. Use one current size for filters and body. */
        Term_get_size(&wid, &hgt);

        /* Clear screen */
        Term_clear();

#ifdef USE_SDL
        log_history_grid = sdl_menu_grid_text_reset(true);
#endif
        /* Register Exit before measuring the footer: the native button and
         * zoom rail determine how much space the log and hint can use. */
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_exit_button(true);

        log_history_layout(hgt, &body_top, &body_bottom, &prompt_row);

        visible_rows = body_bottom - body_top + 1;
        if (visible_rows < 1)
            visible_rows = 1;

        bool notes_mode = (filter == LOG_HISTORY_FILTER_NOTES);

        if (notes_mode)
        {
            if (!journal) journal = character_notes_display();
            n = log_history_collect_notes(journal);
        }
        else
            n = log_history_collect_entries(log_history_entries,
                LOG_HISTORY_MAX_ENTRIES, filter);

        max_i = log_history_wrapped_last_page_start(filter, n, wid,
            visible_rows);
        if (i > max_i)
            i = max_i;
        if (i < 0)
            i = 0;
        int entry_line_max = n > 0 ? MAX(0,
            log_history_wrapped_entry_rows(filter, i, wid) - visible_rows) : 0;
        entry_line_top = MIN(entry_line_top, entry_line_max);

        page_rows = (visible_rows > 1) ? (visible_rows - 1) : 1;
        ui_scroll_area_begin(body_top, body_bottom,
            SDL_TOUCH_MENU_CATEGORY_OTHER);
        /* Use one unit throughout the range. A sole oversized message has
         * an internal row offset instead of an entry offset. */
        ui_scroll_area_set_indicator(max_i > 0 ? i : entry_line_top,
            max_i > 0 ? max_i : entry_line_max);
        if (ui_scroll_area_add_cols(0, wid - 1, 1, 1,
                SDL_TOUCH_MENU_CATEGORY_OTHER))
        {
            ui_scroll_area_set_keys(0, 0, LOG_HISTORY_PREV_FILTER_KEY,
                LOG_HISTORY_NEXT_FILTER_KEY);
            ui_scroll_area_set_horizontal_page_mode(true);
            ui_scroll_area_enable_horizontal_page_swipe(
                LOG_HISTORY_PREV_FILTER_KEY, LOG_HISTORY_NEXT_FILTER_KEY);
        }
        /* Dump log entries */
        for (j = 0; (i + j < n); j++)
        {
            char wrapped_text[1024];
            byte wrapped_attr;
            int wrapped_rows = log_history_wrapped_entry_rows(filter,
                i + j, wid);
            int line_y;

            bool continued = j == 0 && wrapped_rows > visible_rows;
            int drawn_rows = continued
                ? MIN(visible_rows, wrapped_rows - entry_line_top) : wrapped_rows;
            if (used_rows + drawn_rows > visible_rows)
                break;

            line_y = notes_mode ? (body_top + used_rows)
                                : (body_bottom - used_rows - drawn_rows + 1);
            log_history_wrapped_entry_text(filter, i + j, wrapped_text,
                sizeof(wrapped_text), &wrapped_attr);
            if (!notes_mode
                && log_history_entries[i + j].kind == LOG_HISTORY_ENTRY_COMBAT)
            {
                if (wrapped_rows == 1)
                    log_history_draw_combat_entry(&log_history_entries[i + j],
                        line_y, 0);
                else
                    log_history_draw_wrapped_combat(&log_history_entries[i + j],
                        line_y, wid, shower, continued ? entry_line_top : 0,
                        drawn_rows);
            }
            else
            {
                log_history_draw_wrapped_slice(line_y, wid, wrapped_attr,
                    wrapped_text, shower, continued ? entry_line_top : 0, drawn_rows);
            }
            used_rows += drawn_rows;
            if (continued) { ++j; break; }
        }

        range_first = (n > 0) ? (i + 1) : 0;
        range_last = (n > 0) ? (i + j) : 0;
        page_rows = (j > 1) ? (j - 1) : 1;

        log_history_draw_filters(filter, hover_filter, wid);

        {
            char full[128], compact[48];
            cptr label = log_history_filter_label(filter);
            strnfmt(full, sizeof(full), ui_text("Log (%s, %d-%d of %d)"),
                label, range_first, range_last, n);
            strnfmt(compact, sizeof(compact), "%d-%d / %d", range_first,
                range_last, n);
            const char* const variants[] = { full, compact };
            terminal_prompt_put_variant(0, MAX(0, body_top - 1), wid,
                TERM_WHITE, false, variants, N_ELEMENTS(variants));
        }

        /* Display prompt */
        {
            if (steamdeck_controls_active())
            {
                char prev_label[16];
                char next_label[16];
                char back_label[16];
                char prompt_full[160];
                char prompt_mid[128];
                char prompt_short[80];
                char prompt_compact[80];
                const char* variants[4];

                controller_prompt_label(steamdeck_prev_page_key(), "L1",
                    prev_label, sizeof(prev_label));
                controller_prompt_label(steamdeck_next_page_key(), "R1",
                    next_label, sizeof(next_label));
                controller_prompt_label(steamdeck_back_key(), "B",
                    back_label, sizeof(back_label));
                strnfmt(prompt_full, sizeof(prompt_full),
                    ui_text("%s/%s page  Left/Right filter  Up/Down line  / find  = highlight  %s back"),
                    prev_label, next_label, back_label);
                strnfmt(prompt_mid, sizeof(prompt_mid),
                    ui_text("Left/Right filter  %s/%s page  Up/Down line  %s back"),
                    prev_label, next_label, back_label);
                strnfmt(prompt_short, sizeof(prompt_short),
                    ui_text("D-pad L/R filter  %s/%s page  %s back"), prev_label, next_label, back_label);
                strnfmt(prompt_compact, sizeof(prompt_compact),
                    ui_text("D-pad filter %s/%s page %s back"), prev_label, next_label, back_label);
                variants[0] = prompt_full;
                variants[1] = prompt_mid;
                variants[2] = prompt_short;
                variants[3] = prompt_compact;
                terminal_prompt_pick_variant(prompt, sizeof(prompt), wid, false,
                    variants, N_ELEMENTS(variants));
            }
            else if (sdl_touch_only_device_active())
            {
                const char* variants[] = {
                    ui_text("Swipe left/right tabs, drag up/down to scroll"),
                    ui_text("Swipe tabs, drag to scroll"),
                    ui_text("Tap a tab to filter"),
                    ""
                };
                terminal_prompt_pick_variant(prompt, sizeof(prompt), wid, false,
                    variants, N_ELEMENTS(variants));
            }
            else
            {
                const char* variants[] = {
                    ui_text("e/i filter  Up/Down line  PgUp/PgDn page  / find  = highlight  Esc"),
                    ui_text("e/i filter  Up/Down line  Pg page  / find  Esc"),
                    ui_text("e/i filter  / find  Esc"),
                    "Esc"
                };
                terminal_prompt_pick_variant(prompt, sizeof(prompt), wid, false,
                    variants, N_ELEMENTS(variants));
            }
        }
        prt(prompt, prompt_row, 0);
        ui_menu_click_add_text_token('8', 0, prompt_row, prompt, ui_text("Up"));
        ui_menu_click_add_text_token('2', 0, prompt_row, prompt, ui_text("Down"));
        ui_menu_click_add_text_token('9', 0, prompt_row, prompt, "PgUp");
        ui_menu_click_add_text_token('3', 0, prompt_row, prompt, "PgDn");
        ui_menu_click_add_text_token('i', 0, prompt_row, prompt, ui_text("filter"));
        ui_menu_click_add_text_token('i', 0, prompt_row, prompt, "e/i");
        ui_menu_click_add_text_token('/', 0, prompt_row, prompt, "/");
        ui_menu_click_add_text_token('/', 0, prompt_row, prompt, ui_text("find"));
        ui_menu_click_add_text_token('=', 0, prompt_row, prompt, "=");
        ui_menu_click_add_text_token('=', 0, prompt_row, prompt, ui_text("highlight"));
        ui_menu_click_add_text_token(ESCAPE, 0, prompt_row, prompt, "Esc");

        /* Get a command without showing the terminal cursor */
        (void)Term_set_cursor(false);
        Term_fresh();
        {
            bool saved_hide_cursor = hide_cursor;
            hide_cursor = true;
            ch = inkey();
            hide_cursor = saved_hide_cursor;
        }

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if ((clicked_choice == LOG_HISTORY_CLICK_FILTER_ALL)
                    || (clicked_choice == LOG_HISTORY_CLICK_FILTER_MESSAGES)
                    || (clicked_choice == LOG_HISTORY_CLICK_FILTER_COMBAT)
                    || (clicked_choice == LOG_HISTORY_CLICK_FILTER_NOTES))
                {
                    int clicked_filter =
                        log_history_click_to_filter(clicked_choice);

                    if (click_action == UI_MENU_CLICK_HOVER)
                    {
                        hover_filter = clicked_filter;
                        continue;
                    }
                    filter = clicked_filter;
                    i = 0;
                    entry_line_top = 0;
                    continue;
                }
                else if (click_action == UI_MENU_CLICK_HOVER)
                {
                    hover_filter = -1;
                    continue;
                }
                else
                    ch = (char)clicked_choice;
            }
            else if (ch == UI_MENU_CLICK_WAKE_KEY)
            {
                continue;
            }
        }
        ch = (char)steamdeck_menu_key(ch, 'p', 'n');

        if (ch == LOG_HISTORY_PREV_FILTER_KEY || ch == '4')
        {
            filter = log_history_previous_filter(filter);
            i = 0;
            entry_line_top = 0;
            continue;
        }

        if (ch == LOG_HISTORY_NEXT_FILTER_KEY || ch == '6')
        {
            filter = log_history_next_filter(filter);
            i = 0;
            entry_line_top = 0;
            continue;
        }

        if (log_history_filter_key(ch))
        {
            filter = log_history_next_filter(filter);
            i = 0;
            entry_line_top = 0;
            continue;
        }

        /* Exit on Escape */
        if (ch == ESCAPE)
            break;

        /* Hack -- Save the old index */
        old_i = i;

        /*
         * The notes tab reads top-down like a document, so flip the vertical
         * navigation keys: there "down" means a larger index (later notes),
         * the opposite of the bottom-anchored message/combat log.
         */
        if (notes_mode)
        {
            switch (ch)
            {
            case '8': ch = '2'; break;
            case '2': ch = '8'; break;
            case '9': ch = '3'; break;
            case '3': ch = '9'; break;
            case '7': ch = '1'; break;
            case '1': ch = '7'; break;
            default: break;
            }
        }

        /* Oversized messages keep their continuation inside the reserved body.
         * Drag/line/page navigation reads the remaining text before moving to
         * another entry, using the same orientation as the existing log. */
        if ((ch == '8' || ch == '9' || ch == 'p' || ch == KTRL('P') || ch == ' ')
            && entry_line_top < entry_line_max)
        {
            entry_line_top = MIN(entry_line_max, entry_line_top
                + (ch == '8' ? 1 : visible_rows));
            continue;
        }
        if ((ch == '2' || ch == '3' || ch == 'n' || ch == KTRL('N'))
            && entry_line_top > 0)
        {
            entry_line_top = MAX(0, entry_line_top
                - (ch == '2' ? 1 : visible_rows));
            continue;
        }

        /* Hack -- handle show */
        if (ch == '=')
        {
            ui_menu_click_clear();
            ui_scroll_area_clear();

            /* Get a "shower" string, or continue */
            if (!get_string_panel(ui_text("Highlight Log Text"), shower,
                    sizeof(shower)))
                continue;

            /* Okay */
            continue;
        }

        /* Hack -- handle find */
        if (ch == '/')
        {
            s16b z;

            ui_menu_click_clear();
            ui_scroll_area_clear();

            /* Get a "finder" string, or continue */
            if (!get_string_panel(ui_text("Search Message Log"), finder,
                    sizeof(finder)))
                continue;

            /* Show it */
            SDL_strlcpy(shower, finder, sizeof(shower));

            /* Scan log entries */
            for (z = i + 1; z < n; z++)
            {
                char search_text[1024];

                if (notes_mode)
                {
                    const log_history_note_line* nl =
                        &log_history_note_lines[z];
                    int len = nl->len;

                    if (len > (int)sizeof(search_text) - 1)
                        len = (int)sizeof(search_text) - 1;
                    memcpy(search_text, nl->text, len);
                    search_text[len] = '\0';
                }
                else
                {
                    log_history_entry_search_text(&log_history_entries[z],
                        search_text, sizeof(search_text));
                }

                /* Search for it */
                if (strstr(search_text, finder))
                {
                    /* New location */
                    i = z;

                    /* Done */
                    break;
                }
            }
        }

        /* Scroll one older message */
        if (ch == '8')
        {
            if (i < max_i)
                i += 1;
        }

        /* Scroll one newer message */
        if (ch == '2')
        {
            if (i > 0)
                i -= 1;
        }

        /* Page older */
        if (ch == '9')
        {
            i += page_rows;
            if (i > max_i)
                i = max_i;
        }

        /* Page newer */
        if (ch == '3')
        {
            i -= page_rows;
            if (i < 0)
                i = 0;
        }

        /* Jump to oldest visible messages */
        if (ch == '7')
        {
            i = max_i;
        }

        /* Jump to newest messages */
        if (ch == '1')
        {
            i = 0;
        }

        /* Recall one page of older messages */
        if ((ch == 'p') || (ch == KTRL('P')) || (ch == ' '))
        {
            /* Go older if legal */
            i += page_rows;
            if (i > max_i)
                i = max_i;
        }

        /* Recall 10 older messages */
        if (ch == '+')
        {
            /* Go older if legal */
            if (i + 10 < max_i)
                i += 10;
            else
                i = max_i;
        }

        /* Recall one page of newer messages */
        if ((ch == 'n') || (ch == KTRL('N')))
        {
            /* Go newer (if able) */
            i = (i >= page_rows) ? (i - page_rows) : 0;
        }

        /* Recall 10 newer messages */
        if (ch == '-')
        {
            /* Go newer (if able) */
            i = (i >= 10) ? (i - 10) : 0;
        }

        if (i != old_i || ch == '1' || ch == '7') entry_line_top = 0;

        /* Hack -- Error of some kind */
        if (i == old_i)
            bell(NULL);
    }

    ui_scroll_area_clear();
    ui_menu_click_clear();

#ifdef USE_SDL
    log_history_grid = sdl_menu_grid_text_reset(false);
#endif
    SDL_free(journal);
    /* Load screen */
    sdl_pop_terminal_menu_scale();
    screen_pop_supporting_panes_hidden();
    screen_load();
    /* Resizing for the log font can clip the saved dungeon buffer. Repair at
     * the restored gameplay size, then publish even inside an already-flushed
     * inkey(). Nested menus keep their own restored screen. */
    if (character_generated && character_dungeon && !character_icky)
    {
        p_ptr->redraw |= (PR_MAP | PR_BASIC | PR_EXTRA);
        handle_stuff();
    }
    Term_fresh();
}

void do_cmd_messages(void)
{
    do_cmd_messages_with_filter(LOG_HISTORY_FILTER_ALL);
}

/*
 * Ask for a "user pref line" and process it
 */
