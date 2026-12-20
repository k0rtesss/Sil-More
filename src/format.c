/* File: format.c */

#include "format.h"
#include "support/utf8.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A byte limit can land inside the last UTF-8 character. Inspect just
 * that character, including for precision fields without a trailing NUL. */
static size_t complete_prefix(const char* text, size_t len)
{
    if (!len || (unsigned char)text[len - 1] < 0x80) return len;
    size_t start = len - 1;
    while (start && len - start < 4 && (text[start] & 0xc0) == 0x80)
        --start;
    unsigned char lead = (unsigned char)text[start];
    size_t need = lead >= 0xf0 && lead <= 0xf4 ? 4 :
        lead >= 0xe0 && lead < 0xf0 ? 3 :
        lead >= 0xc2 && lead < 0xe0 ? 2 : 1;
    return len - start < need ? start : len;
}

/* %^ works on the first non-space character. */
static void capitalize_initial(char* text)
{
    unsigned char* p = (unsigned char*)text;
    while (*p && *p < 0x80 && isspace(*p)) ++p;
    utf8_initial_case((char*)p, true);
}

/* Korean particles depend on the sound at the end of the substituted
 * name. An inventory label can include a quantity, stats and inscriptions.
 * Ignore trailing annotations when determining the final syllable. */
enum korean_ending { KOREAN_VOWEL, KOREAN_CONSONANT, KOREAN_RIEUL };

static enum korean_ending korean_word_ending(cptr word)
{
    const unsigned char* text = (const unsigned char*)word;
    size_t n = strlen(word);
    while (n > 0)
    {
        unsigned char c = text[n - 1];
        if (c == ')' || c == ']' || c == '}' || c == '>')
        {
            unsigned char open = c == ')' ? '(' : c == ']' ? '[' : c == '}' ? '{' : '<';
            size_t i = n - 1;
            while (i && text[i - 1] != open) --i;
            if (i > 1 && text[i - 2] == ' ')
            {
                n = i - 2;
                continue;
            }
        }
        if (c < 0x80)
        {
            if (isspace(c) || strchr("'\")]}>,.!?", c)) { --n; continue; }
            /* Sino-Korean digits and spelled-out Latin button names. */
            if (strchr("178LlRr", c)) return KOREAN_RIEUL;
            if (strchr("036MmNn", c)) return KOREAN_CONSONANT;
            return KOREAN_VOWEL;
        }
        if (n < 3 || (text[n - 3] & 0xf0) != 0xe0
            || (text[n - 2] & 0xc0) != 0x80 || (c & 0xc0) != 0x80)
            break;
        unsigned cp = ((text[n - 3] & 15u) << 12) | ((text[n - 2] & 63u) << 6)
            | (c & 63u);
        if (cp == 0x2019 || cp == 0x201d || cp == 0x300d || cp == 0x300f)
        {
            n -= 3;
            continue;
        }
        if (cp >= 0xac00 && cp <= 0xd7a3)
        {
            unsigned final = (cp - 0xac00) % 28;
            if (final == 8) return KOREAN_RIEUL;
            if (final) return KOREAN_CONSONANT;
        }
        break;
    }
    return KOREAN_VOWEL;
}

/* Recognize the paired spellings only in the format literal immediately
 * following a field. Never rewrite a player's name or a saved inscription. */
cptr format_append_particle(char* dest, size_t size, size_t* used,
    cptr next, cptr word)
{
    static const struct { cptr pair, consonant, vowel; } forms[] = {
        { "이(가)", "이", "가" }, { "을(를)", "을", "를" },
        { "은(는)", "은", "는" }, { "와(과)", "과", "와" },
        { "과(와)", "과", "와" }, { "(이)라", "이라", "라" },
        { "(으)로", "으로", "로" },
    };
    cptr after = next;
    while (*after == '\'' || *after == '"' || *after == ']' || *after == ')')
        ++after;
    if ((unsigned char)*after >= 0x80 && (!strncmp(after, "’", 3)
            || !strncmp(after, "”", 3) || !strncmp(after, "」", 3)))
        after += 3;
    if ((unsigned char)*after != 0xec && (unsigned char)*after != 0xea
        && !(*after == '(' && (unsigned char)after[1] == 0xec))
        return next;

    for (size_t i = 0; i < sizeof(forms) / sizeof(*forms); ++i)
    {
        size_t length = strlen(forms[i].pair);
        if (strncmp(after, forms[i].pair, length)) continue;
        enum korean_ending final = korean_word_ending(word);
        bool vowel = final == KOREAN_VOWEL
            || (final == KOREAN_RIEUL && !strcmp(forms[i].pair, "(으)로"));
        cptr part = vowel ? forms[i].vowel : forms[i].consonant;
        size_t close = (size_t)(after - next);
        size_t bytes = strlen(part);
        if (*used >= size || close + bytes >= size - *used)
            return "";
        memcpy(dest + *used, next, close);
        memcpy(dest + *used + close, part, bytes);
        *used += close + bytes;
        dest[*used] = '\0';
        return after + length;
    }
    return next;
}

/* A preposition may end a verb field ("alcanza a") or be a literal.
 * Match whole words only, so "mira el" and "donde el" stay untouched. */
static bool spanish_preposition(const char* buf, size_t n)
{
    if (n < 2 || buf[n - 1] != ' ') return false;
    size_t start = n - 2;
    if (buf[start] == 'e' && start && (buf[start - 1] == 'd' || buf[start - 1] == 'D'))
        --start;
    else if (buf[start] != 'a' && buf[start] != 'A')
        return false;
    return !start || isspace((unsigned char)buf[start - 1])
        || (start >= 2 && (!memcmp(buf + start - 2, "¡", 2)
            || !memcmp(buf + start - 2, "¿", 2)));
}

/* French articles belong to the substituted noun. Join only a complete
 * preposition at the field boundary, never words inside a name or note. */
static cptr french_join_noun(char* buf, size_t* used, size_t size, cptr noun)
{
    size_t n = *used;
    if (n < 3 || (n > 3 && !isspace((unsigned char)buf[n - 4]))) return noun;
    char* prep = buf + n - 3;
    bool de = !memcmp(prep, "de ", 3) || !memcmp(prep, "De ", 3);
    bool to = !memcmp(prep, "à ", 3) || !memcmp(prep, "À ", 3);
    if (!de && !to) return noun;

    bool plural = !strncmp(noun, "les ", 4);
    if (plural || !strncmp(noun, "le ", 3))
    {
        if (to) {
            bool upper = !memcmp(prep, "À", 2);
            memcpy(prep, plural ? (upper ? "Aux" : "aux") : (upper ? "Au " : "au "), 3);
        } else {
            memcpy(prep + 1, plural ? "es" : "u ", 2);
        }
        /* In the plural the space comes from the field. */
        return noun + 3;
    }

    if (de && *noun && size - n > 1)
    {
        /* All accented initials in this list occupy two UTF-8 bytes. */
        static const char accented[] = "àâäéèêëîïôöùûüÀÂÄÉÈÊËÎÏÔÖÙÛÜœŒæÆ";
        bool vowel = strchr("aeiouAEIOU", *noun) != NULL;
        if ((unsigned char)*noun >= 0x80)
            for (cptr p = accented; *p && !vowel; p += 2)
                vowel = !strncmp(p, noun, 2);
        if (vowel)
        {
            memcpy(prep + 1, "’", 3);
            ++*used;
        }
    }
    return noun;
}

/*
 * Lower-level formatter that supports Angband-specific extensions like "%^"
 * (capitalise first non-space) and "*" (variable precision).
 */
size_t vstrnfmt_phrases(char* buf, size_t max, cptr language, cptr fmt,
    va_list vp, format_phrase_fn phrase)
{
    if (max == 0)
        return 0;

    size_t n = 0;
    cptr s = fmt;
    bool spanish = language && !strcmp(language, "es");
    bool french = language && !strcmp(language, "fr");

    char aux[128];
    char tmp[1024];

    while (true)
    {
        /* All done */
        if (!*s || (n == max - 1))
        {
            if (n == max - 1) n = complete_prefix(buf, n);
            buf[n] = '\0';
            return n;
        }

        /* Normal characters */
        if (*s != '%')
        {
            buf[n++] = *s++;
            continue;
        }

        /* Reset format builder */
        cptr spec = s;
        size_t q = 0;
        bool do_long = false;
        bool do_xtra = false;
        aux[q++] = '%';
        s++;

        while (true)
        {
            if (!*s || q > 100)
            {
                buf[0] = '\0';
                return 0;
            }

            if (isalpha((unsigned char)*s))
            {
                if (*s == 'l')
                {
                    aux[q++] = *s++;
                    do_long = true;
                }
                else if (*s == 'L')
                {
                    buf[0] = '\0';
                    return 0;
                }
                else
                {
                    aux[q++] = *s++;
                    break;
                }
            }
            else if (*s == '*')
            {
                int arg = va_arg(vp, int);
                snprintf(aux + q, sizeof(aux) - q, "%d", arg);
                while (aux[q])
                    q++;
                s++;
            }
            else if (*s == '^')
            {
                do_xtra = true;
                s++;
            }
            else if (*s == '%')
            {
                aux[q++] = *s++;
                break;
            }
            else
            {
                aux[q++] = *s++;
            }
        }

        aux[q] = '\0';
        tmp[0] = '\0';

        switch (aux[q - 1])
        {
        case '%':
            tmp[0] = '%';
            tmp[1] = '\0';
            break;

        case 'n':
        {
            size_t* arg = va_arg(vp, size_t*);
            *arg = n;
            break;
        }

        case 'p':
            (void)snprintf(tmp, sizeof(tmp), aux, va_arg(vp, void*));
            break;

        case 'c':
            (void)snprintf(tmp, sizeof(tmp), aux, va_arg(vp, int));
            break;

        case 's':
        case 'r':
        case 'v':
        {
            cptr arg = va_arg(vp, cptr);
            if (!arg)
                arg = "";
            /* A single localized paragraph may exceed the numeric scratch
             * buffer. For unpadded strings the caller's capacity is the only
             * limit. Copy first so capitalisation never edits the argument. */
            if (q == 2)
            {
                if (phrase && aux[1] == 's')
                {
                    size_t back = phrase(tmp, sizeof(tmp), fmt, spec, arg);
                    if (back == FORMAT_REPLACE_FIELD
                        || (back && back <= n && back <= (size_t)(spec - fmt)))
                    {
                        if (back != FORMAT_REPLACE_FIELD) n -= back;
                        arg = tmp;
                        do_xtra = false; /* The phrase owns its initial. */
                    }
                }
                /* Contract a/de + el only across a substitution boundary. */
                if (spanish && !do_xtra && s - fmt >= 3 && s[-3] == ' '
                    && !strncmp(arg, "el ", 3) && spanish_preposition(buf, n))
                {
                    buf[n - 1] = 'l';
                    arg += 2;
                }
                if (french && !do_xtra && s - fmt >= 3 && s[-3] == ' ')
                    arg = french_join_noun(buf, &n, max, arg);
                if (french && !*s && n && *arg == '!' && !arg[strspn(arg, "!")]
                    && buf[n - 1] != ' ' && strlen(arg) + 1 < max - n)
                    buf[n++] = ' ';
                /* Combat supplies the critical hit marks as a final field.
                 * Preserve their number and leave normal hits unmarked. */
                if (spanish && !*s && n && *arg == '!' && !arg[strspn(arg, "!")]
                    && strncmp(fmt, "¡", 2) && strlen(arg) + 2 < max - n)
                {
                    memmove(buf + 2, buf, n);
                    memcpy(buf, "¡", 2);
                    n += 2;
                }
                char* field = buf + n;
                size_t len = 0;
                while (len < max - n - 1 && arg[len]) ++len;
                memmove(field, arg, len);
                field[len] = '\0';
                if (do_xtra) capitalize_initial(field);
                n += len;
                s = format_append_particle(buf, max, &n, s, field);
                continue;
            }
            aux[q - 1] = 's';
            char* precision = strchr(aux, '.');
            if (precision)
            {
                size_t limit = strtoul(++precision, NULL, 10);
                size_t len = 0;
                while (len < limit && arg[len]) ++len;
                if (len == limit)
                    snprintf(precision, sizeof(aux) - (size_t)(precision - aux),
                        "%zus", complete_prefix(arg, len));
            }
            /* A padded field can also exceed the numeric scratch buffer. */
            char* field = buf + n;
            snprintf(field, max - n, aux, arg);
            if (do_xtra) capitalize_initial(field);
            n += strlen(field);
            s = format_append_particle(buf, max, &n, s, field);
            continue;
        }

        case 'd':
        case 'i':
            if (do_long)
                snprintf(tmp, sizeof(tmp), aux, va_arg(vp, long));
            else
                snprintf(tmp, sizeof(tmp), aux, va_arg(vp, int));
            break;

        case 'u':
        case 'o':
        case 'x':
        case 'X':
            if (do_long)
                snprintf(tmp, sizeof(tmp), aux, va_arg(vp, unsigned long));
            else
                snprintf(tmp, sizeof(tmp), aux, va_arg(vp, unsigned int));
            break;

        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
            snprintf(tmp, sizeof(tmp), aux, va_arg(vp, double));
            break;

        default:
            buf[0] = '\0';
            return 0;
        }

        if (do_xtra) capitalize_initial(tmp);

        for (q = 0; tmp[q]; q++)
        {
            if (n == max - 1)
                break;
            buf[n++] = tmp[q];
        }

        s = format_append_particle(buf, max, &n, s, tmp);
    }
}

size_t vstrnfmt_lang(char* buf, size_t max, cptr language, cptr fmt, va_list vp)
{
    return vstrnfmt_phrases(buf, max, language, fmt, vp, NULL);
}

size_t vstrnfmt(char* buf, size_t max, cptr fmt, va_list vp)
{
    return vstrnfmt_lang(buf, max, NULL, fmt, vp);
}

size_t strnfmt_lang(char* buf, size_t max, cptr language, cptr fmt, ...)
{
    va_list vp;
    va_start(vp, fmt);
    size_t len = vstrnfmt_lang(buf, max, language, fmt, vp);
    va_end(vp);
    return len;
}

void strnfcat(char* str, size_t max, size_t* end, cptr fmt, ...)
{
    if (*end >= max)
        return;

    va_list vp;
    va_start(vp, fmt);
    size_t len = vstrnfmt(&str[*end], max - *end, fmt, vp);
    va_end(vp);

    *end += len;
}

size_t strnfmt(char* buf, size_t max, cptr fmt, ...)
{
    va_list vp;
    va_start(vp, fmt);
    size_t len = vstrnfmt(buf, max, fmt, vp);
    va_end(vp);
    return len;
}

/*
 * Format into a static buffer (for compatibility with old code)
 * 
 * WARNING: This uses a static buffer and is NOT thread-safe.
 * The buffer will be overwritten on the next call to this function.
 */
char* format(cptr fmt, ...)
{
    static char buf[2048];  /* Large enough for most uses */
    va_list vp;
    
    va_start(vp, fmt);
    vstrnfmt(buf, sizeof(buf), fmt, vp);
    va_end(vp);
    
    return buf;
}
