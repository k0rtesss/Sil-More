#ifndef INCLUDED_UI_QUESTION_H
#define INCLUDED_UI_QUESTION_H

#include "h-basic.h"

/*
 * A selectable answer in a question overlay.  `key` is the direct keyboard
 * shortcut (0 for none); `label` is the row text; `attr` its TERM_* colour.
 * A disabled row with key 0 is informational: it keeps its colour and is
 * skipped by keyboard, mouse, touch, and controller selection.
 */
typedef struct ui_question_option {
    char key;
    cptr label;
    byte attr;
    bool disabled;
} ui_question_option;

typedef struct ui_question_button {
    int choice;
    char key;
    cptr label;
    byte attr;
    bool disabled;
} ui_question_button;

/*
 * Ask a question through the SDL question overlay (never the top message
 * row).  Local questions pass the map grid they are about in
 * anchor_y/anchor_x so the panel spawns next to the object; pass
 * UI_QUESTION_GLOBAL for both to centre it on the map instead.
 *
 * Blocks in an inkey loop: arrows scroll the highlighted answer,
 * Enter/Space/click/tap confirm, explicit letter/number shortcuts pick
 * directly, Escape cancels.  Disabled choices are drawn in grey, skipped by
 * arrow navigation,
 * and cannot be confirmed by any input method.  Returns the chosen option
 * index, or -1 on cancel.
 */
#define UI_QUESTION_GLOBAL (-1)

/* Shared chest/door introduction, empty after its first use. */
cptr ui_question_interaction_help_once(void);

int ui_question_ask(cptr title, cptr desc, const ui_question_option* options,
    int count, int anchor_y, int anchor_x, int default_index);

/* As above, with an optional reason per row logged when a disabled choice is
 * attempted. NULL or empty reasons retain the ordinary unavailable message. */
int ui_question_ask_with_reasons(cptr title, cptr desc,
    const ui_question_option* options, const cptr disabled_reasons[],
    int count, int anchor_y, int anchor_x, int default_index);

/* As above, with an optional inventory-style object icon for each row. */
struct object_type;
int ui_question_ask_objects(cptr title, cptr desc,
    const ui_question_option* options,
    const struct object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int default_index);

/* As above, but exposes desc from an info control instead of taking permanent
 * space above the choices.  The control toggles the explanation above the
 * same choices on mouse, touch, and keyboard. */
int ui_question_ask_objects_with_help(cptr title, cptr desc,
    const ui_question_option* options,
    const struct object_type* const object_icons[], int count, int anchor_y,
    int anchor_x, int default_index);

/*
 * Same modal overlay, but preserves whatever screen/menu is already painted
 * behind it.  Use this for in-menu value pickers; ui_question_ask() still
 * repaints the map first for dungeon-local questions.
 */
int ui_question_ask_overlay(cptr title, cptr desc,
    const ui_question_option* options, int count, int anchor_y, int anchor_x,
    int default_index);

/* Centered overlay for the tutorial archive and settings. */
int ui_question_ask_tutorial(cptr title, cptr desc,
    const ui_question_option* options, int count, int default_index);

/* Interface locale chooser with already-localized chrome and native names. */
int ui_question_ask_language(cptr title, cptr desc,
    const ui_question_option* options, int count, int default_index);

/* Keep the reading position while a choice on the same page changes. */
typedef struct ui_question_page {
    int footer_count;
    int scroll;
} ui_question_page;

/* Already localized. Draw the final footer_count options as buttons but
 * keep them in the same keyboard/controller focus order as the rows. */
int ui_question_ask_page(cptr title, cptr desc,
    const ui_question_option* options, int count, ui_question_page* page,
    int default_index, bool language_picker);

int ui_question_ask_overlay_buttons(cptr title, cptr desc,
    const ui_question_option* options, int count,
    const ui_question_button* buttons, int button_count, int anchor_y,
    int anchor_x, int default_index);

#endif /* INCLUDED_UI_QUESTION_H */
