#ifndef INCLUDED_UI_LANGUAGE_H
#define INCLUDED_UI_LANGUAGE_H

#include "h-basic.h"
#include <stdarg.h>

/* The interface uses the same supported locales as tutorials and help, with
 * its own preference. Unsupported codes select English. */
const char *ui_language(void);
bool language_is_cyrillic(const char *code);
bool language_is_east_slavic(const char *code);
bool language_is_west_slavic(const char *code);
/* Catalogues with indexed Nordic articles and inflected item names. */
bool language_uses_nordic_articles(const char *code);
bool language_is_cjk(const char *code);
bool ui_uses_ideographic_punctuation(void);
const char *ui_sentence_end(void);
const char *ui_label_separator(void);
const char *ui_compass_label(int dir);
/* UI only. Saved journals retain their canonical comma-separated digits. */
void ui_grouped_number(char *out, size_t size, int value);
bool language_has_full_translation(const char *code);
bool language_count_needs_de(const char *code, int count);
/* Index into a three-form noun, in the order one, few, many. */
int language_count_form(const char *code, int count);
const char *ui_preferred_language(void);
void ui_set_language(const char *code);
void ui_preview_language(const char *code);
void ui_language_cleanup(void);

/* Message templates and their grammatical fragments follow the interface
 * by default. Names keep their own independently selected languages. */
const char *log_language(void);
const char *log_preferred_language(void);
void log_set_language(const char *code);
const char *log_text(const char *english);
/* Format a translated log template, keeping the original arguments intact. */
size_t log_vformat(char *out, size_t size, const char *fmt, va_list args);
size_t log_format(char *out, size_t size, const char *fmt, ...);
const char *log_count_text(int count, const char *one, const char *plural);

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
 * traits and labels use the interface language. */
const char *monster_language(void);
void monster_set_language(const char *code);
const char *monster_display_name(int r_idx);
bool romanian_monster_feminine(int r_idx);
const char *monster_ui_object_name(int r_idx);
const char *monster_ui_case_name(int r_idx, int case_flags);
const char *monster_log_name(int r_idx, bool indefinite, int case_flags);
const char *monster_translated_description(int r_idx, bool minimum);

/* Character serials identify the original template even when the displayed
 * name changes. A translated title includes the name in local word order. */
const char *character_language(void);
void character_set_language(const char *code);
const char *character_display_name(int id, const char *saved_name);
/* True when the localized owner goes before the noun. Custom names stay suffixes. */
bool character_forged_name(char *out, size_t size, const char *stored);
bool character_forged_name_for(char *out, size_t size, const char *stored,
    int id, const char *saved_name);
void character_format_title(char *out, size_t size, int id, const char *saved_name);
const char *character_display_welcome(int id);
const char *character_display_description(int id);
const char *character_display_history(void);

/* Item names and authored lore are plain text. A missing catalogue key
 * returns NULL so callers can use the original template or generated name. */
const char *item_language(void);
void item_set_language(const char *code);
const char *item_translation(const char *key, bool description);
const char *item_entry(const char *prefix, int id, bool description);
void item_lowercase_initial(char *name, size_t size);
void item_sentence_case(char *name, size_t size, const char *language);
bool item_inflect(char *name, size_t size, const char *language, const char *form);
/* Keep mixed item names intact in Hungarian action questions. */
void hungarian_item_question_name(char *name, size_t size, cptr form);
const char *item_noun_gender(const char *name);
const char *item_text(const char *english);
/* Diagnosis and reward messages list the names the player sees in supplies.
 * Pass NULL when the disease-specific herb has not been learned. */
void disease_remedy_list(char *out, size_t size, const char *specific,
    const char *conjunction);

/* Use the English label or format string as the key. Translate the template
 * before formatting so names, bindings, and other arguments stay intact.
 * Translated strings remain valid until ui_language_cleanup(). */
const char *ui_text(const char *english);
/* Only for nouns following a number. Standalone labels keep their own case. */
const char *ui_count_text(int count, const char *one, const char *plural);
const char *ui_distance_format(const char *pattern, int squares);
/* Additional inflected forms for coloured terms in Hints & Quests.
 * The forms are separated by | and are never shown as a label. */
const char *ui_hint_terms(const char *english);
/* Strip the printed Space key from a floor action for touch/controller UI. */
const char *ui_space_action_label(const char *token);
/* For final rendering only. Canonical template lookups still use lore_text. */
const char *ui_render_text(const char *text);
/* Plain text from curses.txt, including the selected world's lore. */
const char *ui_effect_text(const char *english);
/* Whole narrative fields. Select the story before expanding game tokens. */
const char *ui_story_text(const char *english);
const char *log_story_text(const char *english);
const char *ability_story_text(const char *english);

/* Only gameplay message templates participate in automatic log translation. */
const char *ui_message_text(const char *english);

#endif
