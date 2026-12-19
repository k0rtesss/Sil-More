#ifndef INCLUDED_SUPPORT_UTF8_H
#define INCLUDED_SUPPORT_UTF8_H

#include "h-basic.h"

/* A full terminal row can occupy up to 256 display cells. */
#define UTF8_GRID_ROW_SIZE (4 * 256 + 1)

int utf8_sequence_len_n(cptr str, int len);
int utf8_sequence_len(cptr str);
bool utf8_has_non_ascii(cptr str);
bool utf8_has_non_ascii_n(cptr str, int len);
int utf8_display_width_n(cptr str, int len);
int utf8_safe_prefix_len(cptr str, int len);
/* Whether a code point joins an adjacent highlighted word. */
bool utf8_is_word_char(u32b ch);
/* Byte count at a safe line break. 'fit' is a complete, measured prefix
 * and 'space' is the caller's preferred whitespace break, or <= 0. */
int utf8_wrap_boundary(cptr text, int len, int fit, int space);

/* Return one whole UTF-8 line within both the width and buffer limits.
 * Raw terminal rows use one column per byte, SDL text uses glyph cells. */
bool utf8_wrap_next(cptr* cursor, int width, char* line, size_t size,
    bool terminal_bytes);

/* Only convert pairs of equal byte length. Search results and formatter
 * offsets still refer to the original text. Leave expansions untouched. */
static inline void utf8_initial_case(char* text, bool upper)
{
    unsigned char* p = (unsigned char*)text;
    if (p[0] < 0x80) {
        if (upper && *p >= 'a' && *p <= 'z') *p -= 'a' - 'A';
        else if (!upper && *p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
        return;
    }
    if (p[0] < 0xc3 || p[0] > 0xd2 || (p[1] & 0xc0) != 0x80)
        return;
    unsigned code = ((p[0] & 0x1f) << 6) | (p[1] & 0x3f);
    if ((code >= 0x00c0 && code <= 0x00d6) || (code >= 0x00d8 && code <= 0x00de)
        || (code >= 0x00e0 && code <= 0x00f6) || (code >= 0x00f8 && code <= 0x00fe))
        code = (code & ~0x20u) + (upper ? 0 : 0x20);
    else if (code == 0x00ff || code == 0x0178)
        code = upper ? 0x0178 : 0x00ff;
    else if ((code >= 0x0100 && code <= 0x012f) || (code >= 0x0132 && code <= 0x0137)
        || (code >= 0x014a && code <= 0x0177) || (code >= 0x0218 && code <= 0x021b))
        code = (code & ~1u) + (upper ? 0 : 1);
    else if ((code >= 0x0139 && code <= 0x0148) || (code >= 0x0179 && code <= 0x017e))
        code = ((code - 1) & ~1u) + (upper ? 1 : 2);
    else if (code == 0x0490 || code == 0x0491) /* Ґ / ґ */
        code = upper ? 0x0490 : 0x0491;
    else if ((code >= 0x0400 && code <= 0x040f) || (code >= 0x0450 && code <= 0x045f))
        code = 0x0400 + (code & 0x0f) + (upper ? 0 : 0x50); /* Ё Є І Ї Ѝ etc. */
    else if (code >= 0x0410 && code <= 0x044f)
        code = 0x0410 + ((code - 0x0410) % 32) + (upper ? 0 : 32);
    else
        return;
    p[0] = (unsigned char)(0xc0 | (code >> 6));
    p[1] = (unsigned char)(0x80 | (code & 0x3f));
}

/* Turkish I/ı and İ/i change UTF-8 length. Use only in a bounded copy
 * whose offsets can be recalculated, never in the search index. */
static inline void utf8_turkish_initial_case(char* text, size_t size, bool upper)
{
    if (!text || !size || !*text) return;
    if (*text == (upper ? 'i' : 'I')) {
        size_t bytes = strlen(text);
        if (bytes + 1 >= size) return;
        memmove(text + 2, text + 1, bytes);
        text[0] = (char)0xc4;
        text[1] = (char)(upper ? 0xb0 : 0xb1);
    } else if ((unsigned char)text[0] == 0xc4
        && (unsigned char)text[1] == (upper ? 0xb1 : 0xb0)) {
        text[0] = upper ? 'I' : 'i';
        memmove(text + 1, text + 2, strlen(text + 1));
    } else {
        utf8_initial_case(text, upper);
    }
}

#endif /* INCLUDED_SUPPORT_UTF8_H */
