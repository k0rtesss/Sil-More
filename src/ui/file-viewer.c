/*
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 *
 * This software may be copied and distributed for educational, research,
 * and not for profit purposes provided that this copyright and statement
 * are included in all such copies.  Other copyrights may also apply.
 */
#include "angband.h"
#include "ui/file-viewer.h"
#include "ui/ui-language.h"
#include "ui/menu-click.h"
#include "fs/io_sdl.h"
#include "externs.h"
#include "log/log.h"
#include "sdl-config.h"
#include "support/utf8.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
static void string_lower(char* buf)
{
    /* Search offsets refer back to the original UTF-8 bytes. */
    for (char* s = buf; *s; s += utf8_sequence_len(s))
    {
        if ((unsigned char)*s < 0x80)
            *s = tolower((unsigned char)*s);
        else
            utf8_cyrillic_initial_case(s, false);
    }
}

enum { FILE_VIEWER_RUN_SIZE = 256 };
static bool viewer_grid;

static void file_viewer_grid_reset(bool enabled)
{
#ifdef USE_SDL
    if (enabled || viewer_grid)
        viewer_grid = sdl_menu_grid_text_reset(enabled);
#else
    (void)enabled;
#endif
}

/* The SDL grid accepts a bounded UTF-8 run. A plain terminal needs one
 * cell per byte. Keep search offsets in bytes for both renderers. */
static void file_viewer_put(int row, cptr line, int begin, int end, byte attr)
{
    if (end <= begin)
        return;
    int col = begin;
#ifdef USE_SDL
    if (viewer_grid)
    {
        col = utf8_display_width_n(line, begin);
        if (end - begin < FILE_VIEWER_RUN_SIZE
            && utf8_has_non_ascii_n(line + begin, end - begin))
        {
            char run[FILE_VIEWER_RUN_SIZE];
            memcpy(run, line + begin, end - begin);
            run[end - begin] = '\0';
            if (sdl_menu_grid_text_add(col, row, attr, run))
                return;
        }
    }
#endif
    Term_putstr(col, row, end - begin, attr, line + begin);
}

/* Prefer word boundaries without dropping whitespace or line tails. */
static int file_viewer_wrap_length(cptr text, int length, int width)
{
    int fit = 0;
    if (viewer_grid)
    {
        int remaining = MAX(1, width);
        while (fit < length)
        {
            int n = utf8_sequence_len_n(text + fit, length - fit);
            if (!n || fit + n >= FILE_VIEWER_RUN_SIZE) break;
            remaining -= utf8_display_width_n(text + fit, n);
            if (remaining < 0) break;
            fit += n;
        }
    }
    else
        fit = utf8_safe_prefix_len(text, MIN(length, MAX(1, width)));
    int word_end = 0;

    if (fit == 0 && length > 0)
        fit = utf8_sequence_len_n(text, length);
    if (fit >= length)
        return length;
    for (int i = 1; i <= fit; ++i)
        if (text[i - 1] == ' ' && (i == length || text[i] != ' '))
            word_end = i;
    return word_end > 0 ? word_end : fit;
}

static int file_viewer_wrapped_rows(cptr text, int length, int width)
{
    int rows = 0;
    do
    {
        int count = file_viewer_wrap_length(text, length, width);
        text += count;
        length -= count;
        ++rows;
    } while (length > 0);
    return rows;
}

/* The public entry point and '#' command use source line numbers; scrolling
 * uses displayed rows so that continuation text is always reachable. */
static int file_viewer_source_row(cptr path, int source_line, int width)
{
    SDL_IOStream* file = sdl_fopen(path, "r");
    char buf[1024];
    int row = 0;
    int source = 0;
    if (!file)
        return 0;
    while (source < source_line && !sdl_fgets(file, buf, sizeof(buf)))
    {
        if (prefix(buf, "***** "))
            continue;
        lore_copy(buf, sizeof(buf), buf);
        row += file_viewer_wrapped_rows(buf, (int)strlen(buf), width);
        ++source;
    }
    sdl_fclose(file);
    return row;
}

static void file_viewer_prompt_label(int binding, const char* fallback,
    char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    sdl_gamepad_ui_prompt_label(binding, fallback, buf, buflen);
    if (streq(buf, "(unbound)") || streq(buf, "Multiple"))
        SDL_strlcpy(buf, fallback, buflen);
}

static void file_viewer_draw_prompt(int row, int wid, bool large_file)
{
    char prompt[160];

    if (wid < 1)
        wid = 80;

    if (sdl_touch_only_device_active())
    {
        const char* large_variants[] = {
            ui_text("Swipe or tap to scroll, tap away to close"),
            ui_text("Swipe to scroll, tap away to close"),
            ui_text("Tap away to close")
        };
        const char* small_variants[] = {
            ui_text("Tap away to close")
        };

        terminal_prompt_pick_variant(prompt, sizeof(prompt), wid - 2, false,
            large_file ? large_variants : small_variants,
            large_file ? N_ELEMENTS(large_variants)
                       : N_ELEMENTS(small_variants));
    }
    else if (steamdeck_controls_active())
    {
        char confirm_label[16];
        char back_label[16];
        char prev_label[16];
        char next_label[16];
        char prompt_full[160];
        char prompt_short[96];
        const char* variants[2];

        file_viewer_prompt_label(steamdeck_confirm_key(), "A",
            confirm_label, sizeof(confirm_label));
        file_viewer_prompt_label(steamdeck_back_key(), "B",
            back_label, sizeof(back_label));
        file_viewer_prompt_label(steamdeck_prev_page_key(), "L1",
            prev_label, sizeof(prev_label));
        file_viewer_prompt_label(steamdeck_next_page_key(), "R1",
            next_label, sizeof(next_label));

        if (large_file)
        {
            strnfmt(prompt_full, sizeof(prompt_full),
                ui_text("D-pad scroll  %s/%s page  %s next  %s exit"),
                prev_label, next_label, confirm_label, back_label);
            strnfmt(prompt_short, sizeof(prompt_short),
                ui_text("%s/%s page  %s exit"), prev_label, next_label, back_label);
        }
        else
        {
            strnfmt(prompt_full, sizeof(prompt_full), ui_text("%s exit"), back_label);
            SDL_strlcpy(prompt_short, prompt_full, sizeof(prompt_short));
        }

        variants[0] = prompt_full;
        variants[1] = prompt_short;
        terminal_prompt_pick_variant(prompt, sizeof(prompt), wid - 2, false,
            variants, N_ELEMENTS(variants));
    }
    else
    {
        const char* small_variants[] = {
            ui_text("Esc exit")
        };
        const char* large_variants[] = {
            ui_text("Esc exit  Space page  Dir scroll"),
            ui_text("Esc exit  Space page"),
            ui_text("Esc exit")
        };

        terminal_prompt_pick_variant(prompt, sizeof(prompt), wid - 2, false,
            large_file ? large_variants : small_variants,
            large_file ? N_ELEMENTS(large_variants)
                       : N_ELEMENTS(small_variants));
    }

    Term_putstr(1, row, wid - 1, TERM_SLATE, prompt);
}

/*
 * Show the contents of a char buffer on the screen and allow scrolling.
 * Based on show_file.
 */
/* Preserve normal-mode file layout and navigation before big-font reflow. */
typedef struct file_viewer_redraw {
    bool restart;
    int line;
} file_viewer_redraw;
static file_viewer_redraw* current_viewer_redraw;

static bool file_viewer_restart_at(int line)
{
    if (!current_viewer_redraw)
        return false;
    current_viewer_redraw->restart = true;
    current_viewer_redraw->line = line;
    ui_scroll_area_clear();
    return true;
}

static bool show_buffer_normal(cptr main_buffer, int line)
{
    if (!main_buffer)
        return false;
    int i, j, k;
    int dir;

    char ch;

    int next = 0;

    char buf[1024];

    int wid, hgt;

    // get current terminal size
    Term_get_size(&wid, &hgt);
    if (hgt <= 0) hgt = 24;

    // count lines in the buffer
    int size = 0;
    for (j = 0; main_buffer[j] != '\0'; j++) {
        if (main_buffer[j] == '\n') size++;
    }
    // add one more if last line doesn't end with newline
    if (j > 0 && main_buffer[j-1] != '\n') size++;

    /* Display the file */
    while (true)
    {
        /* Clear screen */
        Term_clear();

        /* Restrict the visible range */
        if (line > (size - (hgt - 5)))
            line = size - (hgt - 5);
        if (line < 0)
            line = 0;

        /* Goto the selected line */
        next = 0;
        for (j = 0; next < line && main_buffer[j]; j++)
        {
            if (main_buffer[j] == '\n')
                next++;
        }

        /* Dump the next lines of the file */
        for (i = 0; i < hgt - 5;)
        {
            /* Get a line of the file or stop */
            k = 0;
            while (true)
            {
                ch = main_buffer[j];

                if (ch == '\0')
                {
                    break;
                }

                if (ch == '\n')
                {
                    j++;
                    break;
                }

                if (k + 1 < (int)sizeof(buf))
                    buf[k++] = ch;
                j++;
            }
            buf[k] = '\0';
            buf[utf8_safe_prefix_len(buf, k)] = '\0';

            /* Dump the line */
            Term_putstr(0, i + 2, -1, TERM_WHITE, buf);

            /* Count the printed lines */
            i++;
        }

        /* Prompt -- small files */
        if (size <= hgt - 5)
        {
            file_viewer_draw_prompt(hgt - 2, wid, false);
        }

        /* Prompt -- large files */
        else
        {
            file_viewer_draw_prompt(hgt - 2, wid, true);
        }

        ui_scroll_area_begin(0, hgt - 1, SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_scroll_area_set_indicator(line, MAX(0, size - (hgt - 5)));
        ui_scroll_area_set_keys('8', '2', '6', '4');
        ui_scroll_area_set_tap_key(ESCAPE);

        /* Get a keypress */
        ch = inkey();
        if (ch == UI_MENU_CLICK_WAKE_KEY && file_viewer_restart_at(line)) {
            return true;
        }
        ch = (char)steamdeck_menu_key(ch, '9', '3');

        dir = target_dir(ch);
        if (dir == 8 || dir == 2)
            ch = I2D(dir);

        bool controller_confirm =
            steamdeck_controls_active() && (ch == '\r' || ch == '\n');

        /* Back up one line */
        if ((ch == '8') || (ch == '='))
        {
            line = line - 1;
            if (line < 0)
                line = 0;
        }

        /* Back up one full page */
        if (ch == '9')
        {
            line = line - (hgt - 5);
            if (line < 0)
                line = 0;
        }

        /* Advance one line */
        if ((ch == '2') || (!controller_confirm && ((ch == '\n') || (ch == '\r'))))
        {
            line = line + 1;
        }

        /* Advance one full page */
        if ((ch == '3') || (ch == ' ') || controller_confirm)
        {
            line = line + (hgt - 5);
        }

        /* Exit on escape */
        if (ch == ESCAPE)
            break;
    }

    ui_scroll_area_clear();

    /* Done */
    return (true);
}

static bool show_buffer_sized(cptr main_buffer, int line)
{
    if (!main_buffer)
        return false;
    if (!get_sdl_menu_bigger_font() && !utf8_has_non_ascii(main_buffer))
        return show_buffer_normal(main_buffer, line);
    file_viewer_grid_reset(true);
    int dir;
    char ch;
    int wid, hgt;
    int size = 0;
    int page_rows;
    cptr cursor;

    Term_get_size(&wid, &hgt);
    wid = MAX(1, wid);
    page_rows = MAX(1, hgt - 5);

    /* Count displayed rows, including every continuation of a long line. */
    for (cursor = main_buffer; *cursor;)
    {
        cptr end = strchr(cursor, '\n');
        int length = end ? (int)(end - cursor) : (int)strlen(cursor);
        size += file_viewer_wrapped_rows(cursor, length, wid);
        cursor += length + (end ? 1 : 0);
    }

    while (true)
    {
        int next = 0;
        int row = 0;
        Term_clear();
        file_viewer_grid_reset(viewer_grid);
        line = MAX(0, MIN(line, size - page_rows));

        for (cursor = main_buffer; *cursor && row < page_rows;)
        {
            cptr end = strchr(cursor, '\n');
            int length = end ? (int)(end - cursor) : (int)strlen(cursor);
            cptr segment = cursor;
            int remaining = length;
            do
            {
                int count = file_viewer_wrap_length(segment, remaining, wid);
                if (next++ >= line)
                {
                    file_viewer_put(row + 2, segment, 0, count, TERM_WHITE);
                    ++row;
                }
                segment += count;
                remaining -= count;
            } while (remaining > 0 && row < page_rows);
            cursor += length + (end ? 1 : 0);
        }

        /* Prompt -- small files */
        if (size <= page_rows)
        {
            file_viewer_draw_prompt(hgt - 2, wid, false);
        }

        /* Prompt -- large files */
        else
        {
            file_viewer_draw_prompt(hgt - 2, wid, true);
        }

        ui_scroll_area_begin(0, hgt - 1, SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_scroll_area_set_indicator(line, MAX(0, size - page_rows));
        ui_scroll_area_set_keys('8', '2', '6', '4');
        ui_scroll_area_set_tap_key(ESCAPE);

        /* Get a keypress */
        ch = inkey();
        if (ch == UI_MENU_CLICK_WAKE_KEY && file_viewer_restart_at(line)) {
            return true;
        }
        ch = (char)steamdeck_menu_key(ch, '9', '3');

        dir = target_dir(ch);
        if (dir == 8 || dir == 2)
            ch = I2D(dir);

        bool controller_confirm =
            steamdeck_controls_active() && (ch == '\r' || ch == '\n');

        /* Back up one line */
        if ((ch == '8') || (ch == '='))
        {
            line = line - 1;
            if (line < 0)
                line = 0;
        }

        /* Back up one full page */
        if (ch == '9')
        {
            line = line - (page_rows);
            if (line < 0)
                line = 0;
        }

        /* Advance one line */
        if ((ch == '2') || (!controller_confirm && ((ch == '\n') || (ch == '\r'))))
        {
            line = line + 1;
        }

        /* Advance one full page */
        if ((ch == '3') || (ch == ' ') || controller_confirm)
        {
            line = line + (page_rows);
        }

        /* Exit on escape */
        if (ch == ESCAPE)
            break;
    }

    ui_scroll_area_clear();

    /* Done */
    return (true);
}

/*
 * Recursive file perusal.
 *
 * Return false on "?", otherwise true.
 *
 * Process various special text in the input file, including the "menu"
 * structures used by the "help file" system.
 *
 * This function could be made much more efficient with the use of "seek"
 * functionality, especially when moving backwards through a file, or
 * forwards through a file by less than a page at a time.  XXX XXX XXX
 *
 * Consider using a temporary file, in which special lines do not appear,
 * and which could be pre-padded to 80 characters per line, to allow the
 * use of perfect seeking.  XXX XXX XXX
 *
 * Allow the user to "save" the current file.  XXX XXX XXX
 */
static bool show_file_sized(cptr name, cptr what, int line);

static bool show_file_normal(cptr name, cptr what, int line)
{
    cptr original_name = name;
    int original_line = line;
    int i, k, n;

    char ch;

    /* Number of "real" lines passed by */
    int next = 0;

    /* Number of "real" lines in the file */
    int size;

    /* Backup value for "line" */
    int back = 0;

    /* This screen has sub-screens */
    bool menu = false;

    /* Case sensitive search */
    bool case_sensitive = false;

    /* Current help file */
    SDL_IOStream* fff = NULL;

    /* Find this string (if any) */
    char* find = NULL;

    /* Jump to this tag */
    cptr tag = NULL;

    /* Hold a string to find */
    char finder[80];

    /* Hold a string to show */
    char shower[80];

    /* Filename */
    char filename[1024];

    /* Describe this thing */
    char caption[128];

    /* Path buffer */
    char path[1024];

    /* General buffer */
    char buf[1024];

    /* Lower case version of the buffer, for searching */
    char lc_buf[1024];

    /* Sub-menu information */
    char hook[26][32];

    int wid, hgt;

    /* Wipe finder */
    SDL_strlcpy(finder, "", sizeof(finder));

    /* Wipe shower */
    SDL_strlcpy(shower, "", sizeof(shower));

    /* Wipe caption */
    SDL_strlcpy(caption, "", sizeof(caption));

    /* Wipe the hooks */
    for (i = 0; i < 26; i++)
        hook[i][0] = '\0';

    /* Get size */
    Term_get_size(&wid, &hgt);

    /* Copy the filename */
    SDL_strlcpy(filename, name, sizeof(filename));

    n = strlen(filename);

    /* Extract the tag from the filename */
    for (i = 0; i < n; i++)
    {
        if (filename[i] == '#')
        {
            filename[i] = '\0';
            tag = filename + i + 1;
            break;
        }
    }

    /* Redirect the name */
    name = filename;

    /* Hack XXX XXX XXX */
    if (what)
    {
        /* Caption */
        SDL_strlcpy(caption, what, sizeof(caption));

        /* Get the filename */
        SDL_strlcpy(path, name, sizeof(path));

        log_debug("Opening help file: %s", path);

        /* Open */
        fff = sdl_fopen(path, "r");
    }

    /* Oops */
    if (!fff)
    {
        log_warn("Failed to open help file: %s", name);
        /* Message */
        msg_format("Cannot open '%s'.", name);
        message_flush();

        /* Oops */
        return (true);
    }

    log_debug("Successfully opened help file: %s", name);

    /* Pre-Parse the file */
    while (true)
    {
        /* Read a line or stop */
        if (sdl_fgets(fff, buf, sizeof(buf)))
            break;

        /* XXX Parse "menu" items */
        if (prefix(buf, "***** "))
        {
            char b1 = '[', b2 = ']';

            /* Notice "menu" requests */
            if ((buf[6] == b1) && isalpha((unsigned char)buf[7])
                && (buf[8] == b2) && (buf[9] == ' '))
            {
                /* This is a menu file */
                menu = true;

                /* Extract the menu item */
                k = A2I(buf[7]);

                /* Store the menu item (if valid) */
                if ((k >= 0) && (k < 26))
                    SDL_strlcpy(hook[k], buf + 10, sizeof(hook[0]));
            }
            /* Notice "tag" requests */
            else if (buf[6] == '<')
            {
                if (tag)
                {
                    /* Remove the closing '>' of the tag */
                    buf[strlen(buf) - 1] = '\0';

                    /* Compare with the requested tag */
                    if (streq(buf + 7, tag))
                    {
                        /* Remember the tagged line */
                        line = next;
                    }
                }
            }

            /* Skip this */
            continue;
        }

        /* Generated reports can exceed a normal page too. Preserve the
         * original filename, tag and starting line when switching viewers. */
        if ((int)strlen(buf) > wid)
        {
            sdl_fclose(fff);
            return show_file_sized(original_name, what, original_line);
        }

        /* Count the "real" lines */
        next++;
    }

    /* Save the number of "real" lines */
    size = next;

    /* Display the file */
    while (true)
    {
        /* Clear screen */
        Term_clear();

        /* Restrict the visible range */
        if (line > (size - (hgt - 5)))
            line = size - (hgt - 5);
        if (line < 0)
            line = 0;

        /* Re-open the file if needed */
        if (next > line)
        {
            /* Close it */
            sdl_fclose(fff);

            /* Hack -- Re-Open the file */
            fff = sdl_fopen(path, "r");

            /* Oops */
            if (!fff)
                return (true);

            /* File has been restarted */
            next = 0;
        }

        /* Goto the selected line */
        while (next < line)
        {
            /* Get a line */
            if (sdl_fgets(fff, buf, sizeof(buf)))
                break;

            /* Skip tags/links */
            if (prefix(buf, "***** "))
                continue;

            /* Count the lines */
            next++;
        }

        /* Dump the next lines of the file */
        for (i = 0; i < hgt - 5;)
        {
            /* Hack -- track the "first" line */
            if (!i)
                line = next;

            /* Get a line of the file or stop */
            if (sdl_fgets(fff, buf, sizeof(buf)))
                break;

            /* Hack -- skip "special" lines */
            if (prefix(buf, "***** "))
                continue;

            /* Count the "real" lines */
            next++;

            /* Make a copy of the current line for searching */
            SDL_strlcpy(lc_buf, buf, sizeof(lc_buf));

            /* Make the line lower case */
            if (!case_sensitive)
                string_lower(lc_buf);

            /* Hack -- keep searching */
            if (find && !i && !strstr(lc_buf, find))
                continue;

            /* Hack -- stop searching */
            find = NULL;

            /* Dump the line */
            Term_putstr(0, i + 2, -1, TERM_WHITE, buf);

            /* Hilite "shower" */
            if (shower[0])
            {
                cptr str = lc_buf;

                /* Display matches */
                while ((str = strstr(str, shower)) != NULL)
                {
                    int len = strlen(shower);

                    /* Display the match */
                    Term_putstr(str - lc_buf, i + 2, len, TERM_YELLOW,
                        &buf[str - lc_buf]);

                    /* Advance */
                    str += len;
                }
            }

            /* Count the printed lines */
            i++;
        }

        /* Hack -- failed search */
        if (find)
        {
            bell(ui_text("Search string not found!"));
            line = back;
            find = NULL;
            continue;
        }

        /* Show a general "title" */
        //		prt(format("[%s %s, %s, Line %d-%d/%d]", VERSION_NAME,
        // VERSION_STRING, 	           caption, line, line + hgt - 4, size),
        // 0, 0);

        /* Prompt -- menu screen */
        if (menu)
        {
            /* Wait for it */
            {
                const char* variants[] = {
                    ui_text("Number select  Esc exit"),
                    ui_text("Esc exit")
                };
                terminal_prompt_put_variant(0, hgt - 1, wid, TERM_SLATE,
                    false, variants, N_ELEMENTS(variants));
            }
        }

        /* Prompt -- small files */
        else if (size <= hgt - 5)
        {
            file_viewer_draw_prompt(hgt - 2, wid, false);
        }

        /* Prompt -- large files */
        else
        {
            file_viewer_draw_prompt(hgt - 2, wid, true);
        }

        /* Get a keypress */
        ch = inkey();
        if (ch == UI_MENU_CLICK_WAKE_KEY && file_viewer_restart_at(line)) {
            sdl_fclose(fff);
            return true;
        }
        ch = (char)steamdeck_menu_key(ch, '9', '3');
        bool controller_confirm =
            steamdeck_controls_active() && (ch == '\r' || ch == '\n');

        /* Exit the help */
        if (ch == '?')
            break;

        /* Toggle case sensitive on/off */
        if (ch == '!')
        {
            case_sensitive = !case_sensitive;
        }

        /* Try showing */
        if (ch == '&')
        {
            /* Get "shower" */
            (void)get_string_panel(ui_text("Highlight text"), shower,
                sizeof(shower));

            /* Make the "shower" lowercase */
            if (!case_sensitive)
                string_lower(shower);
        }

        /* Try finding */
        if (ch == '/')
        {
            /* Get "finder" */
            if (get_string_panel(ui_text("Find text"), finder, sizeof(finder)))
            {
                /* Find it */
                find = finder;
                back = line;
                line = line + 1;

                /* Make the "finder" lowercase */
                if (!case_sensitive)
                    string_lower(finder);

                /* Show it */
                SDL_strlcpy(shower, finder, sizeof(shower));
            }
        }

        /* Go to a specific line */
        if (ch == '#')
        {
            char tmp[80];
            SDL_strlcpy(tmp, "0", sizeof(tmp));
            if (get_string_panel(ui_text("Go to line"), tmp, sizeof(tmp)))
            {
                line = atoi(tmp);
            }
        }

        /* Back up one line */
        if ((ch == '8') || (ch == '='))
        {
            line = line - 1;
            if (line < 0)
                line = 0;
        }

        /* Back up one half page */
        if (ch == '_')
        {
            line = line - ((hgt - 5) / 2);
        }

        /* Back up one full page */
        if ((ch == '9') || (ch == '-'))
        {
            line = line - (hgt - 5);
        }

        /* Back to the top */
        if (ch == '7')
        {
            line = 0;
        }

        /* Advance one line */
        if ((ch == '2') || (!controller_confirm && ((ch == '\n') || (ch == '\r'))))
        {
            line = line + 1;
        }

        /* Advance one half page */
        if (ch == '+')
        {
            line = line + ((hgt - 5) / 2);
        }

        /* Advance one full page */
        if ((ch == '3') || (ch == ' ') || controller_confirm)
        {
            line = line + (hgt - 5);
        }

        /* Advance to the bottom */
        if (ch == '1')
        {
            line = size;
        }

        /* Exit on escape */
        if (ch == ESCAPE)
            break;
    }

    /* Close the file */
    sdl_fclose(fff);

    /* Done */
    return (ch != '?');
}

static bool show_file_sized(cptr name, cptr what, int line)
{
    file_viewer_grid_reset(true);
    int i, k, n;

    char ch;

    /* Number of "real" lines passed by */
    int next = 0;

    /* Number of "real" lines in the file */
    int size;

    /* Backup value for "line" */
    int back = 0;

    /* This screen has sub-screens */
    bool menu = false;

    /* Case sensitive search */
    bool case_sensitive = false;

    /* Current help file */
    SDL_IOStream* fff = NULL;

    /* Find this string (if any) */
    char* find = NULL;

    /* Jump to this tag */
    cptr tag = NULL;

    /* Hold a string to find */
    char finder[80];

    /* Hold a string to show */
    char shower[80];

    /* Filename */
    char filename[1024];

    /* Describe this thing */
    char caption[128];

    /* Path buffer */
    char path[1024];

    /* General buffer */
    char buf[1024];

    /* Lower case version of the buffer, for searching */
    char lc_buf[1024];

    /* Sub-menu information */
    char hook[26][32];

    int wid, hgt;
    int page_rows;
    int source_line = 0;
    int requested_line = line;

    /* Wipe finder */
    SDL_strlcpy(finder, "", sizeof(finder));

    /* Wipe shower */
    SDL_strlcpy(shower, "", sizeof(shower));

    /* Wipe caption */
    SDL_strlcpy(caption, "", sizeof(caption));

    /* Wipe the hooks */
    for (i = 0; i < 26; i++)
        hook[i][0] = '\0';

    /* Get size */
    Term_get_size(&wid, &hgt);
    wid = MAX(1, wid);
    page_rows = MAX(1, hgt - 5);

    /* Copy the filename */
    SDL_strlcpy(filename, name, sizeof(filename));

    n = strlen(filename);

    /* Extract the tag from the filename */
    for (i = 0; i < n; i++)
    {
        if (filename[i] == '#')
        {
            filename[i] = '\0';
            tag = filename + i + 1;
            break;
        }
    }

    /* Redirect the name */
    name = filename;

    /* Hack XXX XXX XXX */
    if (what)
    {
        /* Caption */
        SDL_strlcpy(caption, what, sizeof(caption));

        /* Get the filename */
        SDL_strlcpy(path, name, sizeof(path));

        log_debug("Opening help file: %s", path);

        /* Open */
        fff = sdl_fopen(path, "r");
    }

    /* Oops */
    if (!fff)
    {
        log_warn("Failed to open help file: %s", name);
        /* Message */
        msg_format("Cannot open '%s'.", name);
        message_flush();

        /* Oops */
        return (true);
    }

    log_debug("Successfully opened help file: %s", name);

    /* Pre-Parse the file */
    while (true)
    {
        /* Read a line or stop */
        if (sdl_fgets(fff, buf, sizeof(buf)))
            break;

        /* XXX Parse "menu" items */
        if (prefix(buf, "***** "))
        {
            char b1 = '[', b2 = ']';

            /* Notice "menu" requests */
            if ((buf[6] == b1) && isalpha((unsigned char)buf[7])
                && (buf[8] == b2) && (buf[9] == ' '))
            {
                /* This is a menu file */
                menu = true;

                /* Extract the menu item */
                k = A2I(buf[7]);

                /* Store the menu item (if valid) */
                if ((k >= 0) && (k < 26))
                    SDL_strlcpy(hook[k], buf + 10, sizeof(hook[0]));
            }
            /* Notice "tag" requests */
            else if (buf[6] == '<')
            {
                if (tag)
                {
                    /* Remove the closing '>' of the tag */
                    buf[strlen(buf) - 1] = '\0';

                    /* Compare with the requested tag */
                    if (streq(buf + 7, tag))
                    {
                        /* Remember the tagged line */
                        line = next;
                    }
                }
            }

            /* Skip this */
            continue;
        }

        /* Source-line entry points still land at the start of that line. */
        if (!tag && source_line == requested_line)
            line = next;
        source_line++;
        lore_copy(buf, sizeof(buf), buf);
        next += file_viewer_wrapped_rows(buf, (int)strlen(buf), wid);
    }

    /* Save the number of "real" lines */
    size = next;

    /* Display the file */
    while (true)
    {
        /* Clear screen */
        Term_clear();

        /* Restrict the visible range */
        if (!find && line > (size - page_rows))
            line = size - (page_rows);
        if (line < 0)
            line = 0;

        file_viewer_grid_reset(viewer_grid);
        /* Restart for each page so a continuation row can be the first row.
         * Keep source text intact for search and highlight across wrap points. */
        sdl_fclose(fff);
        fff = sdl_fopen(path, "r");
        if (!fff)
            return true;
        next = 0;

        for (i = 0; i < page_rows;)
        {
            int length;
            int offset = 0;
            bool searching = find != NULL;
            cptr found;

            if (sdl_fgets(fff, buf, sizeof(buf)))
                break;
            if (prefix(buf, "***** "))
                continue;

            lore_copy(buf, sizeof(buf), buf);
            length = (int)strlen(buf);
            SDL_strlcpy(lc_buf, buf, sizeof(lc_buf));
            if (!case_sensitive)
                string_lower(lc_buf);
            found = searching ? strstr(lc_buf, find) : NULL;

            do
            {
                int count = file_viewer_wrap_length(buf + offset,
                    length - offset, wid);
                int current = next++;
                if (current < line)
                {
                    offset += count;
                    continue;
                }
                if (searching)
                {
                    /* Start at the wrapped row containing the match. */
                    while (found && found - lc_buf < offset)
                        found = strstr(found + 1, find);
                    if (!found || found - lc_buf >= offset + MAX(1, count))
                    {
                        offset += count;
                        continue;
                    }
                    find = NULL;
                    searching = false;
                }
                if (!i)
                    line = current;
                int drawn = 0;

                if (shower[0])
                {
                    cptr match = lc_buf;
                    int match_len = (int)strlen(shower);
                    while ((match = strstr(match, shower)) != NULL)
                    {
                        int begin = MAX(offset, (int)(match - lc_buf));
                        int end = MIN(offset + count,
                            (int)(match - lc_buf) + match_len);
                        if (end > begin)
                        {
                            file_viewer_put(i + 2, buf + offset, drawn,
                                begin - offset, TERM_WHITE);
                            file_viewer_put(i + 2, buf + offset, begin - offset,
                                end - offset, TERM_YELLOW);
                            drawn = end - offset;
                        }
                        match += match_len;
                    }
                }
                file_viewer_put(i + 2, buf + offset, drawn, count, TERM_WHITE);
                ++i;
                offset += count;
            } while (offset < length && i < page_rows);
        }

        /* Hack -- failed search */
        if (find)
        {
            bell(ui_text("Search string not found!"));
            line = back;
            find = NULL;
            continue;
        }

        /* Show a general "title" */
        //		prt(format("[%s %s, %s, Line %d-%d/%d]", VERSION_NAME,
        // VERSION_STRING, 	           caption, line, line + hgt - 4, size),
        // 0, 0);

        /* Prompt -- menu screen */
        if (menu)
        {
            /* Wait for it */
            {
                const char* variants[] = {
                    ui_text("Number select  Esc exit"),
                    ui_text("Esc exit")
                };
                terminal_prompt_put_variant(0, hgt - 1, wid, TERM_SLATE,
                    false, variants, N_ELEMENTS(variants));
            }
        }

        /* Prompt -- small files */
        else if (size <= page_rows)
        {
            file_viewer_draw_prompt(hgt - 2, wid, false);
        }

        /* Prompt -- large files */
        else
        {
            file_viewer_draw_prompt(hgt - 2, wid, true);
        }

        ui_scroll_area_begin(0, hgt - 1, SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_scroll_area_set_indicator(line, MAX(0, size - page_rows));
        ui_scroll_area_set_keys('8', '2', '6', '4');
        ui_scroll_area_set_tap_key(ESCAPE);

        /* Get a keypress */
        ch = inkey();
        if (ch == UI_MENU_CLICK_WAKE_KEY && file_viewer_restart_at(line)) {
            sdl_fclose(fff);
            return true;
        }
        ch = (char)steamdeck_menu_key(ch, '9', '3');
        bool controller_confirm =
            steamdeck_controls_active() && (ch == '\r' || ch == '\n');

        /* Exit the help */
        if (ch == '?')
            break;

        /* Toggle case sensitive on/off */
        if (ch == '!')
        {
            case_sensitive = !case_sensitive;
        }

        /* Try showing */
        if (ch == '&')
        {
            /* Get "shower" */
            (void)get_string_panel(ui_text("Highlight text"), shower,
                sizeof(shower));

            /* Make the "shower" lowercase */
            if (!case_sensitive)
                string_lower(shower);
        }

        /* Try finding */
        if (ch == '/')
        {
            /* Get "finder" */
            if (get_string_panel(ui_text("Find text"), finder, sizeof(finder)))
            {
                /* Find it */
                find = finder;
                back = line;
                line = line + 1;

                /* Make the "finder" lowercase */
                if (!case_sensitive)
                    string_lower(finder);

                /* Show it */
                SDL_strlcpy(shower, finder, sizeof(shower));
            }
        }

        /* Go to a specific line */
        if (ch == '#')
        {
            char tmp[80];
            SDL_strlcpy(tmp, "0", sizeof(tmp));
            if (get_string_panel(ui_text("Go to line"), tmp, sizeof(tmp)))
            {
                line = file_viewer_source_row(path, MAX(0, atoi(tmp)), wid);
            }
        }

        /* Back up one line */
        if ((ch == '8') || (ch == '='))
        {
            line = line - 1;
            if (line < 0)
                line = 0;
        }

        /* Back up one half page */
        if (ch == '_')
        {
            line = line - ((page_rows) / 2);
        }

        /* Back up one full page */
        if ((ch == '9') || (ch == '-'))
        {
            line = line - (page_rows);
        }

        /* Back to the top */
        if (ch == '7')
        {
            line = 0;
        }

        /* Advance one line */
        if ((ch == '2') || (!controller_confirm && ((ch == '\n') || (ch == '\r'))))
        {
            line = line + 1;
        }

        /* Advance one half page */
        if (ch == '+')
        {
            line = line + ((page_rows) / 2);
        }

        /* Advance one full page */
        if ((ch == '3') || (ch == ' ') || controller_confirm)
        {
            line = line + (page_rows);
        }

        /* Advance to the bottom */
        if (ch == '1')
        {
            line = size;
        }

        /* Exit on escape */
        if (ch == ESCAPE)
            break;
    }

    ui_scroll_area_clear();

    /* Close the file */
    sdl_fclose(fff);

    /* Done */
    return (ch != '?');
}

/* Preserve the caller's reading surface when a viewer opens inside a menu. */
bool show_buffer(cptr main_buffer, int line)
{
    main_buffer = ui_render_text(main_buffer);
    enum sdl_menu_font menu = sdl_terminal_menu_font();
    sdl_push_terminal_menu_scale_for(menu == SDL_MENU_FONT_NONE ? SDL_MENU_FONT_HELP : menu);
    file_viewer_redraw redraw = { false, line };
    file_viewer_redraw* previous = current_viewer_redraw;
    current_viewer_redraw = &redraw;
    bool result;
    do {
        redraw.restart = false;
        result = show_buffer_sized(main_buffer, line);
        file_viewer_grid_reset(false);
        line = redraw.line;
    } while (redraw.restart);
    current_viewer_redraw = previous;
    sdl_pop_terminal_menu_scale();
    return result;
}

bool show_file(cptr name, cptr what, int line)
{
    enum sdl_menu_font menu = sdl_terminal_menu_font();
    sdl_push_terminal_menu_scale_for(menu == SDL_MENU_FONT_NONE ? SDL_MENU_FONT_HELP : menu);
    file_viewer_redraw redraw = { false, line };
    file_viewer_redraw* previous = current_viewer_redraw;
    current_viewer_redraw = &redraw;
    bool result;
    do {
        redraw.restart = false;
        result = get_sdl_menu_bigger_font() ? show_file_sized(name, what, line)
                                            : show_file_normal(name, what, line);
        file_viewer_grid_reset(false);
        line = redraw.line;
    } while (redraw.restart);
    current_viewer_redraw = previous;
    sdl_pop_terminal_menu_scale();
    return result;
}
