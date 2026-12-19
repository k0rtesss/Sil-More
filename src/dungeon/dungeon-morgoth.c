/* File: dungeon/dungeon-morgoth.c */

#include "angband.h"
#include "ui/ui-language.h"
#include "dungeon-internal.h"

void morgoth_prompt_controller_label(int binding, const char* fallback,
    char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    sdl_gamepad_action_binding_short_label(binding, buf, buflen);
    if (!buf[0] || streq(buf, "(unbound)") || streq(buf, "Multiple"))
        SDL_strlcpy(buf, fallback ? fallback : "", buflen);
}

static bool morgoth_prompt_confirm_key(int ch)
{
    if (steamdeck_controls_active() && ch == steamdeck_confirm_key())
        return true;

    return portable_controls_active()
        && ((ch == ' ') || (ch == '\r') || (ch == '\n'));
}

static bool morgoth_prompt_cancel_key(int ch)
{
    if (steamdeck_controls_active() && ch == steamdeck_back_key()
        && ch != steamdeck_confirm_key())
        return true;

    return (ch == ESCAPE);
}

bool confirm_enter_morgoth_hall(void)
{
    char ch;
    int wid, hgt;
    int title_row;
    int body_row;
    int prompt_row;
    bool compact;

    static const char* text_wide[] = {
        "Beyond this passage lies the black hall of Morgoth Bauglir,",
        "the Dark Enemy, and the last of the Iron Hells.",
        "",
        "If you pass within, you may not return until you bear a Silmaril.",
        "Steel yourself: to enter is to choose doom or glory.",
        NULL,
    };
    static const char* text_compact[] = {
        "Beyond this passage lies the black hall",
        "of Morgoth Bauglir, the Dark Enemy,",
        "and the last of the Iron Hells.",
        "",
        "Pass within; return only with a Silmaril.",
        "Steel yourself: enter and choose doom or glory.",
        NULL,
    };
    const char** text;

    /* Paranoia */
    message_flush();

    /* Save the gameplay screen and hide supporting panes while the warning is
     * active, so the message log does not show through the full-screen text. */
    screen_save();
    screen_push_supporting_panes_hidden();

    /* Get terminal size after switching to the full-screen layout. */
    Term_get_size(&wid, &hgt);
    compact = (wid < 64) || (hgt <= 18);
    text = compact ? text_compact : text_wide;
    title_row = (hgt <= 16) ? 0 : (compact ? 1 : 2);
    body_row = (hgt <= 16) ? 2 : (compact ? 3 : 6);
    prompt_row = MAX(body_row + 1, hgt - 8);
    Term_clear();

    /* A narrow Term may have room for the English warning but not its
     * UTF-8 bytes. In that case the measured yes/no panel owns the whole
     * warning. Keep the same confirmation keys in either presentation. */
    cptr title = ui_text("The Iron Gates of Angband");
    bool panel = (int)strlen(title) >= wid;
    for (int i = 0; text[i]; ++i)
        if ((int)strlen(ui_text(text[i])) >= wid)
            panel = true;
    char warning[1536];
    if (panel)
    {
        strnfmt(warning, sizeof(warning), "%s\n\n%s %s\n\n%s %s\n\n%s", title,
            ui_text(text_wide[0]), ui_text(text_wide[1]),
            ui_text(text_wide[3]), ui_text(text_wide[4]),
            ui_text("Enter Morgoth's hall?"));
    }

    /* Title */
    if (!panel)
    {
        int col = (wid - (int)strlen(title)) / 2;
        if (col < 1)
            col = 1;
        Term_putstr(col, title_row, -1, TERM_L_RED, title);
    }

    /* Body */
    if (!panel)
    {
        int row = body_row;
        for (int i = 0; text[i] && row < hgt - 5; ++i)
        {
            const char* line = ui_text(text[i]);
            if (!line[0])
            {
                row++;
                continue;
            }

            int len = (int)strlen(line);
            int col = (wid - len) / 2;
            if (col < 1)
                col = 1;

            byte attr = (i == 3) ? TERM_L_RED : TERM_WHITE;
            Term_putstr(col, row, -1, attr, line);
            row++;
        }
    }

    bool steamdeck = steamdeck_controls_active();

    /* Prompt */
    {
        char prompt[256];

        if (steamdeck)
        {
            char confirm_label[16];
            char back_label[16];

            morgoth_prompt_controller_label(steamdeck_confirm_key(), "A",
                confirm_label, sizeof(confirm_label));
            morgoth_prompt_controller_label(steamdeck_back_key(), "B",
                back_label, sizeof(back_label));
            strnfmt(prompt, sizeof(prompt), ui_text("Enter Morgoth's hall? [%s/%s]"),
                confirm_label, back_label);
        }
        else
        {
            SDL_utf8strlcpy(prompt, ui_text(portable_controls_active()
                    ? "Enter Morgoth's hall? [y/n/sp]"
                    : "Enter Morgoth's hall? [y/n]"),
                sizeof(prompt));
        }

        int col = (wid - (int)strlen(prompt)) / 2;
        if (col < 1)
            col = 1;
        if (!panel)
            Term_putstr(col, prompt_row, -1, TERM_YELLOW, prompt);
    }
    if (panel)
        sdl_touch_pane_begin_yes_no_prompt(warning);
    else
        sdl_touch_pane_begin_yes_no_prompt_lower(ui_text("Enter Morgoth's hall?"));
    Term_fresh();

    /* Get an acceptable answer */
    while (true)
    {
        ch = inkey();
        if (quick_messages)
            break;
        if (morgoth_prompt_cancel_key(ch))
            break;
        if (strchr("YyNn", ch) || morgoth_prompt_confirm_key(ch))
            break;
        bell("Illegal response to a 'yes/no' question!");
    }

    /* Restore screen */
    sdl_touch_pane_end_yes_no_prompt();
    screen_pop_supporting_panes_hidden();
    screen_load();

    /* Normal negation */
    if ((ch != 'Y') && (ch != 'y') && !morgoth_prompt_confirm_key(ch))
        return (false);

    return (true);
}

bool preconfirm_enter_morgoth_hall(void)
{
    if (!confirm_enter_morgoth_hall())
        return false;
    morgoth_entry_preconfirmed = true;
    return true;
}
