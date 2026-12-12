#ifndef INCLUDED_UI_LANGUAGE_H
#define INCLUDED_UI_LANGUAGE_H

#include "h-basic.h"

/* The interface uses the same supported locales as tutorials and help, with
 * its own preference. Unsupported codes select English. */
const char *ui_language(void);
const char *ui_preferred_language(void);
void ui_set_language(const char *code);
void ui_preview_language(const char *code);
void ui_language_cleanup(void);

/* "ui" follows the interface. An explicit selection, including English,
 * stays independent. Only pass definitions from the b_info template pool. */
struct ability_type;
const char *ability_language(void);
const char *ability_preferred_language(void);
void ability_set_language(const char *code);
/* Live effect templates use the same validated format strings as the UI. */
const char *ability_text(const char *english);
const char *ability_display_name(const struct ability_type *ability);
void ability_format_bane(char *out, size_t size, const struct ability_type *ability,
    const char *target);
const char *ability_display_effect(const struct ability_type *ability);
const char *ability_display_lore(const struct ability_type *ability);
const char *ability_broken_oath_text(const struct ability_type *ability,
    int oath_id, bool dead);

/* Monster names and authored descriptions have their own language. Learned
 * traits, labels and message templates still use the interface language. */
const char *monster_language(void);
void monster_set_language(const char *code);
const char *monster_display_name(int r_idx);
const char *monster_translated_description(int r_idx, bool minimum);

/* Item names and authored lore are plain text. A missing catalogue key
 * returns NULL so callers can use the original template or generated name. */
const char *item_language(void);
void item_set_language(const char *code);
const char *item_translation(const char *key, bool description);
const char *item_entry(const char *prefix, int id, bool description);
const char *item_text(const char *english);

/* Use the English label or format string as the key. Translate the template
 * before formatting so names, bindings, and other arguments stay intact.
 * Translated strings remain valid until ui_language_cleanup(). */
const char *ui_text(const char *english);

/* Only gameplay message templates participate in automatic log translation. */
const char *ui_message_text(const char *english);

#endif
