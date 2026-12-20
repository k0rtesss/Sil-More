#include "angband.h"
#include "externs.h"
#include "sdl-config.h"
#include "tutorial/tutorial.h"
#include "ui/menu-click.h"
#include "ui/question.h"
#include "ui/ui-language.h"

enum ui_question_locale {
    UI_QUESTION_INTERFACE,
    UI_QUESTION_TUTORIAL,
    UI_QUESTION_LANGUAGE_PICKER,
    UI_QUESTION_PAGE,
};

cptr ui_question_interaction_help_once(void)
{
    if (!sdl_config_take_interaction_check_help())
        return "";

    return ui_text("Interaction check: choose an action, then the game rolls automatically. "
        "The displayed percentage is the success probability; a tie fails. "
        "Acting spends one turn. Closing this prompt or choosing Leave spends none. ");
}

/*
 * Rebuild the overlay panel for the current loop iteration.
 */
static void ui_question_show(cptr title, cptr desc,
    const ui_question_option* options,
    const object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int highlight, int* scroll_offset,
    bool scroll_follow_highlight, const ui_question_button* buttons,
    int button_count, bool desc_on_demand, enum ui_question_locale locale,
    int footer_count)
{
    char letter[4];
    bool localize = locale == UI_QUESTION_INTERFACE;
    bool show_keys = !footer_count || (sdl_menu_letters_enabled()
        && !sdl_touch_only_device_active());

    if (localize) {
        title = ui_text(title);
        desc = ui_text(desc);
    }
    sdl_question_menu_begin(title);
    if (footer_count)
        sdl_question_menu_use_page_buttons();
    if (locale == UI_QUESTION_TUTORIAL)
        sdl_question_menu_use_tutorial_fonts();
    if (locale == UI_QUESTION_LANGUAGE_PICKER)
        sdl_question_menu_use_language_picker_fonts();
    sdl_question_menu_set_scroll_offset_target(scroll_offset,
        scroll_follow_highlight);
    if ((anchor_y >= 0) && (anchor_x >= 0))
        sdl_question_menu_set_anchor_grid(anchor_y, anchor_x);
    if (desc && desc[0])
    {
        if (desc_on_demand)
            sdl_question_menu_set_help(desc);
        else
            sdl_question_menu_set_desc(desc);
    }

    for (int i = 0; i < count; i++)
    {
        byte attr = options[i].disabled ? TERM_L_DARK : options[i].attr;
        const object_type *icon = object_icons ? object_icons[i] : NULL;
        cptr label = options[i].label;
        if (localize && !icon) label = ui_text(label);

        if (i >= count - footer_count)
        {
            char shortcut[512];
            if (show_keys && options[i].key)
            {
                strnfmt(shortcut, sizeof(shortcut), "%c) %s", options[i].key, label);
                label = shortcut;
            }
            sdl_question_menu_add_button(i, label, attr);
            continue;
        }

        /* Keyless disabled rows describe the choices without becoming mouse
         * or controller targets. Keep their informational text readable. */
        if (!options[i].key && options[i].disabled)
        {
            sdl_question_menu_add_object_entry(-1, "", label,
                options[i].attr, icon);
            continue;
        }

        if (show_keys && options[i].key)
        {
            strnfmt(letter, sizeof(letter), "%c)", options[i].key);
            if (icon)
            {
                sdl_question_menu_add_object_entry(i, letter,
                    label, attr, icon);
            }
            else
            {
                sdl_question_menu_add_entry(i, letter, label, attr);
            }
        }
        else
        {
            if (icon)
            {
                sdl_question_menu_add_object_entry(i, "",
                    label, attr, icon);
            }
            else
            {
                sdl_question_menu_add_entry(i, "", label, attr);
            }
        }
    }
    for (int i = 0; buttons && i < button_count; i++)
        sdl_question_menu_add_button(buttons[i].choice,
            localize ? ui_text(buttons[i].label) : buttons[i].label,
            buttons[i].disabled ? TERM_L_DARK : buttons[i].attr);

    sdl_question_menu_set_highlight(highlight);
    sdl_question_menu_finish();
}

static const ui_question_button* ui_question_find_button(
    const ui_question_button* buttons, int button_count, int choice)
{
    for (int i = 0; buttons && i < button_count; i++)
    {
        if (buttons[i].choice == choice)
            return &buttons[i];
    }

    return NULL;
}

static int ui_question_next_enabled(const ui_question_option* options,
    int count, int highlight, int direction)
{
    for (int offset = 1; offset <= count; offset++)
    {
        int candidate = (highlight + direction * offset) % count;

        if (candidate < 0)
            candidate += count;
        if (!options[candidate].disabled)
            return candidate;
    }

    return highlight;
}

static void ui_question_unavailable(cptr reason)
{
    bell(reason && reason[0] ? reason : "That choice is not available.");
}

static int ui_question_ask_aux(cptr title, cptr desc,
    const ui_question_option* options,
    const object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int default_index, bool repaint_background,
    const ui_question_button* buttons, int button_count,
    bool desc_on_demand, const cptr disabled_reasons[],
    enum ui_question_locale locale, ui_question_page* page)
{
    int highlight;
    int result = -1;
    bool done = false;
    bool steamdeck = steamdeck_controls_active();
    bool saved_hide_cursor = hide_cursor;
    int scroll_offset = 0;
    int* scroll = page ? &page->scroll : &scroll_offset;
    bool scroll_follow_highlight = *scroll == 0;
    char which;

    if (!options || count <= 0)
        return -1;

    highlight = ((default_index >= 0) && (default_index < count))
        ? default_index
        : 0;
    if (options[highlight].disabled)
        highlight = ui_question_next_enabled(options, count, highlight, 1);

    if (repaint_background)
    {
        /* Flush pending -more- prompts before taking over input */
        message_flush();

        /* request_command may have erased the top line; repaint the map so the
         * overlay sits over a clean view while we block for input. */
        p_ptr->redraw |= (PR_MAP);
        handle_stuff();
    }
    /* A setup page replaces its predecessor in the same modal. Presenting
     * the bare terminal here or on return flashes its zoom controls between
     * choices. inkey() refreshes once the new page has been assembled. */
    if (!page) Term_fresh();

    /* The overlay panel owns the selection; never show the term cursor */
    hide_cursor = true;

    while (!done)
    {
        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_outside_cancel_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_question_show(title, desc, options, object_icons, count, anchor_y,
            anchor_x, highlight, scroll, scroll_follow_highlight,
            buttons, button_count, desc_on_demand, locale, page ? page->footer_count : 0);

        which = inkey();
        if (sdl_question_menu_take_touch_scrolled())
            scroll_follow_highlight = false;

        {
            int navigation = sdl_question_menu_take_navigation();

            if (navigation)
            {
                highlight = ui_question_next_enabled(options, count,
                    highlight, navigation);
                scroll_follow_highlight = true;
                continue;
            }
        }

        {
            int clicked_choice = 0;
            int click_action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&clicked_choice, &click_action))
            {
                if ((clicked_choice >= 0) && (clicked_choice < count))
                {
                    highlight = clicked_choice;

                    if (click_action == UI_MENU_CLICK_HOVER)
                        continue;

                    if (options[clicked_choice].disabled)
                    {
                        ui_question_unavailable(disabled_reasons
                            ? disabled_reasons[clicked_choice] : NULL);
                        continue;
                    }

                    result = clicked_choice;
                    done = true;
                }
                else
                {
                    const ui_question_button* button = ui_question_find_button(
                        buttons, button_count, clicked_choice);

                    if (button)
                    {
                        if (click_action == UI_MENU_CLICK_HOVER)
                            continue;
                        if (button->disabled)
                        {
                            ui_question_unavailable(NULL);
                            continue;
                        }

                        result = clicked_choice;
                        done = true;
                    }
                }
                continue;
            }
            else if (which == UI_MENU_CLICK_WAKE_KEY)
            {
                continue;
            }
        }

        if (desc_on_demand && sdl_question_menu_handle_help_key(which))
        {
            continue;
        }

        if ((which == ESCAPE)
            || (steamdeck && which == steamdeck_back_key()))
        {
            done = true;
            continue;
        }

        if (steamdeck && which == steamdeck_confirm_key())
            which = '\r';

        /* Exact shortcuts across both rows and buttons win before aliases.
         * Menus can deliberately offer distinct c/C or u/U actions. Explicit
         * shortcuts still take priority over numeric movement keys. */
        {
            bool matched = false;

            for (int pass = 0; pass < 2 && !matched; pass++)
            {
                for (int i = 0; i < count; i++)
                {
                    if (options[i].key && (pass == 0
                            ? which == options[i].key
                            : tolower((unsigned char)which)
                                == tolower((unsigned char)options[i].key)))
                    {
                        matched = true;
                        highlight = i;
                        if (options[i].disabled)
                            ui_question_unavailable(disabled_reasons
                                ? disabled_reasons[i] : NULL);
                        else
                        {
                            result = i;
                            done = true;
                        }
                        break;
                    }
                }
                for (int i = 0; !matched && buttons && i < button_count; i++)
                {
                    if (buttons[i].key && (pass == 0
                            ? which == buttons[i].key
                            : tolower((unsigned char)which)
                                == tolower((unsigned char)buttons[i].key)))
                    {
                        matched = true;
                        if (buttons[i].disabled)
                            ui_question_unavailable(NULL);
                        else
                        {
                            result = buttons[i].choice;
                            done = true;
                        }
                        break;
                    }
                }
            }

            if (matched)
                continue;
        }

        switch (which)
        {
        case '\r':
        case '\n':
        case ' ':
        case '6': /* right: select the highlighted answer */
        {
            if (options[highlight].disabled)
                ui_question_unavailable(disabled_reasons
                    ? disabled_reasons[highlight] : NULL);
            else
            {
                result = highlight;
                done = true;
            }
            break;
        }

        case '2': /* down: next answer */
        {
            highlight = ui_question_next_enabled(options, count, highlight, 1);
            scroll_follow_highlight = true;
            break;
        }

        case '8': /* up: previous answer */
        {
            highlight = ui_question_next_enabled(options, count, highlight, -1);
            scroll_follow_highlight = true;
            break;
        }

        default:
        {
            bell("Illegal response to question!");
            break;
        }
        }
    }

    hide_cursor = saved_hide_cursor;
    sdl_question_menu_clear();
    ui_menu_click_clear();
    if (!page) Term_fresh();

    return result;
}

int ui_question_ask(cptr title, cptr desc, const ui_question_option* options,
    int count, int anchor_y, int anchor_x, int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count, anchor_y,
        anchor_x, default_index, true, NULL, 0, false, NULL, UI_QUESTION_INTERFACE, NULL);
}

int ui_question_ask_with_reasons(cptr title, cptr desc,
    const ui_question_option* options, const cptr disabled_reasons[],
    int count, int anchor_y, int anchor_x, int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count, anchor_y,
        anchor_x, default_index, true, NULL, 0, false, disabled_reasons,
        UI_QUESTION_INTERFACE, NULL);
}

int ui_question_ask_objects(cptr title, cptr desc,
    const ui_question_option* options,
    const object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int default_index)
{
    return ui_question_ask_aux(title, desc, options, object_icons, count,
        anchor_y, anchor_x, default_index, true, NULL, 0, false, NULL, UI_QUESTION_INTERFACE, NULL);
}

int ui_question_ask_objects_with_help(cptr title, cptr desc,
    const ui_question_option* options,
    const object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int default_index)
{
    return ui_question_ask_aux(title, desc, options, object_icons, count,
        anchor_y, anchor_x, default_index, true, NULL, 0, true, NULL, UI_QUESTION_INTERFACE, NULL);
}

int ui_question_ask_overlay(cptr title, cptr desc,
    const ui_question_option* options, int count, int anchor_y, int anchor_x,
    int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count, anchor_y,
        anchor_x, default_index, false, NULL, 0, false, NULL, UI_QUESTION_INTERFACE, NULL);
}

int ui_question_ask_tutorial(cptr title, cptr desc,
    const ui_question_option* options, int count, int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count,
        UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, default_index, false,
        NULL, 0, false, NULL, UI_QUESTION_TUTORIAL, NULL);
}

int ui_question_ask_language(cptr title, cptr desc,
    const ui_question_option* options, int count, int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count,
        UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, default_index, false,
        NULL, 0, false, NULL, UI_QUESTION_LANGUAGE_PICKER, NULL);
}

int ui_question_ask_page(cptr title, cptr desc,
    const ui_question_option* options, int count, ui_question_page* page,
    int default_index, bool language_picker)
{
    return ui_question_ask_aux(title, desc, options, NULL, count,
        UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, default_index, false,
        NULL, 0, false, NULL,
        language_picker ? UI_QUESTION_LANGUAGE_PICKER : UI_QUESTION_PAGE,
        page);
}

int ui_question_ask_overlay_buttons(cptr title, cptr desc,
    const ui_question_option* options, int count,
    const ui_question_button* buttons, int button_count, int anchor_y,
    int anchor_x, int default_index)
{
    return ui_question_ask_aux(title, desc, options, NULL, count, anchor_y,
        anchor_x, default_index, false, buttons, button_count, false, NULL, UI_QUESTION_INTERFACE, NULL);
}
