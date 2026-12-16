#ifndef INCLUDED_SUPPORT_UTF8_H
#define INCLUDED_SUPPORT_UTF8_H

#include "h-basic.h"

int utf8_sequence_len_n(cptr str, int len);
int utf8_sequence_len(cptr str);
bool utf8_has_non_ascii(cptr str);
bool utf8_has_non_ascii_n(cptr str, int len);
int utf8_display_width_n(cptr str, int len);
int utf8_safe_prefix_len(cptr str, int len);

/* Cyrillic upper/lower pairs have the same encoded length. Never apply
 * byte-wise C locale case conversion to the lead byte of a UTF-8 glyph. */
static inline void utf8_cyrillic_initial_case(char* text, bool upper)
{
    unsigned char* p = (unsigned char*)text;
    if ((p[0] < 0xd0 || p[0] > 0xd2) || (p[1] & 0xc0) != 0x80)
        return;
    unsigned code = ((p[0] & 0x1f) << 6) | (p[1] & 0x3f);
    if (code == 0x0490 || code == 0x0491) /* Ґ / ґ */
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

#endif /* INCLUDED_SUPPORT_UTF8_H */
