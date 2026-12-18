/*
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 *
 * This software may be copied and distributed for educational, research,
 * and not for profit purposes provided that this copyright and statement
 * are included in all such copies.  Other copyrights may also apply.
 */
#include "angband.h"
#include "tutorial/tutorial-game.h"
#include "tutorial/tutorial.h"
#include "ui/help.h"
#include "ui/ui-language.h"
#include "support/utf8.h"
#include "externs.h"
#include "log/log.h"
#include "sdl-config.h"
#include "sdl-sound.h"
#include "ui/command-reference.h"
#include "ui/question.h"
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#define HELP_SOURCE_PAGE_COUNT 15

/* Drop-in replacement for show_help_screen(int i)
 * Adds a tiny role-based colour shim for consistent, accessible styling.
 *
 * Extras in this version:
 *  - Element-specific roles (darkness, poison, cold, fire, +light, lightning, acid)
 *  - Page 8: controller controls, with a drawn layout and live bindings.
 *  - Page 10: a tile-based, fully explained combat-roll example.
 *
 * Usage: paste this whole block where show_help_screen is defined. It only
 * depends on c_put_str() and the TERM_* colour constants already in your codebase.
 */

/* -------- Role-based colour shim ---------------------------------------- */

typedef enum {
    ROLE_HEADER,  /* Page title */
    ROLE_SECTION, /* Section headings */
    ROLE_BODY,    /* Main body text */
    ROLE_SUBTLE,  /* Hints/parentheticals */
    ROLE_GOOD,    /* Positive things, boons, successes */
    ROLE_WARN,    /* Caution/thresholds */
    ROLE_BAD,     /* Harmful/danger state */
    ROLE_TERM,    /* Game terms/keywords */
    ROLE_KEY,     /* Literal keys and glyphs in docs (NOT gameplay glyphs) */
    ROLE_UI,      /* Meta UI labels (menus, screens) */
    /* Element roles (so we can colour by element consistently) */
    ROLE_ELEM_FIRE,
    ROLE_ELEM_COLD,
    ROLE_ELEM_POISON,
    ROLE_ELEM_DARKNESS,
    ROLE_ELEM_LIGHT,
    ROLE__COUNT
} color_role_t;

/* Default theme (dark background). You can swap values at runtime if you add a menu hook. */
static int HELP_THEME[ROLE__COUNT] = {
    [ROLE_HEADER]       = TERM_L_WHITE + TERM_SHADE,
    [ROLE_SECTION]      = TERM_YELLOW,
    [ROLE_BODY]         = TERM_L_WHITE,
    [ROLE_SUBTLE]       = TERM_SLATE,
    [ROLE_GOOD]         = TERM_L_GREEN,
    [ROLE_WARN]         = TERM_ORANGE,
    [ROLE_BAD]          = TERM_L_RED,
    [ROLE_TERM]         = TERM_L_BLUE,
    [ROLE_KEY]          = TERM_WHITE,
    [ROLE_UI]           = TERM_UMBER,
    /* Elements per user request */
    [ROLE_ELEM_FIRE]        = TERM_L_RED,
    [ROLE_ELEM_COLD]        = TERM_BLUE,   /* cold -> blue */
    [ROLE_ELEM_POISON]      = TERM_L_GREEN,  /* poison -> green */
    [ROLE_ELEM_DARKNESS]    = TERM_L_DARK,   /* darkness -> dark */
    [ROLE_ELEM_LIGHT]       = TERM_YELLOW,   /* light/radiance */
};

static inline void put_role(color_role_t role, const char *s, int row, int col) {
    c_put_str(HELP_THEME[role], lore_text(s), row, col);
}

static int help_span_advance(cptr text, int canonical_width)
{
    if (!streq(tutorial_language(), "en")) return canonical_width;
    return canonical_width + (int)strlen(lore_text(text)) - (int)strlen(text);
}


void binding_action_label(int binding, char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    switch (binding) {
    case GAMEPAD_BIND_NONE:
        SDL_strlcpy(buf, "Unbound", buflen);
        return;
    case TOUCH_PANE_BIND_INHERIT:
        SDL_strlcpy(buf, "Main panel button", buflen);
        return;
    case TOUCH_BIND_TOP_PANEL_OPEN:
        SDL_strlcpy(buf, "Open quick access", buflen);
        return;
    case TOUCH_BIND_TOP_PANEL_CLOSE:
        SDL_strlcpy(buf, "Close quick access", buflen);
        return;
    case TOUCH_BIND_MAIN_MENU_KNOWLEDGE:
        SDL_strlcpy(buf, "Known lore", buflen);
        return;
    case TOUCH_BIND_MAIN_MENU_HINTS_QUESTS:
        SDL_strlcpy(buf, "Hints & Quests", buflen);
        return;
    case TOUCH_BIND_OPEN_JEWELRY:
        SDL_strlcpy(buf, "Open Jewelry", buflen);
        return;
    case TOUCH_BIND_TOGGLE_TILES:
        SDL_strlcpy(buf, "Change ASCII / tiles", buflen);
        return;
    case GAMEPAD_BIND_SHIFT:
        SDL_strlcpy(buf, "Shift modifier", buflen);
        return;
    case GAMEPAD_BIND_CTRL:
        SDL_strlcpy(buf, "Ctrl modifier", buflen);
        return;
    case GAMEPAD_BIND_ALT:
        SDL_strlcpy(buf, "Alt modifier", buflen);
        return;
    case INPUT_BIND_CONFIRM:
        SDL_strlcpy(buf, "Confirm", buflen);
        return;
    case ' ':
        SDL_strlcpy(buf, "Harness / context (Space)", buflen);
        return;
    case '\r':
        SDL_strlcpy(buf, "Enter", buflen);
        return;
    case ESCAPE:
        SDL_strlcpy(buf, "Back (Esc)", buflen);
        return;
    case '7':
        SDL_strlcpy(buf, "Move NW (7)", buflen);
        return;
    case '8':
        SDL_strlcpy(buf, "Move N (8)", buflen);
        return;
    case '9':
        SDL_strlcpy(buf, "Move NE (9)", buflen);
        return;
    case '4':
        SDL_strlcpy(buf, "Move W (4)", buflen);
        return;
    case '5':
        SDL_strlcpy(buf, "Wait / center (5)", buflen);
        return;
    case '6':
        SDL_strlcpy(buf, "Move E (6)", buflen);
        return;
    case '1':
        SDL_strlcpy(buf, "Move SW (1)", buflen);
        return;
    case '2':
        SDL_strlcpy(buf, "Move S (2)", buflen);
        return;
    case '3':
        SDL_strlcpy(buf, "Move SE (3)", buflen);
        return;
    case '\t':
        SDL_strlcpy(buf, "Active weapon (Tab)", buflen);
        return;
    case 'y':
        SDL_strlcpy(buf, "Abilities (y)", buflen);
        return;
    case 'i':
        SDL_strlcpy(buf, "Inventory browser (i)", buflen);
        return;
    case 'e':
        SDL_strlcpy(buf, "Equipped browser (e)", buflen);
        return;
    case 'u':
        SDL_strlcpy(buf, "Use item (u)", buflen);
        return;
    case 'x':
        SDL_strlcpy(buf, "Examine item (x)", buflen);
        return;
    case 's':
        SDL_strlcpy(buf, "Sing (s)", buflen);
        return;
    case 'S':
        SDL_strlcpy(buf, "Stealth (S)", buflen);
        return;
    case KTRL('A'):
        SDL_strlcpy(buf, "Activate Harness staff (legacy ^A)", buflen);
        return;
    case KTRL('F'):
        SDL_strlcpy(buf, "Choose active arrows (^F)", buflen);
        return;
    case 'f':
        SDL_strlcpy(buf, "Ranged attack (f)", buflen);
        return;
    case 'F':
        SDL_strlcpy(buf, "Ranged attack (F)", buflen);
        return;
    case 'h':
        SDL_strlcpy(buf, "Character sheet (h)", buflen);
        return;
    case 'H':
        SDL_strlcpy(buf, "Train skills (H)", buflen);
        return;
    case 'l':
        SDL_strlcpy(buf, "Look (l)", buflen);
        return;
    case 'o':
        SDL_strlcpy(buf, "Open (o)", buflen);
        return;
    case 'q':
        SDL_strlcpy(buf, "Quaff (q)", buflen);
        return;
    case 'r':
        SDL_strlcpy(buf, "Equipped / remove (r)", buflen);
        return;
    case 'a':
        SDL_strlcpy(buf, "Activate Harness staff (a)", buflen);
        return;
    case 'M':
        SDL_strlcpy(buf, "Map (M)", buflen);
        return;
    case 'b':
        SDL_strlcpy(buf, "Bash (b)", buflen);
        return;
    case 'j':
        SDL_strlcpy(buf, "Supplies (j)", buflen);
        return;
    case 'z':
        SDL_strlcpy(buf, "Wait (z)", buflen);
        return;
    case '.':
        SDL_strlcpy(buf, "Run (.)", buflen);
        return;
    case '/':
        SDL_strlcpy(buf, "Context action (/)", buflen);
        return;
    case 'w':
        SDL_strlcpy(buf, "Equip / wield (w)", buflen);
        return;
    case 'g':
        SDL_strlcpy(buf, "Pick up; prefer Pack (g)", buflen);
        return;
    case 'Z':
        SDL_strlcpy(buf, "Rest (Z)", buflen);
        return;
    case 'c':
        SDL_strlcpy(buf, "Close door (c)", buflen);
        return;
    case 'D':
        SDL_strlcpy(buf, "Disarm trap / chest (D)", buflen);
        return;
    case 'X':
        SDL_strlcpy(buf, "Exchange places (X)", buflen);
        return;
    case '-':
        SDL_strlcpy(buf, "Fletch arrows (-)", buflen);
        return;
    case '{':
        SDL_strlcpy(buf, "Inscribe item ({)", buflen);
        return;
    case 'E':
        SDL_strlcpy(buf, "Eat food (E)", buflen);
        return;
    case 't':
        SDL_strlcpy(buf, "Throw item (t)", buflen);
        return;
    case 'p':
        SDL_strlcpy(buf, "Harness horn (p)", buflen);
        return;
    case 'L':
        SDL_strlcpy(buf, "Pan view (L)", buflen);
        return;
    case KTRL('Q'):
        SDL_strlcpy(buf, "Combat history (^Q)", buflen);
        return;
    case KTRL('Y'):
        SDL_strlcpy(buf, "Debug commands (^Y)", buflen);
        return;
    case 'J':
        SDL_strlcpy(buf, "Choose jewelry set (J)", buflen);
        return;
    case '0':
        SDL_strlcpy(buf, "Smithing screen (0)", buflen);
        return;
    case '<':
        SDL_strlcpy(buf, "Go upstairs (<)", buflen);
        return;
    case '>':
        SDL_strlcpy(buf, "Go downstairs (>)", buflen);
        return;
    case 'm':
        SDL_strlcpy(buf, "Main menu (m)", buflen);
        return;
    case '?':
        SDL_strlcpy(buf, "Help (?)", buflen);
        return;
    case '@':
        SDL_strlcpy(buf, "Character sheet (@)", buflen);
        return;
    case 'O':
        SDL_strlcpy(buf, "Options menu (O)", buflen);
        return;
    case ':':
        SDL_strlcpy(buf, "Take notes (:)", buflen);
        return;
    case '~':
        SDL_strlcpy(buf, "Knowledge browser (~)", buflen);
        return;
    case '[':
        SDL_strlcpy(buf, "Monster list ([)", buflen);
        return;
    case ']':
        SDL_strlcpy(buf, "Object list (])", buflen);
        return;
    default:
        if (binding >= 32 && binding <= 126)
            strnfmt(buf, buflen, "Key '%c'", binding);
        else
            strnfmt(buf, buflen, "Key %d", binding);
        return;
    }
}

static void binding_action_short_key(int binding, char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    switch (binding) {
    case GAMEPAD_BIND_NONE:
        SDL_strlcpy(buf, "Unbound", buflen);
        return;
    case TOUCH_PANE_BIND_INHERIT:
        SDL_strlcpy(buf, "Main", buflen);
        return;
    case TOUCH_BIND_TOP_PANEL_OPEN:
        SDL_strlcpy(buf, "Top Open", buflen);
        return;
    case TOUCH_BIND_TOP_PANEL_CLOSE:
        SDL_strlcpy(buf, "Top Close", buflen);
        return;
    case TOUCH_BIND_MAIN_MENU_KNOWLEDGE:
        SDL_strlcpy(buf, "Lore", buflen);
        return;
    case TOUCH_BIND_MAIN_MENU_HINTS_QUESTS:
        SDL_strlcpy(buf, "Hints", buflen);
        return;
    case TOUCH_BIND_OPEN_JEWELRY:
        SDL_strlcpy(buf, "Jewelry", buflen);
        return;
    case TOUCH_BIND_TOGGLE_TILES:
        SDL_strlcpy(buf, "Change ASCII/Tiles", buflen);
        return;
    case GAMEPAD_BIND_SHIFT:
        SDL_strlcpy(buf, "Shift", buflen);
        return;
    case GAMEPAD_BIND_CTRL:
        SDL_strlcpy(buf, "Ctrl", buflen);
        return;
    case GAMEPAD_BIND_ALT:
        SDL_strlcpy(buf, "Alt", buflen);
        return;
    case INPUT_BIND_CONFIRM:
        SDL_strlcpy(buf, "Confirm", buflen);
        return;
    case ' ':
        SDL_strlcpy(buf, "Harness / context", buflen);
        return;
    case '\r':
        SDL_strlcpy(buf, "Enter", buflen);
        return;
    case ESCAPE:
        SDL_strlcpy(buf, "Back", buflen);
        return;
    case '7':
        SDL_strlcpy(buf, "NW", buflen);
        return;
    case '8':
        SDL_strlcpy(buf, "N", buflen);
        return;
    case '9':
        SDL_strlcpy(buf, "NE", buflen);
        return;
    case '4':
        SDL_strlcpy(buf, "W", buflen);
        return;
    case '5':
        SDL_strlcpy(buf, "Wait", buflen);
        return;
    case '6':
        SDL_strlcpy(buf, "E", buflen);
        return;
    case '1':
        SDL_strlcpy(buf, "SW", buflen);
        return;
    case '2':
        SDL_strlcpy(buf, "S", buflen);
        return;
    case '3':
        SDL_strlcpy(buf, "SE", buflen);
        return;
    case '\t':
        SDL_strlcpy(buf, "Change active weapon", buflen);
        return;
    case 'y':
        SDL_strlcpy(buf, "Abilities", buflen);
        return;
    case 'i':
        SDL_strlcpy(buf, "Inventory browser", buflen);
        return;
    case 'e':
        SDL_strlcpy(buf, "Equipped browser", buflen);
        return;
    case 'u':
        SDL_strlcpy(buf, "Use", buflen);
        return;
    case 'x':
        SDL_strlcpy(buf, "Examine", buflen);
        return;
    case 's':
        SDL_strlcpy(buf, "Sing", buflen);
        return;
    case 'S':
        SDL_strlcpy(buf, "Stealth", buflen);
        return;
    case KTRL('A'):
        SDL_strlcpy(buf, "Activate staff (legacy)", buflen);
        return;
    case KTRL('F'):
        SDL_strlcpy(buf, "Choose active arrows", buflen);
        return;
    case 'f':
        SDL_strlcpy(buf, "Ranged attack (active weapon)", buflen);
        return;
    case 'F':
        SDL_strlcpy(buf, "Ranged attack (active weapon)", buflen);
        return;
    case 'h':
        SDL_strlcpy(buf, "Character", buflen);
        return;
    case 'H':
        SDL_strlcpy(buf, "Train skills", buflen);
        return;
    case 'l':
        SDL_strlcpy(buf, "Look", buflen);
        return;
    case 'o':
        SDL_strlcpy(buf, "Open", buflen);
        return;
    case 'q':
        SDL_strlcpy(buf, "Quaff", buflen);
        return;
    case 'r':
        SDL_strlcpy(buf, "Equipped / remove", buflen);
        return;
    case 'a':
        SDL_strlcpy(buf, "Activate Harness staff", buflen);
        return;
    case 'M':
        SDL_strlcpy(buf, "Map", buflen);
        return;
    case 'b':
        SDL_strlcpy(buf, "Bash", buflen);
        return;
    case 'j':
        SDL_strlcpy(buf, "Supplies", buflen);
        return;
    case 'z':
        SDL_strlcpy(buf, "Wait", buflen);
        return;
    case '.':
        SDL_strlcpy(buf, "Run", buflen);
        return;
    case '/':
        SDL_strlcpy(buf, "Context action", buflen);
        return;
    case 'w':
        SDL_strlcpy(buf, "Equip / wield", buflen);
        return;
    case 'g':
        SDL_strlcpy(buf, "Pickup; prefer Pack", buflen);
        return;
    case 'Z':
        SDL_strlcpy(buf, "Rest", buflen);
        return;
    case 'c':
        SDL_strlcpy(buf, "Close", buflen);
        return;
    case 'D':
        SDL_strlcpy(buf, "Disarm", buflen);
        return;
    case 'X':
        SDL_strlcpy(buf, "Exchange", buflen);
        return;
    case '-':
        SDL_strlcpy(buf, "Fletch", buflen);
        return;
    case '{':
        SDL_strlcpy(buf, "Inscribe", buflen);
        return;
    case 'E':
        SDL_strlcpy(buf, "Eat", buflen);
        return;
    case 't':
        SDL_strlcpy(buf, "Throw", buflen);
        return;
    case 'p':
        SDL_strlcpy(buf, "Harness horn", buflen);
        return;
    case 'L':
        SDL_strlcpy(buf, "Pan", buflen);
        return;
    case KTRL('Q'):
        SDL_strlcpy(buf, "Combat history", buflen);
        return;
    case KTRL('Y'):
        SDL_strlcpy(buf, "Debug command", buflen);
        return;
    case 'J':
        SDL_strlcpy(buf, "Choose jewelry set", buflen);
        return;
    case '0':
        SDL_strlcpy(buf, "Smithing", buflen);
        return;
    case '<':
        SDL_strlcpy(buf, "Up", buflen);
        return;
    case '>':
        SDL_strlcpy(buf, "Down", buflen);
        return;
    case 'm':
        SDL_strlcpy(buf, "Main Menu", buflen);
        return;
    case '?':
        SDL_strlcpy(buf, "Help", buflen);
        return;
    case '@':
        SDL_strlcpy(buf, "Character", buflen);
        return;
    case 'O':
        SDL_strlcpy(buf, "Options", buflen);
        return;
    case ':':
        SDL_strlcpy(buf, "Notes", buflen);
        return;
    case '~':
        SDL_strlcpy(buf, "Knowledge", buflen);
        return;
    case '[':
        SDL_strlcpy(buf, "Monsters", buflen);
        return;
    case ']':
        SDL_strlcpy(buf, "Objects", buflen);
        return;
    default:
        if (binding >= 32 && binding <= 126)
            strnfmt(buf, buflen, "%c", binding);
        else
            strnfmt(buf, buflen, "%d", binding);
        return;
    }
}

void binding_action_short(int binding, char* buf, size_t buflen)
{
    /* A compass point on a touch control is a direction. The same letter
     * on a keycap must stay a letter, so avoid global N/E/S/W translations. */
    static const char* const directions[] = {
        "Southwest", "South", "Southeast", "West", NULL,
        "East", "Northwest", "North", "Northeast"
    };
    if (!buf || !buflen)
        return;
    if (binding >= '1' && binding <= '9' && binding != '5'
        && language_is_cjk(ui_language()))
    {
        SDL_utf8strlcpy(buf, ui_text(directions[binding - '1']), buflen);
        return;
    }
    binding_action_short_key(binding, buf, buflen);
}

static void help_binding_label(int binding, char *buf, size_t size, bool short_name)
{
    if (short_name) binding_action_short_key(binding, buf, size);
    else binding_action_label(binding, buf, size);
    if (size >= 2 && buf[0] == binding && buf[1] == '\0') return;
    const char *label = tutorial_help_text(buf);
    if (label != buf) SDL_utf8strlcpy(buf, label, size);
}

static void help_prompt_label(int binding, const char* fallback, char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;

    sdl_gamepad_ui_prompt_label(binding, fallback, buf, buflen);
    if (streq(buf, "(unbound)") || streq(buf, "Multiple"))
        SDL_strlcpy(buf, fallback, buflen);
}

static bool help_keyboard_available(void)
{
    return SDL_HasKeyboard();
}

static bool help_controller_available(void)
{
    return SDL_HasGamepad();
}

/* Source page 10 expands the combat primer; pages 13-15 cover character
 * development, exploration/information, and songs/status/objectives; page 9
 * is storage; page 11 covers survival/checks/colour semantics; and pages 7/12
 * are generated from the canonical keyboard command catalog. */
static int help_collect_source_pages(int pages[HELP_SOURCE_PAGE_COUNT])
{
    int count = 0;

    pages[count++] = 1;
    pages[count++] = 13;
    pages[count++] = 2;
    pages[count++] = 3;
    pages[count++] = 10;
    pages[count++] = 4;
    pages[count++] = 14;
    pages[count++] = 9;
    pages[count++] = 11;
    pages[count++] = 15;
    if (help_keyboard_available())
        pages[count++] = 5;
    pages[count++] = 6;
    if (help_keyboard_available())
        pages[count++] = 7;
    if (help_keyboard_available())
        pages[count++] = 12;
    if (help_controller_available())
        pages[count++] = 8;

    return count;
}

static const movement_input_binding* help_find_movement_binding(u16b action,
    u16b direction)
{
    for (u16b i = 0; i < config.movement_binding_count; i++)
    {
        const movement_input_binding* binding = &config.movement_bindings[i];

        if (!movement_input_binding_is_valid(binding))
            continue;
        if (binding->action != action)
            continue;
        if (movement_input_action_is_directional(action)
            && binding->direction != direction)
        {
            continue;
        }
        return binding;
    }

    return NULL;
}

static void help_movement_key_label(SDL_Scancode scancode, char* buf,
    size_t buflen)
{
    const char* name;

    if (!buf || !buflen)
        return;

    name = SDL_GetScancodeName(scancode);
    if (!name || !name[0])
        strnfmt(buf, buflen, "Key %d", (int)scancode);
    else if (prefix(name, "Keypad "))
        strnfmt(buf, buflen, "Num%s", name + strlen("Keypad "));
    else if (streq(name, "Page Up"))
        SDL_strlcpy(buf, "PageUp", buflen);
    else if (streq(name, "Page Down"))
        SDL_strlcpy(buf, "PageDown", buflen);
    else if (streq(name, "Return"))
        SDL_strlcpy(buf, "Enter", buflen);
    else if (streq(name, "Escape"))
        SDL_strlcpy(buf, "Esc", buflen);
    else
        SDL_strlcpy(buf, name, buflen);
}

static void help_movement_binding_label(const movement_input_binding* binding,
    char* buf, size_t buflen)
{
    size_t cursor = 0;
    char key_buf[40];

    if (!buf || !buflen)
        return;
    if (!binding || !movement_input_binding_is_valid(binding))
    {
        SDL_strlcpy(buf, "(unbound)", buflen);
        return;
    }

    buf[0] = '\0';
    if (binding->required_modifiers & MOVEMENT_INPUT_MODIFIER_CTRL)
        strnfcat(buf, buflen, &cursor, "Ctrl+");
    if (binding->required_modifiers & MOVEMENT_INPUT_MODIFIER_SHIFT)
        strnfcat(buf, buflen, &cursor, "Shift+");
    if (binding->required_modifiers & MOVEMENT_INPUT_MODIFIER_ALT)
        strnfcat(buf, buflen, &cursor, "Alt+");
    if (binding->required_modifiers & MOVEMENT_INPUT_MODIFIER_META)
        strnfcat(buf, buflen, &cursor, "Meta+");

    help_movement_key_label((SDL_Scancode)binding->trigger, key_buf,
        sizeof(key_buf));
    strnfcat(buf, buflen, &cursor, "%s", key_buf);
}

static bool help_label_already_listed(cptr list, cptr label)
{
    const char* at = list;
    size_t len;

    if (!list || !label || !label[0])
        return false;
    len = strlen(label);
    while ((at = strstr(at, label)) != NULL)
    {
        bool left = (at == list)
            || (at >= list + 2 && at[-2] == ',' && at[-1] == ' ');
        bool right = at[len] == '\0' || (at[len] == ',' && at[len + 1] == ' ');

        if (left && right)
            return true;
        at += len;
    }
    return false;
}

static void help_append_binding_label(char* buf, size_t buflen, cptr label)
{
    size_t cursor;

    if (!buf || !buflen || !label || !label[0]
        || help_label_already_listed(buf, label))
    {
        return;
    }

    cursor = strlen(buf);
    if (cursor)
        strnfcat(buf, buflen, &cursor, ", ");
    strnfcat(buf, buflen, &cursor, "%s", label);
}

static void help_movement_bindings_label(u16b action, u16b direction,
    char* buf, size_t buflen)
{
    if (!buf || !buflen)
        return;
    buf[0] = '\0';

    for (u16b i = 0; i < config.movement_binding_count; i++)
    {
        const movement_input_binding* binding = &config.movement_bindings[i];
        char label[64];

        if (!movement_input_binding_is_valid(binding)
            || binding->action != action)
        {
            continue;
        }
        if (movement_input_action_is_directional(action)
            && binding->direction != direction)
        {
            continue;
        }

        help_movement_binding_label(binding, label, sizeof(label));
        help_append_binding_label(buf, buflen, label);
    }

    if (!buf[0])
        SDL_strlcpy(buf, "(unbound)", buflen);
}

static bool help_directional_action_uses_move_keys(u16b action,
    u16b* out_modifiers)
{
    static const u16b directions[] = {
        MOVEMENT_INPUT_DIRECTION_NORTHWEST,
        MOVEMENT_INPUT_DIRECTION_NORTH,
        MOVEMENT_INPUT_DIRECTION_NORTHEAST,
        MOVEMENT_INPUT_DIRECTION_WEST,
        MOVEMENT_INPUT_DIRECTION_EAST,
        MOVEMENT_INPUT_DIRECTION_SOUTHWEST,
        MOVEMENT_INPUT_DIRECTION_SOUTH,
        MOVEMENT_INPUT_DIRECTION_SOUTHEAST,
    };
    u16b modifiers = 0;

    for (int i = 0; i < (int)N_ELEMENTS(directions); i++)
    {
        const movement_input_binding* move = help_find_movement_binding(
            MOVEMENT_INPUT_ACTION_MOVE_DIR, directions[i]);
        const movement_input_binding* other = help_find_movement_binding(
            action, directions[i]);

        if (!move || !other || move->required_modifiers != 0
            || move->trigger != other->trigger)
        {
            return false;
        }
        if (i == 0)
            modifiers = other->required_modifiers;
        else if (other->required_modifiers != modifiers)
            return false;
    }

    if (out_modifiers)
        *out_modifiers = modifiers;
    return true;
}

static void help_modifier_label(u16b modifiers, char* buf, size_t buflen)
{
    size_t cursor = 0;

    if (!buf || !buflen)
        return;
    buf[0] = '\0';
    if (modifiers & MOVEMENT_INPUT_MODIFIER_CTRL)
        strnfcat(buf, buflen, &cursor, "Ctrl+");
    if (modifiers & MOVEMENT_INPUT_MODIFIER_SHIFT)
        strnfcat(buf, buflen, &cursor, "Shift+");
    if (modifiers & MOVEMENT_INPUT_MODIFIER_ALT)
        strnfcat(buf, buflen, &cursor, "Alt+");
    if (modifiers & MOVEMENT_INPUT_MODIFIER_META)
        strnfcat(buf, buflen, &cursor, "Meta+");
    if (cursor && buf[cursor - 1] == '+')
        buf[cursor - 1] = '\0';
    if (!buf[0])
        SDL_strlcpy(buf, "No modifier", buflen);
}

static int help_keymap_mode(void)
{
    if (!hjkl_movement && !angband_keyset)
        return KEYMAP_MODE_SIL;
    if (hjkl_movement && !angband_keyset)
        return KEYMAP_MODE_SIL_HJKL;
    if (!hjkl_movement && angband_keyset)
        return KEYMAP_MODE_ANGBAND;
    return KEYMAP_MODE_ANGBAND_HJKL;
}

static bool help_key_provides_action(int mode, byte key, cptr action)
{
    cptr mapping = keymap_act[mode][key];

    if (!mapping)
        return true;
    return action && streq(mapping, action);
}

static bool help_movement_shadows_letter(byte key)
{
    SDL_Keycode wanted;
    SDL_Scancode scancode;

    if (!isalpha((unsigned char)key))
        return false;
    wanted = (SDL_Keycode)tolower((unsigned char)key);
    scancode = SDL_GetScancodeFromKey(wanted, NULL);
    return scancode != SDL_SCANCODE_UNKNOWN
        && sdl_config_scancode_is_plain_movement_letter(&config,
            (u32b)scancode);
}

static void help_command_key_label(byte key, char* buf, size_t buflen)
{
    char raw[2];
    cptr name = NULL;

    if (!buf || !buflen)
        return;
    switch (key)
    {
    case '\t': name = "Tab"; break;
    case '\r': name = "Enter"; break;
    case '\b': name = "Backspace"; break;
    case ' ': name = "Space"; break;
    case ESCAPE: name = "Esc"; break;
    default: break;
    }
    if (name)
    {
        SDL_strlcpy(buf, name, buflen);
        return;
    }
    if (help_movement_shadows_letter(key))
    {
        if (isupper((unsigned char)key))
            strnfmt(buf, buflen, "Alt+Shift+%c", (char)toupper(key));
        else
            strnfmt(buf, buflen, "Alt+%c", (char)tolower(key));
        return;
    }

    raw[0] = (char)key;
    raw[1] = '\0';
    ascii_to_text(buf, buflen, raw);
}

static cptr help_wasd_alias_for_action(cptr action)
{
    if (config.movement_keyboard_preset
        != SDL_MOVEMENT_PRESET_MODERN_WASD_QEZC || !action)
    {
        return NULL;
    }
    if (streq(action, "s"))
        return "n";
    if (streq(action, "S"))
        return "Shift+n";
    if (streq(action, "x"))
        return "v";
    if (streq(action, "a"))
        return "k";
    return NULL;
}

static void help_describe_action_bindings(byte default_key, cptr extra_keys,
    cptr action, char* buf, size_t buflen)
{
    int mode = help_keymap_mode();
    cptr alias = help_wasd_alias_for_action(action);

    if (!buf || !buflen)
        return;
    buf[0] = '\0';
    if (alias)
        help_append_binding_label(buf, buflen, alias);

    if (help_key_provides_action(mode, default_key, action))
    {
        char label[48];
        help_command_key_label(default_key, label, sizeof(label));
        help_append_binding_label(buf, buflen, label);
    }

    if (extra_keys)
    {
        for (cptr p = extra_keys; *p; p++)
        {
            if (help_key_provides_action(mode, (byte)*p, action))
            {
                char label[48];
                help_command_key_label((byte)*p, label, sizeof(label));
                help_append_binding_label(buf, buflen, label);
            }
        }
    }

    for (int key = 0; key < 256; key++)
    {
        cptr mapping = keymap_act[mode][key];
        char label[48];

        if (!mapping || !action || !streq(mapping, action))
            continue;
        help_command_key_label((byte)key, label, sizeof(label));
        help_append_binding_label(buf, buflen, label);
    }

    if (!buf[0])
        SDL_strlcpy(buf, "(unbound)", buflen);
}

/* Share the same movement-preset/keymap-aware labels with contextual cards. */
void help_describe_command_bindings(int command, char* buf, size_t buflen)
{
    char action[2] = {(char)command, '\0'};
    help_describe_action_bindings((byte)command, NULL, action, buf, buflen);
}

/* ------------------------------------------------------------------------
 * Dynamic help pagination
 *
 * Requirement: keep the *existing* help text and colouring exactly the same.
 * Only formatting (which strings appear on which page) should change.
 *
 * Approach: record the handcrafted legacy help rendering into a list of draw
 * operations, stack all selected source pages into one document, then paginate
 * that document by current terminal height.
 */

typedef struct {
    bool use_role;
    bool is_heading;
    color_role_t role;
    byte attr;
    const char* text;
    int y;
    int x;
} help_draw_op_t;

#define HELP_DOC_MAX_OPS 8192
#define HELP_DOC_MAX_ROWS 1024
#define HELP_DOC_MAX_COLS 1024
#define HELP_TRANSLATED_ROW_BYTES 2048
#define HELP_DOC_STRING_POOL_SIZE 65536
#define HELP_DOC_DISPLAY_MAX_ROWS 4096
#define HELP_DOC_MAX_PAGES HELP_DOC_DISPLAY_MAX_ROWS
#define HELP_DOC_DISPLAY_MAX_SPANS 16384
#define HELP_DOC_DISPLAY_STRING_POOL_SIZE 131072

static help_draw_op_t g_help_doc_ops[HELP_DOC_MAX_OPS];
static int g_help_doc_ops_n = 0;

static char g_help_doc_string_pool[HELP_DOC_STRING_POOL_SIZE];
static size_t g_help_doc_string_pool_used = 0;

typedef struct {
    bool use_role;
    color_role_t role;
    byte attr;
    int x; /* Byte position for the terminal and search reconstruction. */
    int grid_x; /* Display column for SDL, independent of UTF-8 byte length. */
    const char* text;
} help_display_span_t;

typedef struct {
    bool has_content;
    bool is_heading;
    int span_start;
    int span_count;
    int source_row;
    int source_offset;
} help_display_row_t;

typedef struct {
    bool used;
    bool use_role;
    color_role_t role;
    byte attr;
    char ch;
} help_row_cell_t;

static help_display_row_t g_help_display_rows[HELP_DOC_DISPLAY_MAX_ROWS];
static int g_help_display_rows_n = 0;

static help_display_span_t g_help_display_spans[HELP_DOC_DISPLAY_MAX_SPANS];
static int g_help_display_spans_n = 0;

static char g_help_display_string_pool[HELP_DOC_DISPLAY_STRING_POOL_SIZE];
static size_t g_help_display_string_pool_used = 0;

static bool g_help_grid;
static bool g_help_record_ops = false;
static int g_help_record_base_y = 0;
static int g_help_record_page_min_y = 0;
static int g_help_record_page_max_y = 0;

/* Forward declaration: used for recording. */
static void show_help_screen_legacy(int source_page, int display_page,
    int total_pages, bool include_header);
static int help_emit_tile(byte attr, char ch, int row, int col);
static void help_combat_example_visuals(byte* player_attr, char* player_char,
    byte* foe_attr, char* foe_char);

static const char* help_doc_intern_string(const char* s)
{
    size_t len;
    char* dst;

    if (!s)
        s = "";

    len = strlen(s) + 1;
    if (len > HELP_DOC_STRING_POOL_SIZE)
        return s;

    if (g_help_doc_string_pool_used + len > HELP_DOC_STRING_POOL_SIZE)
        return s;

    dst = g_help_doc_string_pool + g_help_doc_string_pool_used;
    memcpy(dst, s, len);
    g_help_doc_string_pool_used += len;
    return dst;
}

static const char* help_display_intern_string(const char* s)
{
    size_t len;
    char* dst;

    if (!s)
        s = "";

    len = strlen(s) + 1;
    if (len > HELP_DOC_DISPLAY_STRING_POOL_SIZE)
        return s;

    if (g_help_display_string_pool_used + len > HELP_DOC_DISPLAY_STRING_POOL_SIZE)
        return s;

    dst = g_help_display_string_pool + g_help_display_string_pool_used;
    memcpy(dst, s, len);
    g_help_display_string_pool_used += len;
    return dst;
}

static void help_doc_record_role(color_role_t role, const char* s, bool is_heading, int row, int col)
{
    if (g_help_doc_ops_n >= HELP_DOC_MAX_OPS)
        return;

    g_help_doc_ops[g_help_doc_ops_n].use_role = true;
    g_help_doc_ops[g_help_doc_ops_n].is_heading = is_heading;
    g_help_doc_ops[g_help_doc_ops_n].role = role;
    g_help_doc_ops[g_help_doc_ops_n].attr = 0;
    g_help_doc_ops[g_help_doc_ops_n].text = help_doc_intern_string(s);
    g_help_doc_ops[g_help_doc_ops_n].y = g_help_record_base_y + row;
    g_help_doc_ops[g_help_doc_ops_n].x = col;
    g_help_doc_ops_n++;

    if (g_help_record_page_min_y > g_help_record_base_y + row)
        g_help_record_page_min_y = g_help_record_base_y + row;
    if (g_help_record_page_max_y < g_help_record_base_y + row)
        g_help_record_page_max_y = g_help_record_base_y + row;
}

static void help_doc_record_attr(byte attr, const char* s, int row, int col)
{
    if (g_help_doc_ops_n >= HELP_DOC_MAX_OPS)
        return;

    g_help_doc_ops[g_help_doc_ops_n].use_role = false;
    g_help_doc_ops[g_help_doc_ops_n].is_heading = false;
    g_help_doc_ops[g_help_doc_ops_n].role = ROLE_BODY;
    g_help_doc_ops[g_help_doc_ops_n].attr = attr;
    g_help_doc_ops[g_help_doc_ops_n].text = help_doc_intern_string(s);
    g_help_doc_ops[g_help_doc_ops_n].y = g_help_record_base_y + row;
    g_help_doc_ops[g_help_doc_ops_n].x = col;
    g_help_doc_ops_n++;

    if (g_help_record_page_min_y > g_help_record_base_y + row)
        g_help_record_page_min_y = g_help_record_base_y + row;
    if (g_help_record_page_max_y < g_help_record_base_y + row)
        g_help_record_page_max_y = g_help_record_base_y + row;
}

static void help_emit_role(color_role_t role, const char* s, int row, int col)
{
    if (g_help_record_ops)
        help_doc_record_role(role, streq(tutorial_language(), "en") ? lore_text(s) : s, false, row, col);
    else
        put_role(role, s, row, col);
}

static void help_emit_heading(const char* s, int row, int col)
{
    if (g_help_record_ops)
        help_doc_record_role(ROLE_SECTION, streq(tutorial_language(), "en") ? lore_text(s) : s, true, row, col);
    else
        put_role(ROLE_SECTION, s, row, col);
}

static void help_emit_attr(byte attr, const char* s, int row, int col)
{
    if (g_help_record_ops)
        help_doc_record_attr(attr, streq(tutorial_language(), "en") ? lore_text(s) : s, row, col);
    else
        c_put_str(attr, s, row, col);
}

static bool help_use_legacy_layout(int wid, int hgt)
{
    (void)wid;
    (void)hgt;

    /* The reference has outgrown the original one-topic-per-80x24-screen
     * layout.  In particular, Storage & Readiness now needs more body rows
     * than that layout owns.  Always use the document paginator so every row
     * remains reachable at the classic size as well as at responsive sizes. */
    return false;
}

static void help_display_reset(void)
{
    g_help_display_rows_n = 0;
    g_help_display_spans_n = 0;
    g_help_display_string_pool_used = 0;
}

static void help_display_add_blank_row(void)
{
    if (g_help_display_rows_n >= HELP_DOC_DISPLAY_MAX_ROWS)
        return;

    g_help_display_rows[g_help_display_rows_n].has_content = false;
    g_help_display_rows[g_help_display_rows_n].is_heading = false;
    g_help_display_rows[g_help_display_rows_n].span_start = g_help_display_spans_n;
    g_help_display_rows[g_help_display_rows_n].span_count = 0;
    g_help_display_rows_n++;
}

static void help_display_add_wrapped_row(const help_row_cell_t* cells, int len,
    int indent, bool is_heading, int source_row, int source_offset)
{
    int row_index;
    int start = 0;
    int grid_x = 1 + indent;

    if (!cells || len <= 0)
    {
        help_display_add_blank_row();
        return;
    }

    if (g_help_display_rows_n >= HELP_DOC_DISPLAY_MAX_ROWS)
        return;

    row_index = g_help_display_rows_n++;
    g_help_display_rows[row_index].has_content = true;
    g_help_display_rows[row_index].is_heading = is_heading;
    g_help_display_rows[row_index].span_start = g_help_display_spans_n;
    g_help_display_rows[row_index].span_count = 0;
    g_help_display_rows[row_index].source_row = source_row;
    g_help_display_rows[row_index].source_offset = source_offset;

    while (start < len)
    {
        int end = start + 1;
        bool use_role = cells[start].use_role;
        color_role_t role = cells[start].role;
        byte attr = cells[start].attr;
        char span_buf[HELP_DOC_MAX_COLS + 1];
        int span_len;
        bool all_spaces = true;

        while (end < len
            && cells[end].use_role == use_role
            && cells[end].role == role
            && cells[end].attr == attr)
        {
            end++;
        }

        span_len = end - start;
        if (span_len > HELP_DOC_MAX_COLS)
            span_len = HELP_DOC_MAX_COLS;

        for (int i = 0; i < span_len; i++)
        {
            span_buf[i] = cells[start + i].ch;
            if (span_buf[i] != ' ')
                all_spaces = false;
        }
        span_buf[span_len] = '\0';

        if (!all_spaces && g_help_display_spans_n < HELP_DOC_DISPLAY_MAX_SPANS)
        {
            g_help_display_spans[g_help_display_spans_n].use_role = use_role;
            g_help_display_spans[g_help_display_spans_n].role = role;
            g_help_display_spans[g_help_display_spans_n].attr = attr;
            g_help_display_spans[g_help_display_spans_n].x = 1 + indent + start;
            g_help_display_spans[g_help_display_spans_n].grid_x = grid_x;
            g_help_display_spans[g_help_display_spans_n].text =
                help_display_intern_string(span_buf);
            g_help_display_spans_n++;
            g_help_display_rows[row_index].span_count++;
        }

        grid_x += use_role ? utf8_display_width_n(span_buf, span_len) : span_len;
        start = end;
    }
}

static void help_build_compact_source_row(int source_y,
    help_row_cell_t cells[HELP_DOC_MAX_COLS], int* first_used, int* last_used,
    bool* has_content, bool* is_heading)
{
    int min_x = HELP_DOC_MAX_COLS;
    int max_x = -1;
    bool found = false;
    bool heading = false;

    memset(cells, 0, sizeof(help_row_cell_t) * HELP_DOC_MAX_COLS);

    for (int op = 0; op < g_help_doc_ops_n; op++)
    {
        const char* text;

        if (g_help_doc_ops[op].y != source_y)
            continue;

        text = g_help_doc_ops[op].text ? g_help_doc_ops[op].text : "";
        if (g_help_doc_ops[op].is_heading)
            heading = true;

        for (int i = 0; text[i]; i++)
        {
            int x = g_help_doc_ops[op].x + i;

            if (x < 0 || x >= HELP_DOC_MAX_COLS)
                continue;

            cells[x].used = true;
            cells[x].use_role = g_help_doc_ops[op].use_role;
            cells[x].role = g_help_doc_ops[op].role;
            cells[x].attr = g_help_doc_ops[op].attr;
            cells[x].ch = text[i];

            if (x < min_x)
                min_x = x;
            if (x > max_x)
                max_x = x;
            found = true;
        }
    }

    if (first_used)
        *first_used = found ? min_x : 0;
    if (last_used)
        *last_used = found ? max_x : -1;
    if (has_content)
        *has_content = found;
    if (is_heading)
        *is_heading = heading;
}

static int help_compact_row_indent(int first_used)
{
    int indent = first_used - 1;

    if (indent < 0)
        indent = 0;
    if (indent > 4)
        indent = 4;

    return indent;
}

static bool help_row_translation_key(const help_row_cell_t *cells, int length, char *key)
{
    bool prose = true;
    int n = 0;
    for (int i = 0; i < length; i++) {
        /* An inline key in a sentence can move with the translation.
         * Rows led by a binding or diagram still use separate captions. */
        if (!cells[i].use_role
            || (cells[i].role == ROLE_KEY && cells[0].role != ROLE_BODY))
            prose = false;
        if (cells[i].ch != ' ' || (n && key[n - 1] != ' ')) key[n++] = cells[i].ch;
    }
    while (n && key[n - 1] == ' ') n--;
    key[n] = '\0';
    return prose;
}

/* Translate a complete sentence when it spans several coloured phrases.
 * For diagrams and live binding tables, keep the symbols and keys in place
 * and translate their captions individually. */
static int help_localize_row(help_row_cell_t *cells, int length, int capacity)
{
    help_row_cell_t result[HELP_TRANSLATED_ROW_BYTES];
    char key[HELP_DOC_MAX_COLS + 1];
    if (!length || streq(tutorial_language(), "en")) return length;
    bool prose = help_row_translation_key(cells, length, key);
    const char *line = prose ? tutorial_help_text(key) : key;
    if (line != key && strlen(line) <= (size_t)capacity) {
        int n = (int)strlen(line);
        help_row_cell_t style = cells[0];
        bool inline_terms = language_has_full_translation(tutorial_language());
        /* A colored English phrase may move away from the start of the row. */
        if (inline_terms)
            for (int i = 0; i < length; ++i)
                if (cells[i].role == ROLE_BODY) { style = cells[i]; break; }
        for (int i = 0; i < n; i++) {
            result[i] = style;
            result[i].ch = line[i];
        }
        /* A translated sentence can reorder the highlighted game terms. */
        for (int i = 0; i < length;) {
            int end = i + 1;
            while (end < length && cells[end].role == cells[i].role) end++;
            if (cells[i].role != style.role && cells[i].role != ROLE_BODY) {
                int first = i, last = end;
                while (first < last && cells[first].ch == ' ') first++;
                while (last > first && cells[last - 1].ch == ' ') last--;
                for (int j = first; j < last; j++) key[j - first] = cells[j].ch;
                key[last - first] = '\0';
                const char *term = tutorial_help_text(key);
                if (term == key) term = tutorial_translate(key);
                const char *at = *term ? strstr(line, term) : NULL;
                if (inline_terms && term != key && *term) {
                    /* A translated term may now start a sentence. Keep
                     * repeated terms from recoloring an earlier match. */
                    at = SDL_strcasestr(line, term);
                    while (at && result[at - line].role != style.role)
                        at = SDL_strcasestr(at + utf8_sequence_len(at), term);
                }
                if (at) {
                    size_t offset = (size_t)(at - line);
                    size_t end_byte = MIN(offset + strlen(term), (size_t)n);
                    /* Include inflected endings such as Bulgarian articles
                     * or Czech case suffixes, but stop before punctuation. */
                    if (inline_terms && term != key) {
                        while (end_byte < (size_t)n) {
                            unsigned char ch = (unsigned char)line[end_byte];
                            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
                                    || (ch >= 0xc3 && ch <= 0xc8) || (ch >= 0xd0 && ch <= 0xd2)))
                                break;
                            end_byte += utf8_sequence_len(line + end_byte);
                        }
                    }
                    for (size_t j = offset; j < end_byte; j++)
                        result[j].role = cells[i].role;
                }
            }
            i = end;
        }
        memcpy(cells, result, n * sizeof(*cells));
        return n;
    }
    int used = 0;
    for (int i = 0; i < length;) {
        int end = i + 1;
        while (end < length && cells[end].use_role == cells[i].use_role
            && cells[end].role == cells[i].role && cells[end].attr == cells[i].attr) end++;
        int first = i, last = end;
        while (first < last && cells[first].ch == ' ') first++;
        if (first + 1 < last && cells[first].ch == '-' && cells[first + 1].ch == ' ')
            first += 2;
        while (last > first && cells[last - 1].ch == ' ') last--;
        for (int j = first; j < last; j++) key[j - first] = cells[j].ch;
        key[last - first] = '\0';
        const char *label = cells[i].use_role ? tutorial_help_text(key) : key;
        int bytes = (int)strlen(label);
        if (used + first - i + bytes + end - last > capacity) return length;
        for (int j = i; j < first; j++) result[used++] = cells[j];
        for (int j = 0; j < bytes; j++) {
            result[used] = cells[i];
            result[used++].ch = label[j];
        }
        for (int j = last; j < end; j++) result[used++] = cells[j];
        i = end;
    }
    memcpy(cells, result, used * sizeof(*cells));
    return used;
}

static int help_build_localized_source_row(int y,
    help_row_cell_t compact_cells[HELP_TRANSLATED_ROW_BYTES], int* indent,
    bool* is_heading)
{
    help_row_cell_t source_cells[HELP_DOC_MAX_COLS];
    int first_used, last_used;
    int compact_len = 0;
    bool has_content;

    help_build_compact_source_row(y, source_cells, &first_used, &last_used,
        &has_content, is_heading);
    if (!has_content)
        return 0;

    if (indent)
        *indent = help_compact_row_indent(first_used);
    for (int x = first_used; x <= last_used; x++)
    {
        if (source_cells[x].used)
            compact_cells[compact_len] = source_cells[x];
        else
        {
            compact_cells[compact_len] = compact_cells[compact_len - 1];
            compact_cells[compact_len].ch = ' ';
        }
        compact_len++;
    }

    while (compact_len > 0 && compact_cells[compact_len - 1].ch == ' ')
        compact_len--;
    return help_localize_row(compact_cells, compact_len, HELP_TRANSLATED_ROW_BYTES);
}

/* Search offsets are bytes, but a coloured SDL row occupies display
 * columns. Keep raw map tile bytes out of the UTF-8 decoder. */
static int help_row_limit(const help_row_cell_t* cells, const char* text,
    int start, int length, int width)
{
    if (!g_help_grid) return MIN(start + width, length);
    int end = start;
    while (end < length)
    {
        int n = cells[end].use_role ? utf8_sequence_len_n(text + end, length - end) : 1;
        if (n <= 0) n = 1;
        int columns = cells[end].use_role ? utf8_display_width_n(text + end, n) : 1;
        /* The SDL menu grid stores up to 255 bytes per run. */
        if (end > start && (columns > width || end - start + n >= 256)) break;
        end += n;
        width -= columns;
    }
    return end;
}

static int help_build_compact_display_rows(int term_wid, int doc_hgt)
{
    help_display_reset();

    for (int y = 0; y < doc_hgt; y++)
    {
        help_row_cell_t compact_cells[HELP_TRANSLATED_ROW_BYTES];
        int indent;
        int wrap_width;
        int pos = 0;
        bool is_heading;
        bool first_line = true;
        int compact_len = help_build_localized_source_row(y, compact_cells,
            &indent, &is_heading);
        char text[HELP_TRANSLATED_ROW_BYTES];
        if (g_help_grid)
            for (int i = 0; i < compact_len; ++i) text[i] = compact_cells[i].ch;

        if (compact_len <= 0)
        {
            help_display_add_blank_row();
            continue;
        }

        wrap_width = term_wid - indent - 2;
        if (wrap_width < 1)
            wrap_width = 1;
        if (wrap_width > HELP_DOC_MAX_COLS)
            wrap_width = HELP_DOC_MAX_COLS;

        while (pos < compact_len)
        {
            int line_start = pos;
            int line_end;
            int next_pos;

            if (!first_line)
            {
                while (line_start < compact_len && compact_cells[line_start].ch == ' ')
                    line_start++;
            }

            if (line_start >= compact_len)
                break;

            int limit = help_row_limit(compact_cells, text, line_start, compact_len, wrap_width);
            if (limit == compact_len)
            {
                line_end = compact_len;
                next_pos = compact_len;
            }
            else
            {
                int break_at = -1;

                for (int i = line_start; i < limit; i++)
                {
                    if (compact_cells[i].ch == ' ')
                        break_at = i;
                }

                if (g_help_grid)
                {
                    line_end = line_start + utf8_wrap_boundary(text + line_start,
                        compact_len - line_start, limit - line_start, break_at - line_start);
                    next_pos = line_end;
                }
                else if (break_at > line_start)
                {
                    line_end = break_at;
                    next_pos = break_at + 1;
                }
                else
                {
                    line_end = limit;
                    /* Terminal strings occupy byte cells. Keep multibyte
                     * letters together when a long word has to wrap. */
                    while (line_end > line_start && compact_cells[line_end].use_role
                        && ((unsigned char)compact_cells[line_end].ch & 0xC0) == 0x80)
                        line_end--;
                    if (line_end == line_start) line_end = limit;
                    next_pos = line_end;
                }
            }

            while (line_end > line_start && compact_cells[line_end - 1].ch == ' ')
                line_end--;

            if (line_end > line_start)
            {
                help_display_add_wrapped_row(compact_cells + line_start,
                    line_end - line_start, indent, is_heading && first_line,
                    y, line_start);
            }

            pos = next_pos;
            first_line = false;
        }
    }

    return g_help_display_rows_n;
}

static int help_dynamic_build_display_pages(int term_hgt, int display_hgt,
    int page_starts[HELP_DOC_MAX_PAGES], int page_ends[HELP_DOC_MAX_PAGES])
{
    int capacity = MAX(1, term_hgt - 3);
    int start_row = 0;
    int page_count = 0;

    while ((start_row < display_hgt) && (page_count < HELP_DOC_MAX_PAGES))
    {
        int end_row;
        int last_content;

        while (start_row < display_hgt
            && !g_help_display_rows[start_row].has_content)
        {
            start_row++;
        }

        if (start_row >= display_hgt)
            break;

        end_row = start_row + capacity - 1;
        if (end_row >= display_hgt)
            end_row = display_hgt - 1;

        last_content = end_row;
        while (last_content >= start_row
            && !g_help_display_rows[last_content].has_content)
        {
            last_content--;
        }

        while (last_content >= start_row
            && g_help_display_rows[last_content].is_heading)
        {
            end_row = last_content - 1;
            if (end_row < start_row)
            {
                end_row = start_row;
                break;
            }

            last_content = end_row;
            while (last_content >= start_row
                && !g_help_display_rows[last_content].has_content)
            {
                last_content--;
            }
        }

        page_starts[page_count] = start_row;
        page_ends[page_count] = end_row;
        page_count++;

        start_row = end_row + 1;
    }

    if (page_count < 1)
    {
        page_starts[0] = 0;
        page_ends[0] = 0;
        page_count = 1;
    }

    return page_count;
}

static int help_build_document_ops(int* out_doc_hgt,
    bool row_has_content[HELP_DOC_MAX_ROWS],
    bool row_has_heading[HELP_DOC_MAX_ROWS])
{
    int source_pages[HELP_SOURCE_PAGE_COUNT];
    int source_page_count = help_collect_source_pages(source_pages);
    int base_y = 0;
    int start_op;
    int end_op;
    int shift;
    int doc_max_y = -1;

    g_help_doc_ops_n = 0;
    g_help_doc_string_pool_used = 0;

    for (int page = 0; page < source_page_count; page++)
    {
        int op_idx;
        int page_height;

        g_help_record_ops = true;
        g_help_record_base_y = base_y;
        g_help_record_page_min_y = INT_MAX;
        g_help_record_page_max_y = INT_MIN;

        start_op = g_help_doc_ops_n;
        show_help_screen_legacy(source_pages[page], page + 1,
            source_page_count, false);
        end_op = g_help_doc_ops_n;

        if (end_op <= start_op)
            continue;

        /* Normalize each recorded legacy page so it starts at y=base_y */
        shift = g_help_record_page_min_y - base_y;
        if (shift < 0)
            shift = 0;
        for (op_idx = start_op; op_idx < end_op; op_idx++)
            g_help_doc_ops[op_idx].y -= shift;

        page_height = (g_help_record_page_max_y - g_help_record_page_min_y + 1);
        if (page_height < 1)
            page_height = 1;

        base_y += page_height + 1;
    }

    g_help_record_ops = false;

    /* Build per-row markers */
    for (int r = 0; r < HELP_DOC_MAX_ROWS; r++)
    {
        row_has_content[r] = false;
        row_has_heading[r] = false;
    }

    for (int op = 0; op < g_help_doc_ops_n; op++)
    {
        int y = g_help_doc_ops[op].y;
        if (y < 0 || y >= HELP_DOC_MAX_ROWS)
            continue;
        row_has_content[y] = true;
        if (g_help_doc_ops[op].is_heading)
            row_has_heading[y] = true;
        if (y > doc_max_y)
            doc_max_y = y;
    }

    if (doc_max_y < 0)
        doc_max_y = 0;
    if (out_doc_hgt)
        *out_doc_hgt = doc_max_y + 1;

    return g_help_doc_ops_n;
}

static int help_dynamic_build_document_pages(
    int term_hgt,
    int doc_hgt,
    const bool row_has_content[HELP_DOC_MAX_ROWS],
    const bool row_has_heading[HELP_DOC_MAX_ROWS],
    int page_starts[HELP_DOC_MAX_PAGES],
    int page_ends[HELP_DOC_MAX_PAGES])
{
    int capacity = term_hgt - 3;
    int start_y = 0;
    int page_count = 0;

    if (capacity < 4)
        capacity = 4;

    while ((start_y < doc_hgt) && (page_count < HELP_DOC_MAX_PAGES))
    {
        int end_y = start_y + capacity - 1;
        int last_content;

        if (end_y >= doc_hgt)
            end_y = doc_hgt - 1;

        /* Ensure we don't end on a heading row (titles must have text under them) */
        last_content = end_y;
        while (last_content >= start_y && !row_has_content[last_content])
            last_content--;

        while (last_content >= start_y && row_has_heading[last_content])
        {
            end_y = last_content - 1;
            if (end_y < start_y)
            {
                end_y = start_y;
                break;
            }

            last_content = end_y;
            while (last_content >= start_y && !row_has_content[last_content])
                last_content--;
        }

        page_starts[page_count] = start_y;
        page_ends[page_count] = end_y;
        page_count++;

        start_y = end_y + 1;
    }

    if (page_count < 1)
    {
        page_starts[0] = 0;
        page_ends[0] = 0;
        page_count = 1;
    }

    return page_count;
}

/* The terminal uses byte offsets. The SDL text grid and its pointer
 * targets use display columns, including for titles and navigation. */
static int help_label_width(cptr text)
{
    int len = (int)strlen(text);
    return g_help_grid ? utf8_display_width_n(text, len) : len;
}

static bool help_draw_header_line(cptr text, int width)
{
    if ((int)strlen(text) <= width)
    {
        put_role(ROLE_HEADER, text, 0, 1);
        return true;
    }
#ifdef USE_SDL
    if (g_help_grid && help_label_width(text) <= width)
        return sdl_menu_grid_text_add(1, 0, HELP_THEME[ROLE_HEADER], text);
#endif
    return false;
}

static void help_draw_document_header(int page, int total_pages)
{
    char header[512];
    char counter[32];
    int columns;

    Term_get_size(&columns, NULL);
    int width = MAX(0, sdl_menu_font_button_available_columns(0, columns) - 1);
    strnfmt(header, sizeof(header),
        lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]")),
        page, total_pages);
    if (help_draw_header_line(header, width))
        return;

    cptr title = tutorial_help_text("Gameplay Reference");
    strnfmt(counter, sizeof(counter), "[%d/%d]", page, total_pages);
    strnfmt(header, sizeof(header), "%s %s", title, counter);
    if (help_draw_header_line(header, width))
        return;

    /* Both header rows are reserved even on a narrow portrait terminal. A
     * Cyrillic title can exceed the first row's byte storage while fitting
     * comfortably when its final word shares the page-counter row. */
    int second_width = MAX(0, sdl_menu_font_button_available_columns(1, columns) - 1);
    int split = utf8_safe_prefix_len(title, width);
    if (title[split]) {
        int word = split;
        while (word > 0 && title[word] != ' ')
            word--;
        if (word > 0 && (int)strlen(title + word + 1) + 1
                + (int)strlen(counter) <= second_width)
            split = word;
    }
    strnfmt(header, sizeof(header), "%.*s", split, title);
    put_role(ROLE_HEADER, header, 0, 1);
    cptr rest = title + split;
    while (*rest == ' ')
        rest++;
    if (*rest && (int)strlen(rest) + 1 + (int)strlen(counter) <= second_width)
        strnfmt(header, sizeof(header), "%s %s", rest, counter);
    else
        SDL_strlcpy(header, counter, sizeof(header));
    put_role(ROLE_HEADER, header, 1, 1);
}

static void show_help_screen_dynamic_document(
    int page,
    int total_pages,
    int term_hgt,
    int doc_start_y,
    int doc_end_y)
{
    const int top = 2;

    help_draw_document_header(page, total_pages);

    for (int op = 0; op < g_help_doc_ops_n; op++)
    {
        int y = g_help_doc_ops[op].y;
        int x = g_help_doc_ops[op].x;
        int screen_y;

        if (y < doc_start_y || y > doc_end_y)
            continue;

        screen_y = top + (y - doc_start_y);
        if (screen_y < top || screen_y >= term_hgt - 1)
            continue;

        if (g_help_doc_ops[op].use_role)
            put_role(g_help_doc_ops[op].role, g_help_doc_ops[op].text, screen_y, x);
        else
            c_put_str(g_help_doc_ops[op].attr, g_help_doc_ops[op].text, screen_y, x);
    }
}

static void show_help_screen_compact_document(
    int page,
    int total_pages,
    int term_hgt,
    int row_start,
    int row_end)
{
    const int top = 2;

    help_draw_document_header(page, total_pages);

    for (int row = row_start; row <= row_end; row++)
    {
        int screen_y = top + (row - row_start);

        if (screen_y < top || screen_y >= term_hgt - 1)
            continue;

        if (!g_help_display_rows[row].has_content)
            continue;

        for (int i = 0; i < g_help_display_rows[row].span_count; i++)
        {
            help_display_span_t* span =
                &g_help_display_spans[g_help_display_rows[row].span_start + i];

            int x = g_help_grid ? span->grid_x : span->x;
#ifdef USE_SDL
            if (g_help_grid && span->use_role && utf8_has_non_ascii(span->text)
                && sdl_menu_grid_text_add(x, screen_y, HELP_THEME[span->role], span->text))
                continue;
#endif
            if (span->use_role)
                put_role(span->role, span->text, screen_y, x);
            else
                c_put_str(span->attr, span->text, screen_y, x);
        }
    }
}

/* -------- Help pages ----------------------------------------------------- */

/*
 * NOTE: This function is used in two modes:
 *  - Normal draw mode: g_help_record_ops=false (calls put_role/c_put_str)
 *  - Record mode:      g_help_record_ops=true  (records ops, no drawing)
 *
 * We redirect put_role/c_put_str to record-aware emitters via macros.
 */
#define put_role help_emit_role
#define c_put_str help_emit_attr
static void show_help_screen_legacy(int source_page, int display_page,
    int total_pages, bool include_header)
{
    int row, col;
    char page_header[512];

    switch (source_page)
    {
    case 1:
    {
        /* SIL-MORE: GOAL, HEROES, AND TALE PROGRESSION */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: GOAL & HEROES")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("GOAL", row, col); row++;
        put_role(ROLE_BODY, "- Story mode follows one ", row, col);
        put_role(ROLE_TERM, "Tale", row, col + 25);
        put_role(ROLE_BODY, " across a roster of named heroes.", row, col + 29);
        row++;
        put_role(ROLE_BODY, "- Recover ", row, col);
        put_role(ROLE_WARN, "15 Silmarils", row, col + 10);
        put_role(ROLE_BODY, " across runs; one escape can recover up to three.", row, col + 22);
        row++;
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_BAD, "Permadeath", row, col + 2);
        put_role(ROLE_BODY, " normally removes that hero from the current Tale.", row, col + 12);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Saving and quitting pauses a live run; it ", row, x);
        x += (int)strlen(lore_text("- Saving and quitting pauses a live run; it "));
        put_role(ROLE_WARN, "does not create a checkpoint", row, x);
        x += (int)strlen(lore_text("does not create a checkpoint"));
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- The ", row, x); x += 6;
        put_role(ROLE_UI, "Tale screen", row, x); x += 11;
        put_role(ROLE_BODY, " shows the current goal and how many survivors are required.", row, x);
        row += 2;

        help_emit_heading("HEROES OF LEGEND", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- Choose a ", row, x); x += 11;
        put_role(ROLE_TERM, "people", row, x); x += 6;
        put_role(ROLE_BODY, ", then a named ", row, x); x += 15;
        put_role(ROLE_TERM, "hero", row, x); x += 4;
        put_role(ROLE_BODY, ". Both shape stats and affinities.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- The detail panel lists ", row, x); x += 25;
        put_role(ROLE_GOOD, "abilities", row, x); x += 9;
        put_role(ROLE_BODY, ", ", row, x); x += 2;
        put_role(ROLE_TERM, "traits", row, x); x += 6;
        put_role(ROLE_BODY, ", ", row, x); x += 2;
        put_role(ROLE_BAD, "penalties", row, x); x += 9;
        put_role(ROLE_BODY, ", and ", row, x); x += 6;
        put_role(ROLE_WARN, "power stars", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Starting equipment varies by people, hero, and Tale ", row, x); x += 54;
        put_role(ROLE_GOOD, "blessings", row, x); x += 9;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Traits", row, x); x += 6;
        put_role(ROLE_BODY, " can change ", row, x); x += 12;
        put_role(ROLE_WARN, "core rules", row, x); x += 10;
        put_role(ROLE_BODY, "; read each description, not just the rating.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- A ", row, x); x += 4;
        put_role(ROLE_TERM, "Gem of Self Knowledge", row, x); x += 21;
        put_role(ROLE_BODY, " always shows status and ", row, x); x += 25;
        put_role(ROLE_TERM, "traits", row, x); x += 6;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        row += 2;

        help_emit_heading("TALE-WIDE PROGRESSION", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- Fallen-hero scores feed a pool that can grant ", row, x); x += 48;
        put_role(ROLE_GOOD, "blessings", row, x); x += 9;
        put_role(ROLE_BODY, " to later heroes.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Tale difficulty supplies persistent starting ", row, x); x += 47;
        put_role(ROLE_BAD, "curses", row, x); x += 6;
        put_role(ROLE_BODY, " and ", row, x); x += 5;
        put_role(ROLE_GOOD, "blessing thresholds", row, x); x += 19;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Valar", row, x); x += help_span_advance("Valar", 5);
        put_role(ROLE_BODY, " offer dungeon quests with stated ", row, x); x += 34;
        put_role(ROLE_GOOD, "rewards", row, x); x += 7;
        put_role(ROLE_BODY, "; you may hold ", row, x); x += 15;
        put_role(ROLE_WARN, "at most two", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Completed Valar quests can unlock ", row, x); x += help_span_advance("- Completed Valar quests can unlock ", 36);
        put_role(ROLE_GOOD, "Oaths", row, x); x += 5;
        put_role(ROLE_BODY, " for later heroes in the same Tale.", row, x);
        break;
    }

    case 2:
    {
        /* SIL-MORE: DEPTH, ELEMENTS, AND MONSTER STATE */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: DEPTH & DANGER")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("DEPTH & DEEP CALL", row, col); row++;
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_TERM, "Minimum Depth", row, col + 2);
        put_role(ROLE_BODY, " is the shallowest level stairs can return you to.", row, col + 15);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Turns raise it; ", row, x); x += 18;
        put_role(ROLE_WARN, "extra depth, kills, and carried traits", row, x); x += 38;
        put_role(ROLE_BODY, " accelerate it.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- A ", row, x); x += 4;
        put_role(ROLE_TERM, "Silmaril", row, x); x += help_span_advance("Silmaril", 8);
        put_role(ROLE_BODY, " unlocks retreat from ", row, x); x += 22;
        put_role(ROLE_BAD, "Morgoth's depth", row, x); x += help_span_advance("Morgoth's depth", 15);
        put_role(ROLE_BODY, ", not other depth limits.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Stairs generate a ", row, x); x += 20;
        put_role(ROLE_GOOD, "fresh level", row, x); x += 11;
        put_role(ROLE_BODY, ". Repeated use raises ", row, x); x += 22;
        put_role(ROLE_BAD, "crumble risk", row, x); x += 12;
        put_role(ROLE_BODY, ", then decays.", row, x);
        row += 2;

        help_emit_heading("ELEMENTS", row, col); row++;
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_ELEM_FIRE, "Fire", row, col + 2);
        put_role(ROLE_BODY, " burns vulnerable wood, arrows, staves, and soft gear.", row, col + 6);
        row++;
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_ELEM_COLD, "Cold or sound", row, col + 2);
        put_role(ROLE_BODY, " can shatter potions, gems, oil, and some lights.", row, col + 15);
        row++;
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_ELEM_POISON, "Poison", row, col + 2);
        put_role(ROLE_BODY, " builds a 0-100 counter for players and monsters.", row, col + 8);
        row++;
        put_role(ROLE_BODY, "- Each action deals and removes one fifth of the remaining poison, rounded up.", row++, col);
        put_role(ROLE_BODY, "- Venom adds half a hit's damage after Protection as poison, rounded up, in addition to the hit.", row++, col);
        put_role(ROLE_BODY, "- Poison-resistant monsters are immune. Poison prevents ordinary Health recovery.", row++, col);
        put_role(ROLE_BODY, "- ", row, col);
        put_role(ROLE_ELEM_DARKNESS, "Darkness", row, col + 2);
        put_role(ROLE_BODY, " resistance equals the ", row, col + 10);
        put_role(ROLE_ELEM_LIGHT, "light", row, col + 33);
        put_role(ROLE_BODY, " on your square.", row, col + 38);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_GOOD, "Resistance", row, x); x += 10;
        put_role(ROLE_BODY, " reduces elemental damage; ", row, x); x += 27;
        put_role(ROLE_BAD, "vulnerability", row, x); x += 13;
        put_role(ROLE_BODY, " can add ", row, x); x += 9;
        put_role(ROLE_WARN, "attack dice", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("RESISTANCE STACKS", row, col); row++;
        put_role(ROLE_BODY,
            "- For your fire/cold/poison damage, resistances cancel vulnerabilities first.",
            row++, col);
        put_role(ROLE_BODY,
            "- 1/2/3 net resistances leave 2/3, 1/2, or 2/5 damage, rounded down.",
            row++, col);
        put_role(ROLE_BODY,
            "- 1/2/3 net vulnerabilities multiply damage by 2, 3, or 4.",
            row++, col);
        put_role(ROLE_BODY,
            "- Pure attacks apply these factors before subtracting allowed Protection.",
            row++, col);
        row++;

        help_emit_heading("ALERTNESS & MORALE", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Alertness", row, x); x += 9;
        put_role(ROLE_BODY, " (", row, x); x += 2;
        put_role(ROLE_SUBTLE, "Asleep", row, x); x += 6;
        put_role(ROLE_BODY, "/", row, x); x += 1;
        put_role(ROLE_WARN, "Unwary", row, x); x += 6;
        put_role(ROLE_BODY, "/", row, x); x += 1;
        put_role(ROLE_BAD, "Alert", row, x); x += 5;
        put_role(ROLE_BODY, ") tracks whether a foe has detected danger.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Morale", row, x); x += 6;
        put_role(ROLE_BODY, " is separate: ", row, x); x += 14;
        put_role(ROLE_BAD, "Aggressive", row, x); x += 10;
        put_role(ROLE_BODY, " or ", row, x); x += 4;
        put_role(ROLE_WARN, "Confident", row, x); x += 9;
        put_role(ROLE_BODY, " foes may become ", row, x); x += 17;
        put_role(ROLE_GOOD, "Fleeing", row, x); x += 7;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BAD, "- Noise", row, x); x += 7;
        put_role(ROLE_BODY, " wakes foes; ", row, x); x += 13;
        put_role(ROLE_GOOD, "stealth, waiting, and leaving sight", row, x); x += 35;
        put_role(ROLE_BODY, " can lower ", row, x); x += 11;
        put_role(ROLE_TERM, "alertness", row, x); x += 9;
        put_role(ROLE_BODY, ".", row, x);
        break;
    }

    case 3:
    {
        /* SIL-MORE: COMBAT, CRITICALS, AND ACTIVE WEAPONS */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: COMBAT & DEFENCE")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("COMBAT BASICS", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- A hit compares ", row, x); x += 17;
        put_role(ROLE_TERM, "Attack", row, x); x += 6;
        put_role(ROLE_BODY, " + ", row, x); x += 3;
        put_role(ROLE_WARN, "d20", row, x); x += 3;
        put_role(ROLE_BODY, " against ", row, x); x += 9;
        put_role(ROLE_TERM, "Evasion", row, x); x += 7;
        put_role(ROLE_BODY, " + ", row, x); x += 3;
        put_role(ROLE_WARN, "d20", row, x); x += 3;
        put_role(ROLE_BODY, "; a tie misses.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- On a hit, roll ", row, x); x += 17;
        put_role(ROLE_BAD, "Damage", row, x); x += 6;
        put_role(ROLE_BODY, "; the target rolls ", row, x); x += 19;
        put_role(ROLE_TERM, "Protection", row, x); x += 10;
        put_role(ROLE_BODY, ", and only excess hurts.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Evasion", row, x); x += 7;
        put_role(ROLE_BODY, " avoids hits. ", row, x); x += 14;
        put_role(ROLE_TERM, "Armour", row, x); x += 6;
        put_role(ROLE_BODY, " supplies ", row, x); x += 10;
        put_role(ROLE_TERM, "Protection dice", row, x); x += 15;
        put_role(ROLE_BODY, " after a hit.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Adjacent foes improve each other's ", row, x); x += 37;
        put_role(ROLE_WARN, "accuracy", row, x); x += 8;
        put_role(ROLE_BODY, ", especially ", row, x); x += 13;
        put_role(ROLE_BAD, "from behind", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Firing beside ", row, x); x += 16;
        put_role(ROLE_BAD, "alert enemies", row, x); x += 13;
        put_role(ROLE_BODY, " can provoke an attack of opportunity from each.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- The Archery ability ", row, x); x += 22;
        put_role(ROLE_GOOD, "Point Blank", row, x); x += 11;
        put_role(ROLE_BODY, " stops only the adjacent target you shoot; other foes still attack.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Hit ", row, x); x += 6;
        put_role(ROLE_TERM, "margin", row, x); x += 6;
        put_role(ROLE_BODY, " grants ", row, x); x += 8;
        put_role(ROLE_GOOD, "critical dice", row, x); x += 13;
        put_role(ROLE_BODY, "; lighter weapons earn them sooner.", row, x);
        row += 2;

        help_emit_heading("DEFENCE & CRITICALS", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Evasion", row, x); x += 7;
        put_role(ROLE_BODY, " is avoidance: if it wins or ties the opposed roll, no hit lands.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Protection", row, x); x += 10;
        put_role(ROLE_BODY, " is damage reduction, rolled only after an attack hits.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Each ", row, x); x += 7;
        put_role(ROLE_GOOD, "critical die", row, x); x += 12;
        put_role(ROLE_BODY, " adds one weapon Damage die before Protection is rolled.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Critical base", row, x); x += 13;
        put_role(ROLE_BODY, " is the fixed part of hit margin needed per bonus die: default ", row, x); x += 63;
        put_role(ROLE_WARN, "7", row, x); x += 1;
        put_role(ROLE_BODY, " + weapon weight in lb.", row, x);
        row += 2;

        help_emit_heading("ACTIVE WEAPON", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_KEY, "Tab", row, x); x += 3;
        put_role(ROLE_BODY, " chooses among equipped/", row, x); x += 24;
        put_role(ROLE_TERM, "Harness", row, x); x += 7;
        put_role(ROLE_BODY, " gear; ready ", row, x); x += 13;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, " weapons first.", row, x);
        row++;
        put_role(ROLE_BODY, "- The chooser lists compatible weapons, shields, bows, and active arrow types.", row, col);
        row++;
        x = col;
        put_role(ROLE_BODY, "- One-hand melee/throwing can use shields; ", row, x); x += 43;
        put_role(ROLE_GOOD, "Point Blank", row, x); x += 11;
        put_role(ROLE_BODY, " ability lets an active shortbow keep a round shield's Evasion and Protection.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Changing only arrows is ", row, x); x += 26;
        put_role(ROLE_GOOD, "free", row, x); x += 4;
        put_role(ROLE_BODY, "; other setup changes normally spend ", row, x); x += 37;
        put_role(ROLE_WARN, "one turn", row, x); x += 8;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Inactive weapon-set combat bonuses do not apply; ", row, x); x += 51;
        put_role(ROLE_TERM, "Belt", row, x); x += 4;
        put_role(ROLE_BODY, " gear remains equipped.", row, x);
        break;
    }

    case 10:
    {
        /* SIL-MORE: EXPLAINED COMBAT ROLLS WITH LIVE PLAYER/MONSTER TILES */
        byte player_attr;
        byte foe_attr;
        char player_char;
        char foe_char;
        int x;

        help_combat_example_visuals(&player_attr, &player_char,
            &foe_attr, &foe_char);

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: COMBAT ROLLS EXPLAINED")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("READING DICE & TOTALS", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_WARN, "d20", row, x); x += 3;
        put_role(ROLE_BODY, " = one twenty-sided die. ", row, x); x += 25;
        put_role(ROLE_WARN, "2d5", row, x); x += 3;
        put_role(ROLE_BODY, " = two five-sided dice, added together.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- A fixed ", row, x); x += 10;
        put_role(ROLE_GOOD, "+16", row, x); x += 3;
        put_role(ROLE_BODY, " is added after the die roll: ", row, x); x += 30;
        put_role(ROLE_WARN, "d20 + 16", row, x); x += 8;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Str", row, x); x += 3;
        put_role(ROLE_BODY, " means Strength; ", row, x); x += 17;
        put_role(ROLE_TERM, "lb", row, x); x += 2;
        put_role(ROLE_BODY, " means pounds. Weapon weight can cap Strength's effect.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Melee", row, x); x += 5;
        put_role(ROLE_BODY, " is hand-to-hand Attack; ", row, x); x += 25;
        put_role(ROLE_TERM, "Evasion", row, x); x += 7;
        put_role(ROLE_BODY, " is avoidance; totals decide a hit.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Margin", row, x); x += 6;
        put_role(ROLE_BODY, " = Attack minus Evasion; larger margins may add ", row, x); x += 48;
        put_role(ROLE_GOOD, "critical dice", row, x); x += 13;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Protection", row, x); x += 10;
        put_role(ROLE_BODY, " is rolled after a hit and subtracted from ", row, x); x += 43;
        put_role(ROLE_BAD, "Damage", row, x); x += 6;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("ATTACK ROLL EXAMPLE", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- You have ", row, x); x += 11;
        put_role(ROLE_GOOD, "Melee +16", row, x); x += 9;
        put_role(ROLE_BODY, "; the Orc soldier has ", row, x); x += 22;
        put_role(ROLE_TERM, "Evasion +4", row, x); x += 10;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col + 2;
        x = help_emit_tile(player_attr, player_char, row, x);
        put_role(ROLE_GOOD, "  (+16) 34", row, x); x += 10;
        put_role(ROLE_BODY, "  vs  ", row, x); x += 6;
        put_role(ROLE_TERM, "14 [+4]  ", row, x); x += 9;
        x = help_emit_tile(foe_attr, foe_char, row, x);
        put_role(ROLE_BODY, "  margin ", row, x); x += 9;
        put_role(ROLE_GOOD, "20", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Player ", row, x); x += 9;
        put_role(ROLE_WARN, "d20", row, x); x += 3;
        put_role(ROLE_BODY, " rolls 18: ", row, x); x += 11;
        put_role(ROLE_GOOD, "18 + 16 = 34", row, x); x += 12;
        put_role(ROLE_BODY, ". Orc ", row, x); x += 6;
        put_role(ROLE_WARN, "d20", row, x); x += 3;
        put_role(ROLE_BODY, " rolls 10: ", row, x); x += 11;
        put_role(ROLE_TERM, "10 + 4 = 14", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_GOOD, "Margin 20", row, x); x += 9;
        put_role(ROLE_BODY, " = 34 - 14: the hit gains ", row, x); x += 26;
        put_role(ROLE_GOOD, "two critical dice", row, x); x += 17;
        put_role(ROLE_BODY, " here.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- If both totals were ", row, x); x += 22;
        put_role(ROLE_WARN, "14", row, x); x += 2;
        put_role(ROLE_BODY, ", the tie would ", row, x); x += 16;
        put_role(ROLE_BAD, "miss", row, x); x += 4;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("DAMAGE & PROTECTION EXAMPLE", row, col); row++;
        put_role(ROLE_BODY,
            "- Assume a 3 lb longsword, a shield, and no other damage or critical bonuses.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- Longsword base ", row, x); x += 17;
        put_role(ROLE_BAD, "Damage", row, x); x += 6;
        put_role(ROLE_BODY, " is ", row, x); x += 4;
        put_role(ROLE_WARN, "2d5", row, x); x += 3;
        put_role(ROLE_BODY, ". Str 3 raises five-sided dice to ", row, x); x += 34;
        put_role(ROLE_WARN, "2d8", row, x); x += 3;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Two critical dice add ", row, x); x += 24;
        put_role(ROLE_GOOD, "2d8", row, x); x += 3;
        put_role(ROLE_BODY, ": the attack rolls ", row, x); x += 19;
        put_role(ROLE_GOOD, "4d8", row, x); x += 3;
        put_role(ROLE_BODY, " and gets ", row, x); x += 10;
        put_role(ROLE_GOOD, "23", row, x); x += 2;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col + 2;
        put_role(ROLE_GOOD, "4d8 = 23", row, x); x += 8;
        put_role(ROLE_BODY, " Damage  -  ", row, x); x += 12;
        put_role(ROLE_TERM, "2d4 = 3", row, x); x += 7;
        put_role(ROLE_BODY, " Protection  =  ", row, x); x += 16;
        put_role(ROLE_BAD, "20 health lost", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- The Orc's ", row, x); x += 12;
        put_role(ROLE_TERM, "2d4 Protection", row, x); x += 14;
        put_role(ROLE_BODY, " rolls 3; ", row, x); x += 10;
        put_role(ROLE_BAD, "23 - 3 = 20 health lost", row, x); x += 23;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Critical base is margin per bonus die before weapon weight: normally 7.",
            row++, col);
        put_role(ROLE_BODY,
            "- A 3 lb weapon needs about 10 margin per die; Finesse lowers it to 8.",
            row, col);
        break;
    }

    case 4:
    {
        /* SIL-MORE: CRAFTING, PROGRESSION, AND PRACTICAL TACTICS */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: EARLY TIPS")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("CRAFTING & PROGRESSION", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- Forge uses are ", row, x); x += 17;
        put_role(ROLE_WARN, "finite", row, x); x += 6;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_TERM, "Smithing", row, x); x += 8;
        put_role(ROLE_BODY, " skill and abilities determine your options.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- The Smithing screen previews difficulty, materials, forge uses, and costs.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Train Skills", row, x);
        x += (int)strlen(lore_text("Train Skills"));
        put_role(ROLE_BODY, " raises skills. The next rank costs ", row, x);
        x += (int)strlen(lore_text(" raises skills. The next rank costs "));
        put_role(ROLE_WARN, "100 x new rank", row, x); x += 14;
        put_role(ROLE_BODY, " experience.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Abilities", row, x);
        x += (int)strlen(lore_text("Abilities"));
        put_role(ROLE_BODY, " lets you buy ", row, x);
        x += (int)strlen(lore_text(" lets you buy "));
        put_role(ROLE_GOOD, "abilities", row, x); x += 9;
        put_role(ROLE_BODY, "; costs rise within a skill and ", row, x); x += 32;
        put_role(ROLE_GOOD, "affinities", row, x); x += 10;
        put_role(ROLE_BODY, " can reduce them.", row, x);
        row += 2;

        help_emit_heading("TACTICS", row, col); row++;
        x = col;
        put_role(ROLE_GOOD, "- Lure and isolate", row, x); x += 18;
        put_role(ROLE_BODY, " foes; ", row, x); x += 7;
        put_role(ROLE_BAD, "adjacent enemies", row, x); x += 16;
        put_role(ROLE_BODY, " improve one another's attacks.", row, x);
        row++;
        x = col;
        put_role(ROLE_GOOD, "- Doors and corners", row, x); x += 19;
        put_role(ROLE_BODY, " limit attackers, but capable foes ", row, x); x += 35;
        put_role(ROLE_BAD, "open or bash through", row, x); x += 20;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_GOOD, "- Opening is quiet", row, x); x += 18;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_BAD, "bashing and tunnelling are loud", row, x); x += 31;
        put_role(ROLE_BODY, " and can draw attention.", row, x);
        row += 2;

        help_emit_heading("STEALTH & RECOVERY", row, col); row++;
        x = col;
        put_role(ROLE_TERM, "- Stealth mode", row, x); x += 14;
        put_role(ROLE_BODY, " boosts Stealth but ", row, x); x += 20;
        put_role(ROLE_WARN, "slows movement", row, x); x += 14;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_GOOD, "waiting avoids this cost", row, x); x += 24;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Rest", row, x); x += 4;
        put_role(ROLE_BODY, " can wait for recovery, but monsters and ", row, x);
        x += (int)strlen(lore_text(" can wait for recovery, but monsters and "));
        put_role(ROLE_WARN, "Deep Call", row, x); x += 9;
        put_role(ROLE_BODY, " keep advancing.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Keep ", row, x); x += 7;
        put_role(ROLE_GOOD, "light, food, and an escape route", row, x); x += 32;
        put_role(ROLE_BODY, "; rest behind ", row, x); x += 14;
        put_role(ROLE_GOOD, "controlled terrain", row, x); x += 18;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("DISEASE", row++, col);
        put_role(ROLE_BODY, "- Disease causes -1 Constitution on infection, then -1 to a random attribute every 150 player turns (300 with Hardiness).", row++, col);
        put_role(ROLE_WARN, "- It continues while resting and never clears on its own.", row++, col);
        put_role(ROLE_BODY, "- A Herb of Healing cures every disease and removes its attribute penalties, leaving unrelated drain unchanged.", row++, col);
        put_role(ROLE_BODY, "- Base exposure chances: Herb of Sickness 100%, Dried Meat 20%, searching orc remains 3%.", row++, col);
        put_role(ROLE_BODY, "- Each exposure rolls the full list of eight diseases; immunity blocks any disease cured earlier in this run.", row++, col);
        put_role(ROLE_BODY, "- Healing is the only herb that cures Angband Plague. Other diseases also have a random cure herb.", row++, col);
        put_role(ROLE_BODY, "- Potions of Healing or Miruvor cure every disease, including Angband Plague. Hardiness halves infection chances.", row++, col);
        put_role(ROLE_BODY, "- A Gem of Self Knowledge with Alchemy shows the disease name and cure herb.", row++, col);
        put_role(ROLE_BODY, "- Without Alchemy, each use has a 50% chance to identify the name; once known, a 50% chance identifies the cure herb.", row++, col);
        put_role(ROLE_BODY, "- Human and elven thralls can fully identify your disease's name and cure as a quest reward.", row++, col);
        put_role(ROLE_BODY, "- For diseases other than Angband Plague, they can instead diagnose it and give you one matching cure herb.", row++, col);
        put_role(ROLE_BODY, "- Discoveries are remembered for the current infection and saved. A new infection gets a new name and cure and resets them.", row++, col);
        put_role(ROLE_BODY, "- Eating the correct cure herb cures disease and removes its attribute penalties instead of applying its normal effect or nourishment.", row++, col);
        put_role(ROLE_BODY, "- Other herbs act normally. Healing cures disease even before its name or other cure herb is known.", row++, col);
        row++;
        help_emit_heading("SHALLOW WATER", row++, col);
        put_role(ROLE_BODY, "- Only gems spawn in water. Flooding can cover existing items; new items avoid lava and poisonous acid.", row++, col);
        put_role(ROLE_BODY, "- Submerged items need clear sight and one tile of detection range per 5 Perception (your own square at 0).", row++, col);
        put_role(ROLE_BODY, "- Entering, crossing, or leaving water costs 150% movement energy.", row++, col);
        put_role(ROLE_WARN, "- Each water tile entered on foot has a 0.5% base chance of disease exposure, before immunity or Hardiness. Standing still or leaping over water does not.", row++, col);
        put_role(ROLE_BODY, "- Each wading move splashes: -3 Stealth for that action. Standing actions cost normally.", row++, col);
        put_role(ROLE_BODY, "- Water holds no scent. Wading leaves no fresh tracks on nearby banks; old land tracks remain.", row++, col);
        put_role(ROLE_BODY, "- Flying monsters ignore the movement cost. Water does not stop sight or hearing.", row++, col);
        put_role(ROLE_BODY, "- With Leaping and a run-up, direct movement can jump a single water tile to a known dry bank.", row++, col);
        put_role(ROLE_BODY, "- A successful leap avoids wading and splashing; normal landing noise still applies. Click-to-travel wades.", row++, col);
        put_role(ROLE_BODY, "- Dark blue deep water costs 400% movement energy, including entry and exit. You cannot attack while submerged; bridges stay dry.", row++, col);
        row++;
        help_emit_heading("MOLTEN LAVA", row++, col);
        put_role(ROLE_WARN, "- Without net fire resistance, touching lava on the ground kills immediately.", row++, col);
        put_role(ROLE_BODY, "- Lava deals 60 raw damage: with 1/2/3 net resistance levels, take 40/30/24 damage on entry and each turn here.", row++, col);
        put_role(ROLE_BODY, "- Fire caves remove one resistance level. Equipment and temporary fire resistance both count; armour does not.", row++, col);
        put_role(ROLE_WARN, "- Submerged items can suffer normal fire damage. Bridges and successful leaps protect your items.", row++, col);
        put_role(ROLE_BODY, "- With Leaping and a run-up, jump one lava tile to a known bank. Heat damage uses one extra resistance level.", row++, col);
        put_role(ROLE_BODY, "- A blocked landing puts you into the lava. Click-to-travel avoids lava; direct movement asks before entry.", row++, col);
        put_role(ROLE_BODY, "- Fire-resistant monsters take no damage. Other ground monsters die; flyers take 40 heat damage per turn.", row++, col);
        put_role(ROLE_BODY, "- Lava lights nearby squares within radius 2, with walls blocking the glow.", row++, col);
        row++;
        help_emit_heading("POISONOUS ACID", row++, col);
        put_role(ROLE_BODY, "- Green poisonous acid forms pools and rivers. Movement costs normal energy.", row++, col);
        put_role(ROLE_WARN, "- Contact adds 8 poison stacks before resistance and poison protection. Poison caves remove one resistance level.", row++, col);
        put_role(ROLE_BODY, "- Entry and later actions on acid apply a dose, at most once per action. Leaving does not cure poison.", row++, col);
        put_role(ROLE_WARN, "- The acid can damage submerged items, even with poison resistance. Normal acid item protection applies.", row++, col);
        put_role(ROLE_BODY, "- Each poisoned creature takes one fifth of its remaining stacks as damage per action, rounded up, consuming those stacks.", row++, col);
        put_role(ROLE_BODY, "- Poison prevents ordinary Health recovery. Antidotes remove your existing poison.", row++, col);
        put_role(ROLE_BODY, "- Flying or poison-resistant monsters avoid acid exposure. Susceptible monsters prefer dry routes and positions.", row++, col);
        put_role(ROLE_BODY, "- Leap over a single acid tile to avoid contact; a blocked landing poisons you. Click-to-travel avoids acid.", row++, col);
        row++;
        help_emit_heading("ICE", row++, col);
        put_role(ROLE_BODY, "- Ice caves contain frozen pools and rivers. Ice costs normal movement energy.", row++, col);
        put_role(ROLE_WARN, "- Grounded creatures have -2 attack and -2 Evasion on ice, including melee, archery and thrown attacks.", row++, col);
        put_role(ROLE_BODY, "- Flying monsters ignore the footing penalties. Cold resistance does not prevent them.", row++, col);
        put_role(ROLE_BODY, "- Knock Back sends a grounded target on ice up to two squares; flyers and leaping targets keep normal displacement.", row++, col);
        put_role(ROLE_BODY, "- Fire melts ice over water into water. Frozen coatings over solid ground thaw back to ground.", row++, col);
        put_role(ROLE_WARN, "- Melting ice has a 20% chance to break beneath a grounded creature on entry or each later turn.", row++, col);
        put_role(ROLE_BODY, "- Broken melting ice becomes water. Deep water is possible only when all eight neighbors are water or ice.", row++, col);
        put_role(ROLE_BODY, "- This keeps deep water at least two tiles from ground. Flying and successful leaps avoid breaking ice.", row++, col);
        put_role(ROLE_BODY, "- Fire melts melting ice into water; cold reinforces it into solid ice.", row++, col);
        row++;
        help_emit_heading("LIVING DUNGEON", row++, col);
        put_role(ROLE_BODY, "- Rivers rise and recede, damaged walls crumble, and heat or cold spreads into neighboring passages.", row++, col);
        put_role(ROLE_BODY, "- Exposed rubble can settle into chasms or wash away beside moving water or acid. Sheltered piles need clearing.", row++, col);
        put_role(ROLE_BODY, "- Cooling lava forms crust. An active source can flood its cooled fringe again after a warning.", row++, col);
        put_role(ROLE_BODY, "- New ice needs outside cold. Hot contact melts ice in stages; frost forms more gradually.", row++, col);
        put_role(ROLE_WARN, "- Cracks and rising floods warn of terrain changes. Inspect crossings for damage or ongoing repairs.", row++, col);
        put_role(ROLE_BODY, "- Flowing water and nearby collapses or construction muffle movement noise. They do not hide you from sight.", row++, col);
        put_role(ROLE_BODY, "- Audible changes appear in the message log. Monsters investigate physical sounds and flee unsafe ground.", row++, col);
        put_role(ROLE_BODY, "- Reforging lets characters repair damaged bridges; some orcs, men, and cats can repair or build short bridges. Their work takes time and limited supplies.", row++, col);
        row++;
        help_emit_heading("READ THE GAME", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Examine", row, x); x += 7;
        put_role(ROLE_BODY, " items and abilities; descriptions state exceptions and costs.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Use ", row, x); x += 6;
        put_role(ROLE_UI, "look, map, nearby lists, and combat history", row, x); x += 43;
        put_role(ROLE_BODY, " before choosing a route.", row, x);
        row++;
        x = col;
        put_role(ROLE_UI, "- Character Sheet", row, x); x += 17;
        put_role(ROLE_BODY, " explains bonuses, resistances, weight, and ", row, x); x += 44;
        put_role(ROLE_WARN, "Deep Call", row, x); x += 9;
        put_role(ROLE_BODY, " pace.", row, x);
        break;
    }

    case 13:
    {
        /* SIL-MORE: ATTRIBUTES, SKILLS, EXPERIENCE, AND ABILITIES */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: CHARACTER & ADVANCEMENT")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("ATTRIBUTES", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Strength", row, x); x += 8;
        put_role(ROLE_BODY,
            " raises weapon damage die sides and your carried-weight limit.",
            row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Dexterity", row, x); x += 9;
        put_role(ROLE_BODY,
            " contributes to Melee, Archery, Evasion, and Stealth.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Constitution", row, x); x += 12;
        put_role(ROLE_BODY, " sets maximum ", row, x); x += 14;
        put_role(ROLE_GOOD, "Health", row, x); x += 6;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Grace", row, x); x += 5;
        put_role(ROLE_BODY,
            " contributes to Will, Perception, Smithing, Song, and maximum Voice.",
            row, x);
        row++;
        put_role(ROLE_BODY,
            "- Pack and Harness volume limits are separate from Strength's weight limit.",
            row++, col);
        row++;

        help_emit_heading("SKILLS & CHECKS", row, col); row++;
        put_role(ROLE_BODY,
            "- Current skill = trained base + attribute + equipment + misc.",
            row++, col);
        put_role(ROLE_BODY,
            "- Character Sheet focus shows the live total and exact breakdown.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Melee", row, x); x += 5;
        put_role(ROLE_BODY, " governs close-combat and thrown-weapon attacks; ", row, x);
        row++;
        x = col + 2;
        put_role(ROLE_TERM, "Archery", row, x); x += 7;
        put_role(ROLE_BODY, " governs bow attacks.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Evasion avoids hits; Perception finds hidden things; Will resists effects.",
            row++, col);
        put_role(ROLE_BODY,
            "- Stealth avoids notice; Smithing controls forging; Song powers songs.",
            row++, col);
        row++;

        help_emit_heading("EXPERIENCE & ABILITIES", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Experience", row, x); x += 10;
        put_role(ROLE_BODY, " shows unspent XP and lifetime earned XP separately.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Train Skills", row, x);
        x += (int)strlen(lore_text("Train Skills"));
        put_role(ROLE_BODY, " raises skills; the next base rank costs ", row, x);
        x += (int)strlen(lore_text(" raises skills; the next base rank costs "));
        put_role(ROLE_WARN, "100 x new rank", row, x); x += 14;
        put_role(ROLE_BODY, " XP.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Abilities", row, x);
        x += (int)strlen(lore_text("Abilities"));
        put_role(ROLE_BODY,
            " shows each ability's required base skill and exact cost.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Later abilities in one skill usually cost more.",
            row++, col);
        put_role(ROLE_BODY,
            "- Affinities, penalties, traits, and curses can modify the shown cost.",
            row++, col);
        put_role(ROLE_BODY,
            "- Read each mechanical effect; names and lore omit some exceptions.",
            row, col);
        break;
    }

    case 14:
    {
        /* SIL-MORE: TURN-BASED EXPLORATION, DETECTION, AND INFORMATION */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: EXPLORATION & INFORMATION")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("TURN-BASED EXPLORATION", row, col); row++;
        put_role(ROLE_BODY,
            "- The world waits for input; movement, attacks, and most item uses spend turns.",
            row++, col);
        put_role(ROLE_BODY,
            "- Help, sheets, descriptions, maps, nearby lists, and lore are free.",
            row++, col);
        put_role(ROLE_BODY,
            "- Move in eight directions; moving into a visible foe attacks it.",
            row++, col);
        put_role(ROLE_BODY,
            "- Running crosses known ground and stops when something needs attention.",
            row++, col);
        row++;

        help_emit_heading("LIGHT, SEARCHING & STEALTH", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Light", row, x); x += 5;
        put_role(ROLE_BODY, " reveals nearby tiles but also helps monsters see you.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Moving, waiting, and resting automatically check nearby hidden features.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Perception", row, x); x += 10;
        put_role(ROLE_BODY, " and local light improve detection; distance, blindness,", row, x);
        row++;
        put_role(ROLE_BODY,
            "  confusion, traps, and secret doors can make the check harder.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Stealth mode", row, x); x += 12;
        put_role(ROLE_GOOD, " reduces noise", row, x); x += 14;
        put_role(ROLE_BODY, " but ", row, x); x += 5;
        put_role(ROLE_WARN, "slows movement", row, x); x += 14;
        put_role(ROLE_BODY, "; waiting avoids the speed cost.", row, x);
        row++;

        help_emit_heading("READING WHAT YOU KNOW", row, col); row++;
        put_role(ROLE_BODY,
            "- Descriptions separate observed facts from details you have not learned.",
            row++, col);
        put_role(ROLE_BODY,
            "- Examining gear can identify it; Perception and Smithing help.",
            row++, col);
        put_role(ROLE_BODY,
            "- Look/Map inspect places; nearby lists summarize visible monsters and items.",
            row++, col);
        put_role(ROLE_BODY,
            "- Knowledge records learned objects, monsters, abilities, and lore.",
            row++, col);
        put_role(ROLE_BODY,
            "- A monster's Observations show what it currently believes about you.",
            row++, col);
        put_role(ROLE_BODY,
            "  Names such as fire resistance are its conclusions, not your hidden stats.",
            row++, col);
        put_role(ROLE_BODY,
            "  A weak, moderate, or strong label shows confidence; memories fade.",
            row++, col);
        put_role(ROLE_BODY,
            "  Green marks resistance or defense; red marks vulnerability or harm; yellow marks tactics.",
            row++, col);
        put_role(ROLE_BODY,
            "  Impale threatens a line; sweeps threaten everyone beside you.", row++, col);
        put_role(ROLE_BODY,
            "  Follow Through threatens another nearby foe after a kill.", row++, col);
        put_role(ROLE_BODY,
            "  Weapon fear records frightening hits that lowered its morale.", row++, col);
        put_role(ROLE_BODY,
            "- For exact numbers, trust the live description and current-state panel.",
            row, col);
        break;
    }

    case 15:
    {
        /* SIL-MORE: SONGS, CONDITIONS, HINTS, QUESTS, AND THRALLS */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: SONGS, STATUS & OBJECTIVES")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("SONGS & VOICE", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Song menu", row, x); x += 9;
        put_role(ROLE_BODY,
            " chooses or stops a song. The primary starts at full ", row, x);
        x += (int)strlen(
            " chooses or stops a song. The primary starts at full ");
        put_role(ROLE_TERM, "Song", row, x); x += 4;
        put_role(ROLE_BODY, " skill.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Woven Themes adds a minor theme; it normally starts at half Song skill.",
            row++, col);
        put_role(ROLE_BODY,
            "- Woven synergies, Silence, and hero traits can change either theme's strength.",
            row++, col);
        put_role(ROLE_BODY,
            "- Both song effects apply and spend their own Voice cost.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- Singing spends ", row, x); x += 17;
        put_role(ROLE_TERM, "Voice", row, x); x += 5;
        put_role(ROLE_BODY, ", which does not regenerate while any song is active.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Stop singing before resting when you need to recover Voice.",
            row++, col);
        row++;

        help_emit_heading("STATUS & CONSEQUENCES", row, col); row++;
        put_role(ROLE_BODY,
            "- Health reaching 0 is fatal; Voice fuels songs. The panel shows both.",
            row++, col);
        put_role(ROLE_BODY,
            "- Status rows show current conditions and remaining durations when known.",
            row++, col);
        put_role(ROLE_BODY,
            "- Read new messages before acting: poison, bleeding, hunger, fear, and other",
            row++, col);
        put_role(ROLE_BODY,
            "  effects can change movement, combat, recovery, or available choices.",
            row++, col);
        put_role(ROLE_BODY,
            "- Rest advances monsters, hunger, timed effects, and minimum-depth pressure.",
            row++, col);
        row++;

        help_emit_heading("HINTS, QUESTS & THRALLS", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Hints & Quests", row, x); x += 14;
        put_role(ROLE_BODY, " keeps separate Hints, Quests, and Thralls tabs.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Hints archives encountered notes; All Tips exposes the general tutorial set.",
            row++, col);
        put_role(ROLE_BODY,
            "- Quest and Thrall entries show objectives, rewards, and known locations.",
            row++, col);
        x = col;
        put_role(ROLE_BODY, "- Use ", row, x); x += 6;
        put_role(ROLE_UI, "Look", row, x); x += 4;
        put_role(ROLE_BODY, " or ", row, x); x += 4;
        put_role(ROLE_UI, "Map", row, x); x += 3;
        put_role(ROLE_BODY,
            " from an entry when offered; the live objective is authoritative.",
            row, x);
        break;
    }

    case 5:
    {
        static const u16b grid_directions[] = {
            MOVEMENT_INPUT_DIRECTION_NORTHWEST,
            MOVEMENT_INPUT_DIRECTION_NORTH,
            MOVEMENT_INPUT_DIRECTION_NORTHEAST,
            MOVEMENT_INPUT_DIRECTION_WEST,
            MOVEMENT_INPUT_DIRECTION_NONE,
            MOVEMENT_INPUT_DIRECTION_EAST,
            MOVEMENT_INPUT_DIRECTION_SOUTHWEST,
            MOVEMENT_INPUT_DIRECTION_SOUTH,
            MOVEMENT_INPUT_DIRECTION_SOUTHEAST,
        };
        char grid_keys[9][32];
        char line[512];
        char key_buf[48];
        char heading[512];
        u16b modifiers = 0;

        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("HELP [%d/%d]: MOVEMENT & MISCELLANEOUS")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, 0, 1);
        }

        for (int n = 0; n < 9; n++)
        {
            const movement_input_binding* binding = (n == 4)
                ? help_find_movement_binding(MOVEMENT_INPUT_ACTION_WAIT,
                    MOVEMENT_INPUT_DIRECTION_NONE)
                : help_find_movement_binding(MOVEMENT_INPUT_ACTION_MOVE_DIR,
                    grid_directions[n]);

            if (binding)
                help_movement_binding_label(binding, grid_keys[n],
                    sizeof(grid_keys[n]));
            else
                SDL_strlcpy(grid_keys[n], "--", sizeof(grid_keys[n]));
        }

        row = 3;
        col = 2;
        strnfmt(heading, sizeof(heading), tutorial_help_text("Keyboard movement - %s"),
            sdl_config_movement_preset_label(config.movement_keyboard_preset));
        help_emit_heading(heading, row - 2, col);

        strnfmt(line, sizeof(line), "%-8s %-8s %-8s",
            grid_keys[0], grid_keys[1], grid_keys[2]);
        put_role(ROLE_KEY, line, row++, col);
        strnfmt(line, sizeof(line), "%-8s %-8s %-8s",
            grid_keys[3], grid_keys[4], grid_keys[5]);
        put_role(ROLE_KEY, line, row++, col);
        strnfmt(line, sizeof(line), "%-8s %-8s %-8s",
            grid_keys[6], grid_keys[7], grid_keys[8]);
        put_role(ROLE_KEY, line, row++, col);

        put_role(ROLE_SUBTLE, "Outer keys move or attack; the centre waits.",
            row++, col);
        help_movement_bindings_label(MOVEMENT_INPUT_ACTION_WAIT,
            MOVEMENT_INPUT_DIRECTION_NONE, key_buf, sizeof(key_buf));
        strnfmt(line, sizeof(line), tutorial_help_text("Wait: %s"), key_buf);
        put_role(ROLE_SUBTLE, line, row++, col);

        if (help_directional_action_uses_move_keys(
                MOVEMENT_INPUT_ACTION_RUN_DIR, &modifiers))
        {
            help_modifier_label(modifiers, key_buf, sizeof(key_buf));
            strnfmt(line, sizeof(line), tutorial_help_text("Run: %s + a movement key"), key_buf);
        }
        else
        {
            help_movement_bindings_label(MOVEMENT_INPUT_ACTION_RUN_DIR,
                MOVEMENT_INPUT_DIRECTION_NORTH, key_buf, sizeof(key_buf));
            strnfmt(line, sizeof(line), tutorial_help_text("Run north: %s"), key_buf);
        }
        put_role(ROLE_SUBTLE, line, row++, col);

        if (help_directional_action_uses_move_keys(
                MOVEMENT_INPUT_ACTION_INTERACT_DIR, &modifiers))
        {
            help_modifier_label(modifiers, key_buf, sizeof(key_buf));
            strnfmt(line, sizeof(line), tutorial_help_text("Interact: %s + a movement key"), key_buf);
        }
        else
        {
            help_movement_bindings_label(MOVEMENT_INPUT_ACTION_INTERACT_DIR,
                MOVEMENT_INPUT_DIRECTION_NORTH, key_buf, sizeof(key_buf));
            strnfmt(line, sizeof(line), tutorial_help_text("Interact north: %s"), key_buf);
        }
        put_role(ROLE_SUBTLE, line, row++, col);

        help_movement_bindings_label(MOVEMENT_INPUT_ACTION_REST,
            MOVEMENT_INPUT_DIRECTION_NONE, key_buf, sizeof(key_buf));
        strnfmt(line, sizeof(line), tutorial_help_text("Rest: %s"), key_buf);
        put_role(ROLE_SUBTLE, line, row, col);

        row = 12;
        help_emit_heading("Interacting with a square", row++, col);
        put_role(ROLE_SUBTLE, "- tunnels through rubble/walls", row, col + 2); row++;
        put_role(ROLE_SUBTLE, "- closes open doors or bashes closed ones", row, col + 2); row++;
        put_role(ROLE_SUBTLE, "- disarms floor traps", row, col + 2);          row++;
        put_role(ROLE_SUBTLE, "- disarms/opens chests and searches skeletons", row, col + 2); row++;
        put_role(ROLE_SUBTLE, "- attacks monsters without moving", row, col + 2); row += 2;
        put_role(ROLE_SUBTLE, "Interacting with your own square also:", row, col); row++;
        put_role(ROLE_SUBTLE, "- picks up an item, preferring Harness when movable", row, col + 2); row++;
        put_role(ROLE_SUBTLE, "- uses a staircase/forge", row, col + 2); row++;
        if (streq(tutorial_language(), "en")) {
            put_role(ROLE_SUBTLE, "- can be done by pressing , or Space", row, col + 2);
            put_role(ROLE_KEY, ",", row, col + 28);
            put_role(ROLE_KEY, "Space", row, col + 33);
        } else {
            strnfmt(line, sizeof(line), tutorial_help_text("- Press %s or %s to interact with your own square."),
                ",", "Space");
            put_role(ROLE_SUBTLE, line, row, col + 2);
        }

        row += 4; col = 2;
        help_emit_heading("Miscellaneous", row - 2, col);

#define HELP_MISC_COMMAND(KEY, EXTRAS, ACTION, TEXT, ATTR)                    \
        do {                                                                   \
            help_describe_action_bindings((KEY), (EXTRAS), (ACTION),          \
                key_buf, sizeof(key_buf));                                    \
            put_role(ROLE_KEY, key_buf, row, col);                            \
            put_role((ATTR), (TEXT), row, col + MAX(18, (int)strlen(key_buf) + 2)); \
            row++;                                                             \
        } while (0)

        HELP_MISC_COMMAND('f', "F", "f", "ranged attack (active weapon)", ROLE_SUBTLE);
        HELP_MISC_COMMAND('s', NULL, "s", "sing", ROLE_SUBTLE);
        HELP_MISC_COMMAND('S', NULL, "S", "stealth mode", ROLE_SUBTLE);
        HELP_MISC_COMMAND('l', NULL, "l", "look", ROLE_SUBTLE);
        HELP_MISC_COMMAND('L', NULL, "L", "pan view", ROLE_SUBTLE);
        HELP_MISC_COMMAND('M', NULL, "M", "display map", ROLE_SUBTLE);
        HELP_MISC_COMMAND('m', NULL, "m", "main menu", ROLE_UI);
        HELP_MISC_COMMAND('\t', NULL, "\t", "change active weapon", ROLE_UI);
        HELP_MISC_COMMAND('y', NULL, "y", "abilities", ROLE_UI);
        HELP_MISC_COMMAND('h', "@", "h", "character sheet", ROLE_UI);
        HELP_MISC_COMMAND('H', NULL, "H", "train skills", ROLE_UI);
        HELP_MISC_COMMAND('O', NULL, "O", "options", ROLE_UI);
        HELP_MISC_COMMAND(KTRL('S'), NULL, "\023", "save", ROLE_UI);
        HELP_MISC_COMMAND(KTRL('X'), NULL, "\030", "save and quit", ROLE_UI);

#undef HELP_MISC_COMMAND
        break;
    }

    case 6:
    {
        /* SIL-MORE: TERRAIN & ITEMS */
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("HELP [%d/%d]: TERRAIN & ITEMS")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, 0, 1);
        }

        row = 3; col = 3;
        help_emit_heading("Terrain ", row - 2, col - 1);

        /* Keep gameplay glyph colours as-is; only change the labels to ROLE_BODY */
        if (hybrid_walls) { c_put_str(TERM_L_WHITE + (MAX_COLORS * BG_DARK), "#", row, col); }
        else if (solid_walls) { c_put_str(TERM_L_WHITE + (MAX_COLORS * BG_SAME), "#", row, col); }
        else { c_put_str(TERM_L_WHITE, "#", row, col); }
        put_role(ROLE_BODY, "wall (granite or damaged)", row, col + 2); row++;
        c_put_str(TERM_WHITE + (MAX_COLORS * BG_SAME), "%", row, col); put_role(ROLE_BODY, "quartz vein", row, col + 2); row++;
        put_role(ROLE_SUBTLE, "Quartz has crystals and mineral rewards; damaged walls only leave rubble.", row, col); row++;
        c_put_str(TERM_DARK, "%", row, col); put_role(ROLE_BODY, "chasm", row, col + 2); row++;
        c_put_str(TERM_SLATE, ":", row, col); put_role(ROLE_BODY, "rubble", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "+", row, col); put_role(ROLE_BODY, "closed door", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "'", row, col); put_role(ROLE_BODY, "open door", row, col + 2); row++;
        c_put_str(TERM_L_GREEN, "+", row, col); c_put_str(TERM_L_BLUE, "+", row, col + 1); c_put_str(TERM_VIOLET, "+", row, col + 2); put_role(ROLE_BODY, "warded doors", row, col + 4); row++;
        c_put_str(TERM_L_WHITE, ">", row, col); put_role(ROLE_BODY, "staircase down", row, col + 2); row++;
        c_put_str(TERM_L_WHITE, "<", row, col); put_role(ROLE_BODY, "staircase up", row, col + 2); row++;
        c_put_str(TERM_SLATE, "0", row, col); put_role(ROLE_BODY, "forge", row, col + 2); row++;
        c_put_str(TERM_YELLOW, "^", row, col); put_role(ROLE_BODY, "trap", row, col + 2); row++;
        c_put_str(TERM_L_GREEN, ";", row, col); put_role(ROLE_BODY, "warding glyph", row, col + 2); row++;
        c_put_str(TERM_L_WHITE, ".", row, col); put_role(ROLE_BODY, "empty floor", row, col + 2); row++;

        row += 3; col = 3;
        help_emit_heading("Items", row - 2, col - 1);
        c_put_str(TERM_L_WHITE, "| ", row, col); put_role(ROLE_BODY, "blades", row, col + 2); row++;
        c_put_str(TERM_SLATE, "/ ", row, col); put_role(ROLE_BODY, "axes & polearms", row, col + 2); row++;
        c_put_str(TERM_UMBER, "\\ ", row, col); put_role(ROLE_BODY, "blunt weapons", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "( ", row, col); put_role(ROLE_BODY, "soft armour", row, col + 2); row++;
        c_put_str(TERM_L_WHITE, "[ ", row, col); put_role(ROLE_BODY, "mail", row, col + 2); row++;
        c_put_str(TERM_L_WHITE, ") ", row, col); put_role(ROLE_BODY, "shields", row, col + 2); row++;
        c_put_str(TERM_L_WHITE, "] ", row, col); put_role(ROLE_BODY, "misc armour", row, col + 2); row++;
        c_put_str(TERM_RED, "= ", row, col); put_role(ROLE_BODY, "rings", row, col + 2); row++;
        c_put_str(TERM_ORANGE, "\" ", row, col); put_role(ROLE_BODY, "amulets", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "~ ", row, col); put_role(ROLE_BODY, "light sources", row, col + 2); row++;
        c_put_str(TERM_UMBER, "} ", row, col); put_role(ROLE_BODY, "bows", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "- ", row, col); put_role(ROLE_BODY, "arrows / Quiver", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, ", ", row, col); put_role(ROLE_BODY, "food", row, col + 2); row++;
        c_put_str(TERM_L_BLUE, "! ", row, col); put_role(ROLE_BODY, "potions", row, col + 2); row++;
        c_put_str(TERM_UMBER, "_ ", row, col); put_role(ROLE_BODY, "staves", row, col + 2); row++;
        c_put_str(TERM_L_UMBER, "? ", row, col); put_role(ROLE_BODY, "instruments", row, col + 2); row++;
        c_put_str(TERM_YELLOW, "! ", row, col); put_role(ROLE_BODY, "flasks of oil", row, col + 2); row++;

        if (help_keyboard_available())
        {
            row += 3;
            col = 3;
            help_emit_heading("Inventory Browser", row - 2, col - 1);
            put_role(ROLE_KEY, "Space/u", row, col);
            put_role(ROLE_UI, "use / equip", row++, col + 18);
            put_role(ROLE_KEY, "x", row, col);
            put_role(ROLE_UI, "preview details", row++, col + 18);
            put_role(ROLE_KEY, "z", row, col);
            put_role(ROLE_UI, "drop", row++, col + 18);
            put_role(ROLE_KEY, "y", row, col);
            put_role(ROLE_UI, "delete when offered", row++, col + 18);
            put_role(ROLE_KEY, "Tab", row, col);
            put_role(ROLE_UI, "change browser page", row++, col + 18);
            put_role(ROLE_SUBTLE,
                "The footer shows the actions available on the current page.",
                row, col);
        }
        break;
    }

    case 7:
    {
        /* SIL-MORE: CORE COMMANDS FROM THE CANONICAL KEYBIND CATALOG */
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("HELP [%d/%d]: CORE COMMANDS")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, 0, 1);
        }

        {
            char key_buf[48];

            help_emit_heading("Current bindings (Options > Input Options > Keyboard Input)",
                1, 2);
            for (int n = 0; n < COMMAND_PRIMARY_KEYBIND_COUNT; n++)
            {
                const struct keybind_entry* entry = &command_primary_keybinds[n];
                int column = 2;
                int command_row = 3 + n;

                help_describe_action_bindings(entry->key_code,
                    entry->extra_default_keys, entry->action, key_buf,
                    sizeof(key_buf));
                put_role(ROLE_KEY, key_buf, command_row, column);
                put_role(ROLE_UI, entry->key_name, command_row,
                    column + MAX(15, (int)strlen(key_buf) + 2));
            }
        }
        break;
    }

    case 12:
    {
        /* SIL-MORE: COMPLETE SUPPLEMENTARY COMMAND CATALOG */
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("HELP [%d/%d]: ALL OTHER COMMANDS")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, 0, 1);
        }

        {
            char key_buf[48];

            for (int n = 0; n < COMMAND_SECONDARY_KEYBIND_COUNT; n++)
            {
                const struct keybind_entry* entry = &command_secondary_keybinds[n];
                int column = 2;
                int command_row = 1 + n;

                help_describe_action_bindings(entry->key_code,
                    entry->extra_default_keys, entry->action, key_buf,
                    sizeof(key_buf));
                put_role(ROLE_KEY, key_buf, command_row, column);
                put_role(ROLE_UI, entry->key_name, command_row,
                    column + MAX(15, (int)strlen(key_buf) + 2));
            }
        }
        break;
    }

    case 8:
    {
        /* SIL-MORE: CONTROLLER CONTROLS */
        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header), lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: CONTROLLER CONTROLS")), display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        char action_buf[512];
        char gameplay_action[192];
        int binding = 0;

        /* Movement and Action Controls */
        col = 1;
        help_emit_heading("MOVEMENT & ACTION", row, col); row += 2;
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("Input %s; movement: D-pad %s, left stick %s, right stick %s"),
            get_sdl_gamepad_enabled() ? tutorial_help_text("on") : tutorial_help_text("off"),
            get_sdl_gamepad_use_dpad() ? tutorial_help_text("on") : tutorial_help_text("off"),
            get_sdl_gamepad_use_left_stick() ? tutorial_help_text("on") : tutorial_help_text("off"),
            get_sdl_gamepad_use_right_stick() ? tutorial_help_text("on") : tutorial_help_text("off"));
        put_role(get_sdl_gamepad_enabled() ? ROLE_BODY : ROLE_BAD,
            action_buf, row, col); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_SOUTH);
        help_binding_label(binding, gameplay_action, sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("Confirm / activate focus; %s in play"), gameplay_action);
        put_role(ROLE_KEY, "A", row, col); put_role(ROLE_BODY, " - ", row, col + 2);
        put_role(ROLE_BODY, action_buf, row, col + 5); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_WEST);
        help_binding_label(binding, gameplay_action, sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf), tutorial_help_text("Alternate in menus; %s in play"),
            gameplay_action);
        put_role(ROLE_KEY, "X", row, col); put_role(ROLE_BODY, " - ", row, col + 2);
        put_role(ROLE_BODY, action_buf, row, col + 5); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_NORTH);
        help_binding_label(binding, gameplay_action, sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf), tutorial_help_text("Secondary in menus; %s in play"),
            gameplay_action);
        put_role(ROLE_KEY, "Y", row, col); put_role(ROLE_BODY, " - ", row, col + 2);
        put_role(ROLE_BODY, action_buf, row, col + 5); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_EAST);
        help_binding_label(binding, gameplay_action, sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("Back / close / exit; %s in play"), gameplay_action);
        put_role(ROLE_KEY, "B", row, col); put_role(ROLE_BODY, " - ", row, col + 2);
        put_role(ROLE_BODY, action_buf, row, col + 5); row++;

        for (int stick = 0; stick < 2; stick++) {
            bool moves = stick ? get_sdl_gamepad_use_right_stick()
                : get_sdl_gamepad_use_left_stick();
            cptr label = stick ? "Right Stick" : "Left Stick";
            if (moves)
                strnfmt(action_buf, sizeof(action_buf),
                    tutorial_help_text("Walk; cardinal delay %d ms; diagonals immediate"),
                    get_sdl_gamepad_stick_delay_ms(stick));
            else
                SDL_strlcpy(action_buf, "Navigate UI focus; directional bindings are configurable",
                    sizeof(action_buf));
            put_role(ROLE_KEY, label, row, col);
            put_role(ROLE_BODY, " - ", row, col + (int)strlen(label));
            put_role(ROLE_BODY, action_buf, row++, col + (int)strlen(label) + 3);
        }
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("D-pad movement delay: %d ms. Menu navigation is immediate."),
            get_sdl_gamepad_dpad_diagonal_delay_ms());
        put_role(ROLE_BODY, action_buf, row++, col);

        row += 1;

        /* Left and right side controls */
        put_role(ROLE_BODY,
            "Hold <View> + D-pad to focus visible UI without a navigation stick.",
            row++, col);
        put_role(ROLE_BODY,
            "D-pad moves focus; A activates; B returns to play. A View tap keeps its binding.",
            row++, col);
        row++;
        int left_header_row = row;
        int left_start_row = row + 2;
        help_emit_heading("LEFT SIDE CONTROLS", left_header_row, col);

        row = left_start_row;
        const char* input = NULL;
        int text_col = 0;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        help_binding_label(binding, gameplay_action,
            sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("Previous page in menus; %s in play"), gameplay_action);
        input = sdl_gamepad_button_label(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_trigger_binding(0);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = sdl_gamepad_trigger_label(0);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_LEFT_PADDLE1);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = "L4 (Back)";
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_LEFT_PADDLE2);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = "L5 (Back)";
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_shoulder_combo_binding();
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = sdl_gamepad_playstation_prompts() ? "L1+R1 Combo" : "LB+RB Combo";
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        int left_end_row = row;

        col = 1;
        row = left_end_row + 1;
        help_emit_heading("RIGHT SIDE CONTROLS", row, col);
        row += 2;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        help_binding_label(binding, gameplay_action,
            sizeof(gameplay_action), false);
        strnfmt(action_buf, sizeof(action_buf),
            tutorial_help_text("Next page in menus; %s in play"), gameplay_action);
        input = sdl_gamepad_button_label(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_trigger_binding(1);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = sdl_gamepad_trigger_label(1);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = "R4 (Back)";
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = "R5 (Back)";
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_START);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = sdl_gamepad_button_label(SDL_GAMEPAD_BUTTON_START);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        binding = get_sdl_gamepad_button_binding(SDL_GAMEPAD_BUTTON_BACK);
        help_binding_label(binding, action_buf, sizeof(action_buf), false);
        input = sdl_gamepad_button_label(SDL_GAMEPAD_BUTTON_BACK);
        put_role(ROLE_KEY, input, row, col);
        text_col = col + (int)strlen(input);
        put_role(ROLE_BODY, " - ", row, text_col);
        put_role(ROLE_BODY, action_buf, row, text_col + 3); row++;

        int right_end_row = row;

        row = (left_end_row > right_end_row) ? left_end_row : right_end_row;
        row += 1;
        {
            char shift_label[16];
            char south[192], east[192], west[192], north[192];
            char note_buf[HELP_DOC_MAX_COLS];

            help_prompt_label(GAMEPAD_BIND_SHIFT, "L2", shift_label, sizeof(shift_label));
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_SOUTH), south, sizeof(south), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_EAST), east, sizeof(east), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_WEST), west, sizeof(west), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_NORTH), north, sizeof(north), true);
            strnfmt(note_buf, sizeof(note_buf),
                tutorial_help_text("%s combos: A=%s  B=%s  X=%s  Y=%s"),
                shift_label, south, east, west, north);
            put_role(ROLE_SUBTLE, note_buf, row, 1);
        }

        row += 1;
        {
            char ctrl_label[16];
            char south[192], east[192], west[192], north[192];
            char note_buf[HELP_DOC_MAX_COLS];

            help_prompt_label(GAMEPAD_BIND_CTRL, "R2", ctrl_label, sizeof(ctrl_label));
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_SOUTH), south, sizeof(south), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_EAST), east, sizeof(east), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_WEST), west, sizeof(west), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_NORTH), north, sizeof(north), true);
            strnfmt(note_buf, sizeof(note_buf),
                tutorial_help_text("%s combos: A=%s  B=%s  X=%s  Y=%s"),
                ctrl_label, south, east, west, north);
            put_role(ROLE_SUBTLE, note_buf, row, 1);
        }

        row += 1;
        {
            char shift_label[16];
            char ctrl_label[16];
            char shift_l1[192], shift_r1[192], ctrl_l1[192], ctrl_r1[192];
            char note_buf[HELP_DOC_MAX_COLS];

            help_prompt_label(GAMEPAD_BIND_SHIFT, "L2", shift_label, sizeof(shift_label));
            help_prompt_label(GAMEPAD_BIND_CTRL, "R2", ctrl_label, sizeof(ctrl_label));
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), shift_l1,
                sizeof(shift_l1), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_SHIFT, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), shift_r1,
                sizeof(shift_r1), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_LEFT_SHOULDER), ctrl_l1,
                sizeof(ctrl_l1), true);
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER), ctrl_r1,
                sizeof(ctrl_r1), true);
            strnfmt(note_buf, sizeof(note_buf),
                tutorial_help_text("Shoulders: %s+L1=%s  %s+R1=%s  %s+L1=%s  %s+R1=%s"),
                shift_label, shift_l1, shift_label, shift_r1,
                ctrl_label, ctrl_l1, ctrl_label, ctrl_r1);
            put_role(ROLE_SUBTLE, note_buf, row, 1);
        }

        row += 1;
        {
            char ctrl_label[16];
            char view_action[192];
            char note_buf[HELP_DOC_MAX_COLS];

            help_prompt_label(GAMEPAD_BIND_CTRL, "R2", ctrl_label, sizeof(ctrl_label));
            help_binding_label(get_sdl_gamepad_combo_binding(
                GAMEPAD_MODIFIER_CTRL, GAMEPAD_CAPTURE_BUTTON,
                SDL_GAMEPAD_BUTTON_BACK), view_action, sizeof(view_action), true);
            strnfmt(note_buf, sizeof(note_buf),
                tutorial_help_text("View combo: %s+Back=%s"), ctrl_label, view_action);
            put_role(ROLE_SUBTLE, note_buf, row, 1);
        }

        row += 1;
        put_role(ROLE_SUBTLE,
            "Customize bindings via Options -> Input Options -> Controller Settings.",
            row, 1);
        
        break;
    }

    case 9:
    {
        /* SIL-MORE: PACK, HARNESS, QUIVER, SUPPLIES, AND JEWELRY */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: STORAGE & READINESS")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("WHAT THE LIMITS MEAN", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "qt", row, x); x += 2;
        put_role(ROLE_BODY, " measures volume; ", row, x); x += 18;
        put_role(ROLE_TERM, "lb", row, x); x += 2;
        put_role(ROLE_BODY, " measures weight. These are separate limits.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, " holds ", row, x); x += 7;
        put_role(ROLE_GOOD, "26.0 qt stored gear", row, x); x += 19;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_TERM, "Harness", row, x); x += 7;
        put_role(ROLE_BODY, " holds ", row, x); x += 7;
        put_role(ROLE_GOOD, "21.0 qt ready gear", row, x); x += 18;
        put_role(ROLE_BODY, ". They do not share space.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Constitution", row, x); x += 12;
        put_role(ROLE_BODY, " (Will ability) adds ", row, x); x += 21;
        put_role(ROLE_GOOD, "+6.0 qt", row, x); x += 7;
        put_role(ROLE_BODY, " to ", row, x); x += 4;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_TERM, "Grace", row, x); x += 5;
        put_role(ROLE_BODY, " (Perception ability) adds ", row, x); x += 27;
        put_role(ROLE_GOOD, "+6.0 qt", row, x); x += 7;
        put_role(ROLE_BODY, " to ", row, x); x += 4;
        put_role(ROLE_TERM, "Harness", row, x); x += 7;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Exceeding either volume limit or total carried weight ", row, x); x += 56;
        put_role(ROLE_BAD, "slows you", row, x); x += 9;
        put_role(ROLE_BODY, "; severe overload stops movement.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Worn ", row, x); x += 7;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, " apparel: ", row, x); x += 10;
        put_role(ROLE_GOOD, "no volume", row, x); x += 9;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_TERM, "Harness", row, x); x += 7;
        put_role(ROLE_BODY, " gear keeps volume; ", row, x); x += 20;
        put_role(ROLE_GOOD, "no slot cap", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Quiver", row, x); x += 6;
        put_role(ROLE_BODY, ": ", row, x); x += 2;
        put_role(ROLE_GOOD, "48 mixed arrows", row, x); x += 15;
        put_role(ROLE_BODY, ". Loose arrows use ", row, x); x += 19;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, " volume; ", row, x); x += 9;
        put_role(ROLE_WARN, "all still weigh", row, x); x += 15;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Supplies", row, x); x += 8;
        put_role(ROLE_BODY, ": normally ", row, x); x += 11;
        put_role(ROLE_GOOD, "25.0 lb", row, x); x += 7;
        put_role(ROLE_BODY, ", or ", row, x); x += 5;
        put_role(ROLE_GOOD, "50.0 lb", row, x); x += 7;
        put_role(ROLE_BODY, " with its blessing; light/oil excluded.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- Lights: ", row, x); x += 10;
        put_role(ROLE_GOOD, "5 torches", row, x); x += 9;
        put_role(ROLE_BODY, " or ", row, x); x += 4;
        put_role(ROLE_GOOD, "3 permanent", row, x); x += 11;
        put_role(ROLE_BODY, "; oil: ", row, x); x += 7;
        put_role(ROLE_GOOD, "4 container slots", row, x); x += 17;
        put_role(ROLE_BODY, ", ", row, x); x += 2;
        put_role(ROLE_WARN, "10,000 turns", row, x); x += 12;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_TERM, "Jewelry", row, x); x += 7;
        put_role(ROLE_BODY, " has ", row, x); x += 5;
        put_role(ROLE_GOOD, "no volume/entry cap", row, x); x += 19;
        put_role(ROLE_BODY, ". Total overload can ", row, x); x += 21;
        put_role(ROLE_BAD, "slow or stop movement", row, x); x += 21;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("WHERE PICKUP PUTS THINGS", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Pick Up", row, x); x += 7;
        put_role(ROLE_BODY, " prefers ", row, x); x += 9;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, "; ", row, x); x += 2;
        put_role(ROLE_UI, "Interact", row, x); x += 8;
        put_role(ROLE_BODY, " prefers ", row, x); x += 9;
        put_role(ROLE_TERM, "Harness", row, x); x += 7;
        put_role(ROLE_BODY, " for movable gear.", row, x);
        row++;
        x = col;
        put_role(ROLE_TERM, "- Quiver/Supplies/Jewelry", row, x); x += 25;
        put_role(ROLE_BODY, " stay fixed; returning arrows fill ", row, x); x += 35;
        put_role(ROLE_TERM, "Quiver", row, x); x += 6;
        put_role(ROLE_BODY, ", then ", row, x); x += 7;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_UI, "- Inventory", row, x); x += 11;
        put_role(ROLE_BODY, " offers ", row, x); x += 8;
        put_role(ROLE_GOOD, "Move to Harness", row, x); x += 15;
        put_role(ROLE_BODY, " or ", row, x); x += 4;
        put_role(ROLE_GOOD, "Store in Pack", row, x); x += 13;
        put_role(ROLE_BODY, " for suitable gear.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- If a full stack will not fit, pickup can ", row, x); x += 43;
        put_role(ROLE_GOOD, "take part", row, x); x += 9;
        put_role(ROLE_BODY, " or offer ", row, x); x += 10;
        put_role(ROLE_WARN, "replacement", row, x); x += 11;
        put_role(ROLE_BODY, ".", row, x);
        row += 2;

        help_emit_heading("USING STORED PACK GEAR", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- Reaching into the ", row, x); x += 20;
        put_role(ROLE_TERM, "Pack", row, x); x += 4;
        put_role(ROLE_BODY, " or storing into it takes ", row, x); x += 26;
        put_role(ROLE_WARN, "three player turns", row, x); x += 18;
        put_role(ROLE_BODY, ".", row, x);
        row++;
        x = col;
        put_role(ROLE_BAD, "- Input cancels and is spent", row, x); x += 28;
        put_role(ROLE_BODY, "; enemy melee or targeted ranged attacks ", row, x); x += 41;
        put_role(ROLE_BAD, "interrupt", row, x); x += 9;
        put_role(ROLE_BODY, ".", row, x);
        row++;

        help_emit_heading("BROWSERS & READY GEAR", row, col); row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Inventory", row, x); x += 9;
        put_role(ROLE_BODY, " manages carried gear; ", row, x); x += 23;
        put_role(ROLE_UI, "Equipment", row, x); x += 9;
        put_role(ROLE_BODY, " manages worn and readied gear.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Supplies", row, x); x += 8;
        put_role(ROLE_BODY, " tracks consumables; ", row, x); x += 21;
        put_role(ROLE_UI, "Jewelry Sets", row, x); x += 12;
        put_role(ROLE_BODY, " swaps saved ring and amulet setups.", row, x);
        row++;
        x = col;
        put_role(ROLE_BODY, "- ", row, x); x += 2;
        put_role(ROLE_UI, "Change Active", row, x); x += 13;
        put_role(ROLE_BODY, " selects the ", row, x); x += 13;
        put_role(ROLE_GOOD, "active weapon, shield, and arrow setup", row, x); x += 38;
        put_role(ROLE_BODY, " from ready gear.", row, x);
        break;
    }

    case 11:
    {
        /* SIL-MORE: SURVIVAL, AUTOMATIC CHECKS, SPEED, AND COLOUR */
        int x;

        row = 0; col = 1;
        if (include_header)
        {
            strnfmt(page_header, sizeof(page_header),
                lore_text(tutorial_help_text("SIL-MORE: SHINING DARKNESS - HELP [%d/%d]: SURVIVAL & CHECKS")),
                display_page, total_pages);
            put_role(ROLE_HEADER, page_header, row, col);
        }
        row += 2;

        help_emit_heading("FOOD & HUNGER", row, col); row++;
        put_role(ROLE_BODY,
            "- Food is consumed over time. Eat from carried Supplies before it runs low.",
            row++, col);
        put_role(ROLE_BODY,
            "- No hunger label means normal; the status appears only when hunger changes.",
            row++, col);
        x = col;
        put_role(ROLE_WARN, "- Hungry", row, x); x += 8;
        put_role(ROLE_BODY, " is a warning. ", row, x); x += 15;
        put_role(ROLE_BAD, "Weak", row, x); x += 4;
        put_role(ROLE_BODY, " gives -1 Strength.", row, x);
        row++;
        put_role(ROLE_BAD,
            "- Starving deals 1 damage each world update and prevents health regeneration.",
            row++, col);
        row++;

        help_emit_heading("INTERACTION CHECKS", row, col); row++;
        put_role(ROLE_BODY,
            "- Locked doors and trapped chests offer choices, not a timing minigame.",
            row++, col);
        put_role(ROLE_BODY,
            "- Each percentage is the exact chance that the automatic opposed roll succeeds.",
            row++, col);
        put_role(ROLE_BODY,
            "- Choose once; the game rolls now. Ties fail; an action spends one turn.",
            row++, col);
        put_role(ROLE_BODY,
            "- Leave is free; prompts state failure risks such as jamming or traps.",
            row++, col);
        row++;

        help_emit_heading("TEXT COLOUR CONTRACT", row, col); row++;
        x = col;
        put_role(ROLE_TERM, "Blue", row, x); x += 4;
        put_role(ROLE_BODY, " = named game term; ", row, x); x += 20;
        put_role(ROLE_GOOD, "green", row, x); x += 5;
        put_role(ROLE_BODY, " = benefit/success; ", row, x); x += 20;
        put_role(ROLE_WARN, "orange", row, x); x += 6;
        put_role(ROLE_BODY, " = warning/cost; ", row, x); x += 17;
        put_role(ROLE_BAD, "red", row, x); x += 3;
        put_role(ROLE_BODY, " = harm/danger.", row, x);
        row++;
        x = col;
        put_role(ROLE_SECTION, "- Yellow", row, x); x += 8;
        put_role(ROLE_BODY, " = headings; ", row, x); x += 13;
        put_role(ROLE_UI, "brown", row, x); x += 5;
        put_role(ROLE_BODY, " = UI labels; white = normal text and literal keys.", row, x);
        row++;
        put_role(ROLE_BODY,
            "- Map glyph and element colours identify things; text still states the meaning.",
            row++, col);
        row++;

        help_emit_heading("SPEED", row, col); row++;
        put_role(ROLE_BODY,
            "- Normal is speed 2 (100%); speed 3 is 150%, speed 4 is 200%. Lore shows both.",
            row, col);
        break;
    }
    }
}

/* Render the same tile cell format used by the combat-roll pane.  Recording
 * the tile as an attribute/character pair also preserves it in responsive help
 * layouts instead of flattening it to an ASCII placeholder. */
static int help_emit_tile(byte attr, char ch, int row, int col)
{
    bool big = use_bigtile && !graphics_are_ascii();

    if (g_help_record_ops)
    {
        char tile[2] = { ch, '\0' };
        help_doc_record_attr(attr, tile, row, col);
        if (big)
        {
            char continuation[2] = { (char)-1, '\0' };
            help_doc_record_attr(255, continuation, row, col + 1);
        }
    }
    else
    {
        Term_queue_char(col, row, attr, ch, 0, 0);
        if (big)
            Term_queue_char(col + 1, row, 255, -1, 0, 0);
    }

    return col + (big ? 2 : 1);
}

static void help_combat_example_visuals(byte* player_attr, char* player_char,
    byte* foe_attr, char* foe_char)
{
    const char* orc_soldier_guid = "b7a6509ba8b8b7e9";
    s16b foe_idx = monster_lookup_guid_text(orc_soldier_guid);

    *player_attr = TERM_L_WHITE;
    *player_char = '@';
    *foe_attr = TERM_SLATE;
    *foe_char = 'o';

    if (!r_info)
        return;

    if (graphics_are_ascii())
    {
        *player_attr = r_info[0].d_attr;
        *player_char = r_info[0].d_char;
        if (foe_idx > 0)
        {
            *foe_attr = r_info[foe_idx].d_attr;
            *foe_char = r_info[foe_idx].d_char;
        }
        return;
    }

    {
        monster_race* player_r_ptr = &r_info[0];
        if (p_ptr && p_ptr->prace > 0)
            player_r_ptr = &r_info[p_ptr->prace];
        *player_attr = player_r_ptr->x_attr;
        *player_char = player_r_ptr->x_char;
        if (p_ptr)
            *player_char += player_tile_offset();
    }

    if (foe_idx > 0)
    {
        *foe_attr = r_info[foe_idx].x_attr;
        *foe_char = r_info[foe_idx].x_char;
    }
}

#undef put_role
#undef c_put_str



/* Click targets for pointer / touch navigation in the help viewer. */
enum {
    HELP_CLICK_PREV = 1,
    HELP_CLICK_NEXT,
    HELP_CLICK_QUIT,
    HELP_CLICK_SEARCH,
    HELP_CLICK_NUMBER
};

#define HELP_NAV_MAX_ENTRIES 5

typedef struct help_nav_entry {
    char text[96];
    int choice;
    int row;
} help_nav_entry;

typedef struct help_nav_layout {
    help_nav_entry entries[HELP_NAV_MAX_ENTRIES];
    char rows[HELP_NAV_MAX_ENTRIES][512];
    int entry_count;
    int row_count;
} help_nav_layout;

static void help_nav_add(help_nav_layout* nav, int choice, cptr key, cptr label,
    int width)
{
    help_nav_entry* entry = &nav->entries[nav->entry_count++];
    /* Mobile text hit regions extend two cells beyond each end. */
#ifdef SIL_MOBILE
    const char* gap = "    ";
#else
    const char* gap = "  ";
#endif
    char* row = nav->rows[nav->row_count - 1];
    int len;

    entry->choice = choice;
    if (key)
        strnfmt(entry->text, sizeof(entry->text), "[%s] %s", key, label);
    if (!key || help_label_width(entry->text) > width)
        SDL_strlcpy(entry->text, label, sizeof(entry->text));

    len = help_label_width(entry->text);
    if (len > width)
    {
        entry->text[utf8_safe_prefix_len(entry->text, width)] = '\0';
        len = help_label_width(entry->text);
    }
    if (*row && help_label_width(row) + (int)strlen(gap) + len > width)
        row = nav->rows[nav->row_count++];
    if (*row)
        SDL_strlcat(row, gap, sizeof(nav->rows[0]));
    SDL_strlcat(row, entry->text, sizeof(nav->rows[0]));
    entry->row = nav->row_count - 1;
}

static void help_build_navigation(help_nav_layout* nav, int width)
{
    bool touch = sdl_touch_only_device_active();
    bool controller = !touch && help_controller_available()
        && steamdeck_controls_active();
    bool english = streq(tutorial_language(), "en");
    bool keyboard = !touch && !controller && help_keyboard_available();
    cptr prev_key = NULL, next_key = NULL, search_key = NULL, quit_key = NULL;
    char back[32], forward[32], info[32], close[32];

    memset(nav, 0, sizeof(*nav));
    nav->row_count = 1;
    if (controller)
    {
        help_prompt_label(steamdeck_prev_page_key(), "L1", back, sizeof(back));
        help_prompt_label(steamdeck_next_page_key(), "R1", forward, sizeof(forward));
        help_prompt_label(steamdeck_info_key(), "View", info, sizeof(info));
        help_prompt_label(steamdeck_back_key(), "B", close, sizeof(close));
        prev_key = back;
        next_key = forward;
        search_key = info;
        quit_key = close;
    }
    else if (!touch && (keyboard || !english))
    {
        prev_key = "←";
        next_key = "→";
        search_key = "/";
        quit_key = english ? "Q/Esc" : "Esc";
    }

    help_nav_add(nav, HELP_CLICK_PREV, prev_key, tutorial_help_text("Prev"), width);
    help_nav_add(nav, HELP_CLICK_NEXT, next_key, tutorial_help_text("Next"), width);
    help_nav_add(nav, HELP_CLICK_SEARCH, search_key, tutorial_help_text("Search"), width);
    help_nav_add(nav, HELP_CLICK_QUIT, quit_key, tutorial_help_text("Quit"), width);
    if (english && keyboard)
        help_nav_add(nav, HELP_CLICK_NUMBER, "X", "Number", width);
}

static void help_draw_navigation(const help_nav_layout* nav, int first_row)
{
    for (int row = 0; row < nav->row_count; row++)
    {
#ifdef USE_SDL
        if (g_help_grid && sdl_menu_grid_text_add(1, first_row + row,
                TERM_WHITE, nav->rows[row]))
            continue;
#endif
        c_put_str(TERM_WHITE, nav->rows[row], first_row + row, 1);
    }
    for (int entry = 0; entry < nav->entry_count; entry++)
    {
        const help_nav_entry* button = &nav->entries[entry];
        ui_menu_click_add_text_token(button->choice, 1,
            first_row + button->row, nav->rows[button->row], button->text);
    }
}

typedef enum help_menu_action {
    HELP_MENU_NONE = 0,
    HELP_MENU_TOUCH_TUTORIAL,
    HELP_MENU_MOUSE_TUTORIAL,
    HELP_MENU_WHEEL_TUTORIAL,
    HELP_MENU_ZONES_TUTORIAL,
    HELP_MENU_PAGES,
} help_menu_action;

typedef struct help_menu_entry {
    help_menu_action action;
    char key;
    cptr label;
    cptr description;
} help_menu_entry;

static bool help_menu_action_available(help_menu_action action)
{
    bool touch = sdl_touch_tutorial_device_available();
    bool mouse = SDL_HasMouse();
    bool controller = SDL_HasGamepad();

    switch (action)
    {
    case HELP_MENU_TOUCH_TUTORIAL:
        return touch;
    case HELP_MENU_MOUSE_TUTORIAL:
        return mouse;
    case HELP_MENU_WHEEL_TUTORIAL:
        return touch || mouse || controller;
    case HELP_MENU_ZONES_TUTORIAL:
        return touch || mouse;
    case HELP_MENU_PAGES:
        return true;
    default:
        return false;
    }
}

static int help_menu_collect_entries(help_menu_entry* entries, int max_entries)
{
    int count = 0;

#define ADD_HELP_MENU_ENTRY(ACTION, KEY, LABEL, DESCRIPTION)                  \
    do {                                                                       \
        if (help_menu_action_available((ACTION)) && count < max_entries) {    \
            entries[count].action = (ACTION);                                \
            entries[count].key = (KEY);                                      \
            entries[count].label = tutorial_help_text(LABEL);                                  \
            entries[count].description = tutorial_help_text(DESCRIPTION);                      \
            count++;                                                          \
        }                                                                      \
    } while (0)

    ADD_HELP_MENU_ENTRY(HELP_MENU_TOUCH_TUTORIAL, 't',
        "Touch Controls Tutorial",
        "Replay the touch-screen controls and layout tutorial for this device.");
    ADD_HELP_MENU_ENTRY(HELP_MENU_MOUSE_TUTORIAL, 'm',
        "Mouse Controls Tutorial",
        "Replay the mouse controls and main-screen zones tutorial.");
    ADD_HELP_MENU_ENTRY(HELP_MENU_WHEEL_TUTORIAL, 'w',
        "Character Wheel Tutorial",
        "Replay the player action-wheel tutorial using this device's controls.");
    ADD_HELP_MENU_ENTRY(HELP_MENU_ZONES_TUTORIAL, 'z',
        "Screen Zones Tutorial",
        "Show the tappable or clickable regions on the current main screen.");
    /* Keep the reference document last: this is the final destination after
     * the device-specific tutorial replays. */
    ADD_HELP_MENU_ENTRY(HELP_MENU_PAGES, 'h', "Gameplay Reference",
        "Search character development, exploration, combat, survival, storage, songs, objectives, and current controls.");

#undef ADD_HELP_MENU_ENTRY

    return count;
}

#define HELP_SEARCH_MAX_RESULTS HELP_DOC_DISPLAY_MAX_ROWS
#define HELP_SEARCH_LABEL_SIZE 256
#define HELP_SEARCH_RESULTS_PER_PAGE 100
#define HELP_SEARCH_PREVIOUS_PAGE 5001
#define HELP_SEARCH_NEXT_PAGE 5002

typedef struct {
    int page;
    char label[HELP_SEARCH_LABEL_SIZE];
} help_search_result;

static help_search_result g_help_search_results[HELP_SEARCH_MAX_RESULTS];

static void help_search_trim_text(char* text)
{
    char* start;
    size_t len;

    if (!text || !text[0])
        return;

    start = text;
    while (*start && isspace((unsigned char)*start))
        start++;
    if (start != text)
        memmove(text, start, strlen(start) + 1);

    len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1]))
        text[--len] = '\0';
}

static bool help_search_document_row_text(int source_y, char* buf,
    size_t buflen)
{
    help_row_cell_t cells[HELP_DOC_MAX_COLS];
    int first_used = 0;
    int last_used = -1;
    size_t cursor = 0;
    bool has_content = false;

    if (!buf || buflen < 1)
        return false;

    help_build_compact_source_row(source_y, cells, &first_used, &last_used,
        &has_content, NULL);
    if (!has_content)
    {
        buf[0] = '\0';
        return false;
    }

    for (int x = first_used; x <= last_used && cursor + 1 < buflen; x++)
        buf[cursor++] = cells[x].used ? cells[x].ch : ' ';
    buf[cursor] = '\0';
    help_search_trim_text(buf);
    return buf[0] != '\0';
}

static bool help_search_display_row_text(int row, char* buf, size_t buflen)
{
    const help_display_row_t* display_row;
    char cells[HELP_DOC_MAX_COLS];
    int first_used = HELP_DOC_MAX_COLS;
    int last_used = -1;
    size_t cursor = 0;

    if (!buf || buflen < 1 || row < 0 || row >= g_help_display_rows_n)
        return false;

    display_row = &g_help_display_rows[row];
    if (!display_row->has_content)
    {
        buf[0] = '\0';
        return false;
    }

    memset(cells, ' ', sizeof(cells));
    for (int n = 0; n < display_row->span_count; n++)
    {
        const help_display_span_t* span =
            &g_help_display_spans[display_row->span_start + n];

        if (!span->text)
            continue;
        for (int i = 0; span->text[i]; i++)
        {
            int x = span->x + i;

            if (x < 0 || x >= HELP_DOC_MAX_COLS)
                continue;
            cells[x] = span->text[i];
            if (x < first_used)
                first_used = x;
            if (x > last_used)
                last_used = x;
        }
    }

    if (last_used < first_used)
    {
        buf[0] = '\0';
        return false;
    }
    for (int x = first_used; x <= last_used && cursor + 1 < buflen; x++)
        buf[cursor++] = cells[x];
    buf[cursor] = '\0';
    help_search_trim_text(buf);
    return buf[0] != '\0';
}

static int help_search_page_for_position(int position, const int* page_starts,
    const int* page_ends, int total_pages)
{
    for (int page = 0; page < total_pages; page++)
    {
        if (position >= page_starts[page] && position <= page_ends[page])
            return page + 1;
    }
    return 0;
}

static void help_search_add_result(int page, cptr line,
    int* stored_count, int* total_count)
{
    help_search_result* result;

    if (page < 1)
        return;

    (*total_count)++;
    if (*stored_count >= HELP_SEARCH_MAX_RESULTS)
        return;

    result = &g_help_search_results[*stored_count];
    result->page = page;
    strnfmt(result->label, sizeof(result->label), tutorial_help_text("Page %d | %s"), page,
        line);
    result->label[utf8_safe_prefix_len(result->label,
        (int)strlen(result->label))] = '\0';
    (*stored_count)++;
}

static int help_search_collect_legacy(cptr query, const int* source_pages,
    int source_page_count, int* total_count)
{
    int stored_count = 0;
    char line[HELP_DOC_MAX_COLS + 1];

    *total_count = 0;
    for (int page = 0; page < source_page_count; page++)
    {
        g_help_doc_ops_n = 0;
        g_help_doc_string_pool_used = 0;
        g_help_record_ops = true;
        g_help_record_base_y = 0;
        g_help_record_page_min_y = INT_MAX;
        g_help_record_page_max_y = INT_MIN;
        show_help_screen_legacy(source_pages[page], page + 1,
            source_page_count, false);
        g_help_record_ops = false;

        if (g_help_record_page_max_y == INT_MIN)
            continue;
        for (int row = 0; row <= g_help_record_page_max_y; row++)
        {
            if (help_search_document_row_text(row, line, sizeof(line))
                && SDL_strcasestr(line, query))
            {
                help_search_add_result(page + 1, line, &stored_count,
                    total_count);
            }
        }
    }
    return stored_count;
}

static int help_search_collect_compact(cptr query, const int* page_starts,
    const int* page_ends, int total_pages, int* total_count)
{
    int stored_count = 0;
    int source_row = -1;
    char source[HELP_TRANSLATED_ROW_BYTES + 1];

    *total_count = 0;
    for (int row = 0; row < g_help_display_rows_n; row++)
    {
        const help_display_row_t* display = &g_help_display_rows[row];
        if (!display->has_content)
            continue;

        if (source_row != display->source_row)
        {
            help_row_cell_t cells[HELP_TRANSLATED_ROW_BYTES];
            source_row = display->source_row;
            int len = help_build_localized_source_row(source_row, cells,
                NULL, NULL);
            for (int i = 0; i < len; i++)
                source[i] = cells[i].ch;
            source[len] = '\0';
        }

        cptr tail = source + display->source_offset;
        cptr match = SDL_strcasestr(tail, query);
        if (!match)
            continue;

        /* One result per display row, on the page where the match starts.
         * Its end may be on a continuation row or on the next page. */
        const help_display_row_t* next = display + 1;
        if (row + 1 < g_help_display_rows_n && next->has_content
            && next->source_row == source_row
            && match - source >= next->source_offset)
        {
            continue;
        }

        char preview[HELP_DOC_MAX_COLS + 1];
        cptr label = tail;
        if (help_search_display_row_text(row, preview, sizeof(preview))
            && SDL_strcasestr(preview, query))
        {
            label = preview;
        }
        int page = help_search_page_for_position(row, page_starts, page_ends,
            total_pages);
        help_search_add_result(page, label, &stored_count, total_count);
    }
    return stored_count;
}

static int help_search_collect_dynamic(cptr query, bool compact, int doc_hgt,
    const int* page_starts, const int* page_ends, int total_pages,
    int* total_count)
{
    int stored_count = 0;
    char line[HELP_DOC_MAX_COLS + 1];

    if (compact)
        return help_search_collect_compact(query, page_starts, page_ends,
            total_pages, total_count);

    *total_count = 0;
    for (int row = 0; row < doc_hgt; row++)
    {
        int page = help_search_page_for_position(row, page_starts, page_ends,
            total_pages);
        if (help_search_document_row_text(row, line, sizeof(line))
            && SDL_strcasestr(line, query))
        {
            help_search_add_result(page, line, &stored_count,
                total_count);
        }
    }
    return stored_count;
}

static int help_search_choose_result(cptr query, int stored_count,
    int total_count)
{
    ui_question_option options[HELP_SEARCH_RESULTS_PER_PAGE];
    ui_question_button buttons[2];
    char title[128];
    char desc[512];
    int result_page = 0;

    if (stored_count <= 0)
        return 0;

    while (result_page * HELP_SEARCH_RESULTS_PER_PAGE < stored_count)
    {
        int start = result_page * HELP_SEARCH_RESULTS_PER_PAGE;
        int shown_count = MIN(HELP_SEARCH_RESULTS_PER_PAGE,
            stored_count - start);
        int end = start + shown_count;
        int choice;

        strnfmt(title, sizeof(title), tutorial_help_text("Search results: %s"), query);
        if (streq(tutorial_language(), "en"))
            strnfmt(desc, sizeof(desc), "%d match%s. Showing %d-%d; choose one to open its page.",
                total_count, total_count == 1 ? "" : "es", start + 1, end);
        else
            strnfmt(desc, sizeof(desc), tutorial_help_text("Results: %d. Showing %d-%d."),
                total_count, start + 1, end);

        for (int i = 0; i < shown_count; i++)
        {
            options[i] = (ui_question_option){
                0, g_help_search_results[start + i].label,
                TERM_L_WHITE, false
            };
        }
        buttons[0] = (ui_question_button){
            HELP_SEARCH_PREVIOUS_PAGE, 'p', tutorial_help_text("Previous results"), TERM_L_BLUE,
            result_page == 0
        };
        buttons[1] = (ui_question_button){
            HELP_SEARCH_NEXT_PAGE, 'n', tutorial_help_text("Next results"), TERM_L_BLUE,
            end >= stored_count
        };

        choice = ui_question_ask_overlay_buttons(title, desc, options,
            shown_count, buttons, (int)N_ELEMENTS(buttons),
            UI_QUESTION_GLOBAL, UI_QUESTION_GLOBAL, 0);
        if (choice == HELP_SEARCH_PREVIOUS_PAGE)
        {
            result_page--;
            continue;
        }
        if (choice == HELP_SEARCH_NEXT_PAGE)
        {
            result_page++;
            continue;
        }
        if (choice < 0 || choice >= shown_count)
            return 0;
        return g_help_search_results[start + choice].page;
    }
    return 0;
}

void do_cmd_help_menu(void)
{
    help_menu_action chosen = HELP_MENU_NONE;
    int selected = 0;
    bool done = false;

    screen_save();
    screen_push_supporting_panes_hidden();
    screen_push_touch_pane_hidden();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_HELP);
    if (p_ptr && p_ptr->playing)
        sdl_music_play_menu_theme();
    Term_clear();

    while (!done)
    {
        help_menu_entry entries[5];
        int count = help_menu_collect_entries(entries,
            (int)N_ELEMENTS(entries));
        int clicked_choice = -1;
        int click_action = UI_MENU_CLICK_PRIMARY;
        int ch;
        bool menu_letters = sdl_menu_letters_enabled();

        if (count <= 0)
            break;
        if (selected < 0)
            selected = 0;
        if (selected >= count)
            selected = count - 1;

        ui_menu_click_begin();
        ui_menu_click_set_hover_enabled(true);
        ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
        ui_menu_click_set_touch_exit_button(true);
        sdl_character_sheet_screen_begin_select(selected, tutorial_help_text("Tutorials & Help"));
        sdl_character_sheet_screen_set_select_menu_style(true);

        for (int entry = 0; entry < count; entry++)
        {
            char label[256];

            if (menu_letters)
                strnfmt(label, sizeof(label), "%c) %s", entries[entry].key,
                    entries[entry].label);
            else
                SDL_strlcpy(label, entries[entry].label, sizeof(label));
            sdl_character_sheet_screen_add_select_row(entry, label,
                entry == selected ? TERM_L_BLUE : TERM_WHITE, "");
        }
        sdl_character_sheet_screen_set_select_description(
            entries[selected].description);
        sdl_character_sheet_screen_commit_select(selected);

        hide_cursor = true;
        ch = inkey();
        hide_cursor = false;

        if (ui_menu_click_take_action(&clicked_choice, &click_action))
        {
            if (click_action == UI_MENU_CLICK_HOVER)
            {
                if (clicked_choice >= 0 && clicked_choice < count)
                    selected = clicked_choice;
                continue;
            }
            if (clicked_choice >= 0 && clicked_choice < count)
            {
                selected = clicked_choice;
                ch = '\r';
            }
            else if (clicked_choice == -1)
                ch = ESCAPE;
            else if (clicked_choice == -2)
                ch = '\r';
        }
        else if (ch == UI_MENU_CLICK_WAKE_KEY)
            continue;

        ch = steamdeck_menu_key(ch, '8', '2');
        if (ch == ESCAPE || ch == '4')
            done = true;
        else if (ch == '8')
            selected = (selected + count - 1) % count;
        else if (ch == '2')
            selected = (selected + 1) % count;
        else
        {
            if (menu_letters)
            {
                for (int entry = 0; entry < count; entry++)
                {
                    if (tolower((unsigned char)ch) == entries[entry].key)
                    {
                        selected = entry;
                        ch = '\r';
                        break;
                    }
                }
            }
            if (ch == '\r' || ch == '\n' || ch == ' ' || ch == '6')
            {
                chosen = entries[selected].action;
                if (help_menu_action_available(chosen))
                    done = true;
                else
                    chosen = HELP_MENU_NONE;
            }
        }
    }

    ui_menu_click_clear();
    ui_scroll_area_clear();
    sdl_character_sheet_screen_hide();
    sdl_pop_terminal_menu_scale();
    screen_pop_touch_pane_hidden();
    screen_pop_supporting_panes_hidden();
    screen_load();
    if (p_ptr && p_ptr->playing)
        sdl_music_stop_main();
    if (p_ptr)
        handle_stuff();

    switch (chosen)
    {
    case HELP_MENU_TOUCH_TUTORIAL:
        sdl_touch_show_tutorial();
        break;
    case HELP_MENU_MOUSE_TUTORIAL:
        sdl_mouse_show_tutorial();
        break;
    case HELP_MENU_WHEEL_TUTORIAL:
        /* The wheel needs the outer gameplay command wait restored before it
         * can open, so use the existing deferred replay path. */
        sdl_character_wheel_request_tutorial_from_settings();
        break;
    case HELP_MENU_ZONES_TUTORIAL:
        sdl_zones_show_tutorial();
        break;
    case HELP_MENU_PAGES:
        do_cmd_help();
        break;
    default:
        break;
    }
}

/*
 * Peruse the On-Line-Help
 */
void do_cmd_help(void)
{
    tutorial_game_menu("help", "Read the gameplay reference and your current control bindings. Help and descriptions do not spend game time.");
    int i = 1;
    int ch; /* int (not char) so EOF and negative key bindings compare correctly */
    bool row_has_content[HELP_DOC_MAX_ROWS];
    bool row_has_heading[HELP_DOC_MAX_ROWS];
    int page_starts[HELP_DOC_MAX_PAGES];
    int page_ends[HELP_DOC_MAX_PAGES];
    int doc_hgt = 0;

    /* Clear any active banner before opening help */
    (void)dismiss_active_narrative_banner();

    /* Save screen */
    screen_save();
    screen_push_supporting_panes_hidden();
    sdl_push_terminal_menu_scale_for(SDL_MENU_FONT_HELP);
    if (p_ptr && p_ptr->playing)
        sdl_music_play_menu_theme();

    /* Interact until done */
    while (1)
    {
        int source_pages[HELP_SOURCE_PAGE_COUNT];
        int source_page_count;
        int wid, hgt;
        int layout_hgt;
        help_nav_layout nav;
        int nav_row;
        int page_hgt;
        int total_pages;
        int compact_doc_hgt = 0;
        bool compact_dynamic = false;
        bool legacy;

        /* Get current terminal size before deciding layout */
        Term_get_size(&wid, &hgt);
        source_page_count = help_collect_source_pages(source_pages);
#ifdef USE_SDL
        bool use_grid = language_has_full_translation(tutorial_language());
        if (use_grid || g_help_grid) g_help_grid = sdl_menu_grid_text_reset(use_grid);
#endif
        help_build_navigation(&nav, MAX(1, wid - 1));
        layout_hgt = hgt - sdl_touch_menu_button_reserved_rows();
        layout_hgt = MAX(layout_hgt, MIN(hgt, nav.row_count + 3));
        if (layout_hgt < 1)
            layout_hgt = 1;
        nav_row = layout_hgt - nav.row_count;
        page_hgt = nav_row + 1;
        legacy = help_use_legacy_layout(wid, page_hgt);
        /* Source rows exceed 80 columns too.  Wrap before paginating at every
         * width so the ends of formulas and controller descriptions survive. */
        compact_dynamic = !legacy;

        if (legacy)
        {
            total_pages = source_page_count;
        }
        else
        {
            /* Rebuild each time so controller bindings / options are current */
            help_build_document_ops(&doc_hgt, row_has_content, row_has_heading);
            if (compact_dynamic)
            {
                compact_doc_hgt = help_build_compact_display_rows(wid, doc_hgt);
                total_pages = help_dynamic_build_display_pages(
                    page_hgt,
                    compact_doc_hgt,
                    page_starts,
                    page_ends);
            }
            else
            {
                total_pages = help_dynamic_build_document_pages(
                    page_hgt,
                    doc_hgt,
                    row_has_content,
                    row_has_heading,
                    page_starts,
                    page_ends);
            }
        }

        if (total_pages < 1)
            total_pages = 1;

        if (i < 1)
            i = 1;
        if (i > total_pages)
            i = total_pages;

        /* Clear screen */
        Term_clear();

        if (legacy)
        {
            show_help_screen_legacy(source_pages[i - 1], i, total_pages, true);
        }
        else if (compact_dynamic)
        {
            int start_row = page_starts[i - 1];
            int end_row = page_ends[i - 1];
            show_help_screen_compact_document(i, total_pages, page_hgt,
                start_row, end_row);
        }
        else
        {
            int start_y = page_starts[i - 1];
            int end_y = page_ends[i - 1];
            show_help_screen_dynamic_document(i, total_pages, page_hgt,
                start_y, end_y);
        }

        /* Footer controls and page-turn regions share the same row boundary. */
        {
            int mid_col = wid / 2;

            ui_menu_click_begin();
            ui_menu_click_set_touch_category(SDL_TOUCH_MENU_CATEGORY_OTHER);
            ui_menu_click_set_touch_exit_button(true);
            help_draw_navigation(&nav, nav_row);

            if (mid_col < 1)
                mid_col = 1;
            ui_scroll_area_begin_cols(0, mid_col - 1, 2, nav_row - 1,
                SDL_TOUCH_MENU_CATEGORY_OTHER);
            ui_scroll_area_set_keys('4', '6', '4', '6');
            ui_scroll_area_set_tap_key('4');
            ui_scroll_area_set_page_mode(true);
            ui_scroll_area_add_cols(mid_col, wid - 1, 2, nav_row - 1,
                SDL_TOUCH_MENU_CATEGORY_OTHER);
            ui_scroll_area_set_keys('4', '6', '4', '6');
            ui_scroll_area_set_tap_key('6');
            ui_scroll_area_set_page_mode(true);
        }

#ifdef USE_SDL
        /* Polling for touch events may present the grid text immediately.
         * Commit the cleared terminal first, including on a page made up
         * entirely of translated grid runs. */
        if (g_help_grid) Term_fresh();
#endif
        ch = inkey();

        /* Resolve a mouse / touch click into a navigation command. */
        {
            int choice = 0;
            int action = UI_MENU_CLICK_PRIMARY;

            if (ui_menu_click_take_action(&choice, &action)) {
                ui_menu_click_clear();
                if (action != UI_MENU_CLICK_HOVER) {
                    switch (choice) {
                    case HELP_CLICK_PREV: ch = '4'; break;
                    case HELP_CLICK_NEXT: ch = '6'; break;
                    case HELP_CLICK_QUIT: ch = ESCAPE; break;
                    case HELP_CLICK_SEARCH: ch = '/'; break;
                    case HELP_CLICK_NUMBER: ch = 'x'; break;
                    default: break;
                    }
                }
            } else {
                ui_menu_click_clear();
            }
        }
        ui_scroll_area_clear();

        /* Bare wake (hover or non-actionable click): redraw without paging. */
        if (ch == UI_MENU_CLICK_WAKE_KEY) {
            message_flush();
            continue;
        }

        ch = steamdeck_menu_key(ch, '4', '6');

        /* Quit commands */
        if ((ch == 'q') || (ch == 'Q') || (ch == ESCAPE))
        {
            break;
        }
        /* Previous page */
        else if ((ch == '8') || (ch == '-') || (ch == '4'))
        {
            i--;
            if (i < 1)
                i = 1;
        }
        /* Next page */
        else if ((ch == '2') || (ch == '6') || (ch == ' ') || (ch == '\r') || (ch == '\n'))
        {
            i++;
        }
        /* Direct page navigation with 'x' prefix */
        else if (ch == 'x' || ch == 'X')
        {
            char prompt[192];
            char tmp[8];
            strnfmt(prompt, sizeof(prompt), tutorial_help_text("Go to page (1-%d)"), total_pages);
            SDL_strlcpy(tmp, "1", sizeof(tmp));
            if (get_string_panel(prompt, tmp, sizeof(tmp)))
            {
                int target = atoi(tmp);
                if ((target >= 1) && (target <= total_pages))
                    i = target;
            }
        }
        /* Search the reference and let the player choose a result. */
        else if (ch == '/' || (steamdeck_controls_active()
                && ch == steamdeck_info_key()))
        {
            char query[80];
            int stored_count = 0;
            int total_count = 0;
            int target = 0;

            query[0] = '\0';
            if (get_string_panel(tutorial_help_text("Search Gameplay Reference"), query,
                    sizeof(query)))
            {
                help_search_trim_text(query);
                if (query[0])
                {
                    if (legacy)
                    {
                        stored_count = help_search_collect_legacy(query,
                            source_pages, source_page_count, &total_count);
                    }
                    else
                    {
                        stored_count = help_search_collect_dynamic(query,
                            compact_dynamic, doc_hgt, page_starts, page_ends,
                            total_pages, &total_count);
                    }

                    if (stored_count > 0)
                    {
                        target = help_search_choose_result(query, stored_count,
                            total_count);
                    }
                    else
                    {
                        bell("No reference text matches that search.");
                    }

                    if (target > 0)
                        i = target;
                }
            }
        }
        /* Default: next page */
        else
        {
            i++;
        }

        /* Done */
        if (i > total_pages)
            break;

        /* Flush messages */
        message_flush();
    }

    /* Load screen */
#ifdef USE_SDL
    if (g_help_grid) g_help_grid = sdl_menu_grid_text_reset(false);
#endif
    sdl_pop_terminal_menu_scale();
    screen_pop_supporting_panes_hidden();
    screen_load();
    if (p_ptr && p_ptr->playing)
        sdl_music_stop_main();
}

/*
 * Process the player name and extract a clean "base name".
 *
 * If "sf" is true, then we initialize "savefile" based on player name.
 *
 * Some platforms (Windows) leave the "savefile" empty when a new 
 * character is created, and then when the character is done being 
 * created, they call this function to choose a new savefile name.
 */
