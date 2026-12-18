#ifndef INCLUDED_LORE_H
#define INCLUDED_LORE_H

#include "h-basic.h"

/* Canonical data, IDs, saves and asset paths never pass through this layer.
 * Translate complete display strings before measuring, wrapping or clipping.
 * Returned strings are borrowed from a bounded cache. Copy text retained
 * beyond the current UI operation. Input is never changed. */
bool lore_init(void);
void lore_cleanup(void);
bool lore_set_generic(bool enabled);
cptr lore_text(cptr canonical);
void lore_output_localized(void (*output)(cptr), cptr text);
bool lore_has_description(cptr canonical);
void lore_copy(char* dest, size_t size, cptr canonical);
/* Reassemble archived prose using authored templates while retaining the
 * canonical saved text and the actual directions/distances inside it. */
void lore_prose_copy(char* dest, size_t size, cptr canonical);
/* Match one archived sentence. Apply the caller's capitalization rule to
 * substituted values at sentence starts, leaving the saved text untouched. */
cptr lore_translate_template(char* dest, size_t size, cptr text,
    cptr pattern, cptr translation, cptr (*render_value)(cptr),
    void (*capitalize)(char*, size_t));
struct SDL_IOStream;
int lore_dump_printf(struct SDL_IOStream* stream, cptr fmt, ...);

#endif
