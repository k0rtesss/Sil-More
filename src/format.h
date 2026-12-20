/* File: format.h */

/*
 * Modern string formatting layer
 * 
 * Provides the custom vstrnfmt()/strnfmt()/strnfcat() helpers used
 * throughout the codebase (supports extensions like "%^" for capitalization).
 */

#ifndef INCLUDED_FORMAT_H
#define INCLUDED_FORMAT_H

#include "h-basic.h"
#include <stdarg.h>

/*
 * Format arguments into given bounded-length buffer
 * Returns: number of characters written (excluding null terminator)
 */
extern size_t vstrnfmt(char* buf, size_t max, cptr fmt, va_list vp);

/* Translated sentences can require agreement at a field boundary. */
extern size_t vstrnfmt_lang(char* buf, size_t max, cptr language, cptr fmt, va_list vp);
extern size_t strnfmt_lang(char* buf, size_t max, cptr language, cptr fmt, ...);

/* A localized determiner and the noun in a plain string field can form
 * one phrase. Return the length of the literal prefix replaced, or
 * FORMAT_REPLACE_FIELD to change just the argument, or zero to keep it. */
#define FORMAT_REPLACE_FIELD ((size_t)-1)
typedef size_t (*format_phrase_fn)(char* out, size_t size, cptr fmt,
    cptr field, cptr noun);
extern size_t vstrnfmt_phrases(char* buf, size_t max, cptr language,
    cptr fmt, va_list vp, format_phrase_fn phrase);

/*
 * Simple vararg interface to vstrnfmt()
 * Returns: number of characters written (excluding null terminator)
 */
extern size_t strnfmt(char* buf, size_t max, cptr fmt, ...);

/*
 * Append a formatted string to another string
 * 'end' is updated to point to the new end of the string
 */
extern void strnfcat(char* str, size_t max, size_t* end, cptr fmt, ...);

/* After a printf or story field, resolve any Korean particle in the
 * template. Returns the first unconsumed character in the template. */
extern cptr format_append_particle(char* dest, size_t size, size_t* used,
    cptr next, cptr word);

/*
 * Format into a static buffer (NOT thread-safe, but compatible with old code)
 * 
 * WARNING: This returns a pointer to a static buffer that will be overwritten
 * on the next call. For new code, prefer using strnfmt() with a local buffer.
 * 
 * This exists for compatibility with legacy code that uses format() extensively.
 */
extern char* format(cptr fmt, ...);

/*
 * Format a string into a caller-supplied buffer
 * This is a safer alternative to format() which uses a static buffer
 * 
 * Example: char buf[256]; format_string(buf, sizeof(buf), "Value: %d", x);
 */
static inline size_t format_string(char* buf, size_t max, cptr fmt, ...)
{
    va_list vp;
    size_t len;
    
    va_start(vp, fmt);
    len = vstrnfmt(buf, max, fmt, vp);
    va_end(vp);
    
    return len;
}

#endif /* INCLUDED_FORMAT_H */
