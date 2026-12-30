#include "tab-title.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Decodes the UTF-8 sequence at `s` and stores its length in `len`. A
 * malformed sequence decodes as its first byte. */
static uint32_t
decode_utf8(const unsigned char *s, size_t *len)
{
    const unsigned char c = s[0];
    size_t n;
    uint32_t cp;

    if (c < 0x80) {
        *len = 1;
        return c;
    } else if ((c & 0xe0) == 0xc0) {
        n = 2;
        cp = c & 0x1f;
    } else if ((c & 0xf0) == 0xe0) {
        n = 3;
        cp = c & 0x0f;
    } else if ((c & 0xf8) == 0xf0) {
        n = 4;
        cp = c & 0x07;
    } else {
        *len = 1;
        return c;
    }

    for (size_t i = 1; i < n; i++) {
        /* Also stops at the terminating NUL */
        if ((s[i] & 0xc0) != 0x80) {
            *len = 1;
            return c;
        }
        cp = (cp << 6) | (s[i] & 0x3f);
    }

    *len = n;
    return cp;
}

/* Letters and digits, approximated without the locale: everything except
 * ASCII punctuation and the punctuation, symbol and emoji blocks counts. */
static bool
is_alnum(uint32_t cp)
{
    if (cp < 0x80) {
        return (cp >= '0' && cp <= '9') ||
               (cp >= 'A' && cp <= 'Z') ||
               (cp >= 'a' && cp <= 'z');
    }

    if (cp <= 0xbf)
        return false;  /* Latin-1 punctuation and signs, e.g. U+00B7 */
    if (cp >= 0x2000 && cp <= 0x2bff)
        return false;  /* Punctuation, arrows, shapes, dingbats, braille */
    if (cp >= 0xfe00 && cp <= 0xfe0f)
        return false;  /* Variation selectors */
    if (cp >= 0x1f000 && cp <= 0x1faff)
        return false;  /* Emoji and pictographs */
    return true;
}

static bool
is_blank(unsigned char c)
{
    return c == ' ' || c == '\t';
}

const char *
tab_title_topic(const char *title)
{
    const unsigned char *p = (const unsigned char *)title;

    for (;;) {
        while (is_blank(*p))
            p++;
        if (*p == '\0')
            return NULL;

        const unsigned char *word = p;
        bool has_alnum = false;

        while (*p != '\0' && !is_blank(*p)) {
            size_t len;
            if (is_alnum(decode_utf8(p, &len)))
                has_alnum = true;
            p += len;
        }

        if (has_alnum)
            return (const char *)word;
    }
}

bool
tab_title_busy(const char *title)
{
    if (title == NULL)
        return false;

    const unsigned char *p = (const unsigned char *)title;
    while (is_blank(*p))
        p++;
    if (*p == '\0')
        return false;

    size_t len;
    const uint32_t cp = decode_utf8(p, &len);
    return (cp >= 0x25d0 && cp <= 0x25d3) ||
           (cp >= 0x25f4 && cp <= 0x25f7) ||
           (cp >= 0x2801 && cp <= 0x28ff);
}
