#include "angband.h"
#include "support/utf8.h"
#include <ctype.h>
#include <string.h>

static bool utf8_is_continuation(unsigned char c)
{
    return ((c & 0xC0) == 0x80);
}

int utf8_sequence_len_n(cptr str, int len)
{
    unsigned char c0;

    if (!str || len <= 0 || !str[0])
        return 0;

    c0 = (unsigned char)str[0];
    if (c0 < 0x80)
        return 1;

    if (c0 >= 0xC2 && c0 <= 0xDF)
    {
        if (len >= 2 && utf8_is_continuation((unsigned char)str[1]))
            return 2;
        return 1;
    }

    if (c0 == 0xE0)
    {
        if (len >= 3 && ((unsigned char)str[1] >= 0xA0)
            && ((unsigned char)str[1] <= 0xBF)
            && utf8_is_continuation((unsigned char)str[2]))
            return 3;
        return 1;
    }

    if ((c0 >= 0xE1 && c0 <= 0xEC) || (c0 >= 0xEE && c0 <= 0xEF))
    {
        if (len >= 3 && utf8_is_continuation((unsigned char)str[1])
            && utf8_is_continuation((unsigned char)str[2]))
            return 3;
        return 1;
    }

    if (c0 == 0xED)
    {
        if (len >= 3 && ((unsigned char)str[1] >= 0x80)
            && ((unsigned char)str[1] <= 0x9F)
            && utf8_is_continuation((unsigned char)str[2]))
            return 3;
        return 1;
    }

    if (c0 == 0xF0)
    {
        if (len >= 4 && ((unsigned char)str[1] >= 0x90)
            && ((unsigned char)str[1] <= 0xBF)
            && utf8_is_continuation((unsigned char)str[2])
            && utf8_is_continuation((unsigned char)str[3]))
            return 4;
        return 1;
    }

    if (c0 >= 0xF1 && c0 <= 0xF3)
    {
        if (len >= 4 && utf8_is_continuation((unsigned char)str[1])
            && utf8_is_continuation((unsigned char)str[2])
            && utf8_is_continuation((unsigned char)str[3]))
            return 4;
        return 1;
    }

    if (c0 == 0xF4)
    {
        if (len >= 4 && ((unsigned char)str[1] >= 0x80)
            && ((unsigned char)str[1] <= 0x8F)
            && utf8_is_continuation((unsigned char)str[2])
            && utf8_is_continuation((unsigned char)str[3]))
            return 4;
        return 1;
    }

    return 1;
}

int utf8_sequence_len(cptr str)
{
    int len = 0;

    if (!str)
        return 0;

    while (len < 4 && str[len])
        len++;

    return utf8_sequence_len_n(str, len);
}

static u32b utf8_decode_codepoint_n(cptr str, int len, int* out_len)
{
    unsigned char c0;
    int n;

    if (!str || len <= 0 || !str[0])
    {
        if (out_len)
            *out_len = 0;
        return 0;
    }

    c0 = (unsigned char)str[0];
    n = utf8_sequence_len_n(str, len);
    if (out_len)
        *out_len = n;

    if (n == 1)
        return c0;
    if (n == 2)
        return (u32b)(((c0 & 0x1F) << 6) | ((unsigned char)str[1] & 0x3F));
    if (n == 3)
        return (u32b)(((c0 & 0x0F) << 12)
            | (((unsigned char)str[1] & 0x3F) << 6)
            | ((unsigned char)str[2] & 0x3F));
    if (n == 4)
        return (u32b)(((c0 & 0x07) << 18)
            | (((unsigned char)str[1] & 0x3F) << 12)
            | (((unsigned char)str[2] & 0x3F) << 6)
            | ((unsigned char)str[3] & 0x3F));

    return c0;
}

static bool utf8_codepoint_is_combining(u32b cp)
{
    return ((cp >= 0x0300 && cp <= 0x036F)
        || (cp >= 0x1AB0 && cp <= 0x1AFF)
        || (cp >= 0x1DC0 && cp <= 0x1DFF)
        || (cp >= 0x20D0 && cp <= 0x20FF)
        || (cp >= 0xFE20 && cp <= 0xFE2F));
}

static bool utf8_codepoint_is_wide(u32b cp)
{
    /* East Asian wide and fullwidth forms need two terminal columns. */
    return (cp >= 0x1100 && cp <= 0x115F)
        || cp == 0x2329 || cp == 0x232A
        || (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F)
        || (cp >= 0xAC00 && cp <= 0xD7A3)
        || (cp >= 0xF900 && cp <= 0xFAFF)
        || (cp >= 0xFE10 && cp <= 0xFE19)
        || (cp >= 0xFE30 && cp <= 0xFE6F)
        || (cp >= 0xFF01 && cp <= 0xFF60)
        || (cp >= 0xFFE0 && cp <= 0xFFE6)
        || (cp >= 0x1AFF0 && cp <= 0x1B2FF)
        || (cp >= 0x20000 && cp <= 0x3FFFD);
}

/* Test codepoints, not individual bytes, on either side of highlighted
 * terms. Accented letters belong to a word. Japanese and Chinese nouns
 * need no space, and Korean particles attach to the preceding noun. */
bool utf8_is_word_char(u32b ch)
{
    if (ch < 0x80)
        return isalnum((unsigned char)ch) || ch == '_' || ch == '-';
    if ((ch >= 0x3000 && ch <= 0x30ff) || (ch >= 0x3400 && ch <= 0x9fff)
        || (ch >= 0xac00 && ch <= 0xd7a3) || (ch >= 0xf900 && ch <= 0xfaff)
        || (ch >= 0xff01 && ch <= 0xff65))
        return false;
    return ch != 0xa0 && ch != 0xab && ch != 0xbb && (ch < 0x2000 || ch > 0x206f);
}

static bool utf8_closing_mark(u32b cp)
{
    switch (cp)
    {
    case '!': case '%': case ')': case ',': case '.': case ':': case ';':
    case '?': case ']': case '}':
    case 0x2019: case 0x201d: case 0x2026:
    case 0x3001: case 0x3002: case 0x3005: case 0x3009: case 0x300b:
    case 0x300d: case 0x300f: case 0x3011: case 0x3015: case 0x3017:
    case 0x30fb: case 0x30fc:
    case 0xff01: case 0xff05: case 0xff09: case 0xff0c: case 0xff0e:
    case 0xff1a: case 0xff1b: case 0xff1f: case 0xff3d: case 0xff5d:
        return true;
    }
    /* Small kana stay with the preceding syllable. */
    if (cp >= 0x30a1 && cp <= 0x30f6) cp -= 0x60;
    return (cp >= 0x3041 && cp <= 0x3049 && (cp & 1)) || cp == 0x3063
        || cp == 0x3083 || cp == 0x3085 || cp == 0x3087 || cp == 0x308e
        || cp == 0x3095 || cp == 0x3096;
}

static bool utf8_opening_mark(u32b cp)
{
    return cp == '(' || cp == '[' || cp == '{' || cp == 0x2018 || cp == 0x201c
        || cp == 0x3008 || cp == 0x300a || cp == 0x300c || cp == 0x300e
        || cp == 0x3010 || cp == 0x3014 || cp == 0x3016 || cp == 0xff08
        || cp == 0xff3b || cp == 0xff5b;
}

int utf8_wrap_boundary(cptr text, int len, int fit, int space)
{
    if (!text || fit <= 0 || fit >= len) return fit;
    int best = space > 0 ? space : 0;
    /* In a Japanese or Chinese sentence the only space can be immediately
     * after the bullet. Allow a later break between characters, but keep
     * bracket pairs, closing punctuation and embedded Latin words intact.
     * Prefer word boundaries in Korean when there is a real one. */
    for (int pos = best; pos < fit; )
    {
        int n;
        u32b left = utf8_decode_codepoint_n(text + pos, len - pos, &n);
        if (n <= 0) break;
        pos += n;
        if (pos > fit) break;
        u32b right = utf8_decode_codepoint_n(text + pos, len - pos, NULL);
        if (left == ' ' || left == '\t' || right == ' ' || right == '\t'
            || utf8_opening_mark(left) || utf8_closing_mark(right)
            || utf8_codepoint_is_combining(right))
            continue;
        if (space > 2 && ((left >= 0xac00 && left <= 0xd7a3)
                || (right >= 0xac00 && right <= 0xd7a3)))
            continue;
        if (utf8_codepoint_is_wide(left) || utf8_codepoint_is_wide(right))
            best = pos;
    }
    return best > 0 ? best : fit;
}

bool utf8_has_non_ascii(cptr str)
{
    if (!str)
        return false;

    while (*str)
    {
        if ((unsigned char)*str >= 0x80)
            return true;
        str++;
    }

    return false;
}

bool utf8_has_non_ascii_n(cptr str, int len)
{
    if (!str || len <= 0)
        return false;

    for (int i = 0; i < len && str[i]; i++)
    {
        if ((unsigned char)str[i] >= 0x80)
            return true;
    }

    return false;
}

int utf8_display_width_n(cptr str, int len)
{
    int width = 0;
    int i = 0;

    if (!str || len <= 0)
        return 0;

    while (i < len && str[i])
    {
        int char_len = 0;
        u32b cp = utf8_decode_codepoint_n(str + i, len - i, &char_len);

        if (char_len <= 0)
            break;

        if (cp == '\n')
        {
            i += char_len;
            continue;
        }

        if (!utf8_codepoint_is_combining(cp))
            width += utf8_codepoint_is_wide(cp) ? 2 : 1;

        i += char_len;
    }

    return width;
}

int utf8_safe_prefix_len(cptr str, int len)
{
    int safe = 0;
    int i = 0;

    if (!str || len <= 0)
        return 0;

    while (i < len && str[i])
    {
        unsigned char lead = (unsigned char)str[i];
        int expected_len = 1;
        if (lead >= 0xC2 && lead <= 0xDF) expected_len = 2;
        else if (lead >= 0xE0 && lead <= 0xEF) expected_len = 3;
        else if (lead >= 0xF0 && lead <= 0xF4) expected_len = 4;

        /* The bounded decoder treats an incomplete sequence as one invalid
         * byte. Clipping must leave that entire trailing sequence out. */
        if (expected_len > len - i)
            break;

        int char_len = utf8_sequence_len_n(str + i, len - i);

        if (char_len <= 0 || i + char_len > len)
            break;

        safe = i + char_len;
        i += char_len;
    }

    return safe;
}

bool utf8_wrap_next(cptr* cursor, int width, char* line,
    size_t size, bool terminal_bytes)
{
    cptr text = *cursor;
    int take = 0, cols = 0, space = -1;
    if (!text || !*text || size < 2) return false;
    if (width < 1) width = 1;
    while (text[take] && text[take] != '\n')
    {
        int bytes = utf8_sequence_len(text + take);
        /* Combat and the plain terminal store one byte per cell. The SDL
         * menu grid positions prose by displayed columns instead. */
        int cells = terminal_bytes ? bytes : utf8_display_width_n(text + take, bytes);
        if (cols + cells > width || (size_t)(take + bytes) >= size) break;
        if (text[take] == ' ') space = take;
        take += bytes;
        cols += cells;
    }
    if (text[take] && text[take] != '\n' && text[take] != ' ')
    {
        /* A turn and depth may be the only spaces in an entire note.
         * Keep its first words on that row whenever they fit. */
        if (!terminal_bytes)
            take = utf8_wrap_boundary(text, (int)strlen(text), take, space);
        else if (space > 0)
            take = space;
    }
    if (!take && text[take] != '\n') take = utf8_sequence_len(text);
    if ((size_t)take >= size) return false;
    memcpy(line, text, take);
    line[take] = '\0';
    text += take;
    if (*text == '\n') ++text;
    else while (*text == ' ') ++text;
    *cursor = text;
    return true;
}
