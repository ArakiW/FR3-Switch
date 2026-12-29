/* Switch LP64 / -fshort-wchar (UTF-16LE) CRT helpers for FR3-SWITCH.
 * Replaces newlib's 32-bit wchar_t functions and Watcom-specific CRT helpers
 * (stricmp, strcmpi, strnicmp, _ctype_, fpu.c float_to_int/double_to_int).
 */
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* Note: newlib's <ctype.h> already provides _ctype_[] natively! */

int fr3_stricmp(const char *a, const char *b) {
    return strcasecmp(a ? a : "", b ? b : "");
}

int fr3_strnicmp(const char *a, const char *b, size_t n) {
    return strncasecmp(a ? a : "", b ? b : "", n);
}

/* Linker aliases for any TU calling strcmpi/stricmp directly */
int strcmpi(const char *a, const char *b) { return fr3_stricmp(a, b); }
int stricmp(const char *a, const char *b) { return fr3_stricmp(a, b); }
int strnicmp(const char *a, const char *b, size_t n) { return fr3_strnicmp(a, b, n); }

char *fr3_strlwr(char *s) {
    if (!s) return NULL;
    for (char *p = s; *p; ++p) *p = (char)tolower((unsigned char)*p);
    return s;
}

char *fr3_strupr(char *s) {
    if (!s) return NULL;
    for (char *p = s; *p; ++p) *p = (char)toupper((unsigned char)*p);
    return s;
}

char *strlwr(char *s) { return fr3_strlwr(s); }
char *strupr(char *s) { return fr3_strupr(s); }

size_t fr3_wcslen16(const uint16_t *s);

/* Windows/Watcom-semantics 16-bit UTF-16LE vswprintf (%s = uint16_t*, %S/%hs = char*) */
int fr3_vswprintf16(uint16_t *buf, size_t count, const uint16_t *fmt, va_list ap) {
    if (!buf || count == 0) return 0;
    if (!fmt) { buf[0] = 0; return 0; }
    size_t out = 0;
    size_t max_chars = count - 1;
    const uint16_t *p = fmt;

    while (*p && out < max_chars) {
        if (*p != (uint16_t)'%') {
            buf[out++] = *p++;
            continue;
        }
        ++p;
        if (*p == (uint16_t)'%') {
            buf[out++] = (uint16_t)'%';
            ++p;
            continue;
        }

        /* Collect ASCII format spec for numeric specifiers */
        char spec[64];
        size_t slen = 0;
        spec[slen++] = '%';

        int left_align = 0;
        int width = 0;
        int has_prec = 0;
        int prec = 0;
        int is_long = 0;
        int is_short = 0;

        while (*p == '-' || *p == '+' || *p == ' ' || *p == '#' || *p == '0') {
            if (*p == '-') left_align = 1;
            if (slen + 2 < sizeof(spec)) spec[slen++] = (char)*p;
            ++p;
        }
        if (*p == '*') {
            width = va_arg(ap, int);
            if (width < 0) { left_align = 1; width = -width; }
            slen += (size_t)snprintf(spec + slen, sizeof(spec) - slen, "%d", width);
            ++p;
        } else {
            while (*p >= '0' && *p <= '9') {
                width = width * 10 + (int)(*p - '0');
                if (slen + 2 < sizeof(spec)) spec[slen++] = (char)*p;
                ++p;
            }
        }
        if (*p == '.') {
            has_prec = 1;
            if (slen + 2 < sizeof(spec)) spec[slen++] = '.';
            ++p;
            if (*p == '*') {
                prec = va_arg(ap, int);
                if (prec < 0) prec = 0;
                slen += (size_t)snprintf(spec + slen, sizeof(spec) - slen, "%d", prec);
                ++p;
            } else {
                while (*p >= '0' && *p <= '9') {
                    prec = prec * 10 + (int)(*p - '0');
                    if (slen + 2 < sizeof(spec)) spec[slen++] = (char)*p;
                    ++p;
                }
            }
        }
        while (*p == 'l' || *p == 'h') {
            if (*p == 'l') is_long++;
            if (*p == 'h') is_short++;
            ++p;
        }

        uint16_t conv = *p;
        if (!conv) break;
        ++p;

        if (conv == 's' && !is_short) {
            const uint16_t *ws = va_arg(ap, const uint16_t *);
            static const uint16_t kNullW[] = {'(','n','u','l','l',')',0};
            if (!ws) ws = kNullW;
            size_t len = fr3_wcslen16(ws);
            if (has_prec && (size_t)prec < len) len = (size_t)prec;
            int pad = (width > (int)len) ? (width - (int)len) : 0;
            if (!left_align) while (pad-- > 0 && out < max_chars) buf[out++] = ' ';
            for (size_t i = 0; i < len && out < max_chars; ++i) buf[out++] = ws[i];
            if (left_align) while (pad-- > 0 && out < max_chars) buf[out++] = ' ';
        } else if (conv == 'S' || (conv == 's' && is_short)) {
            const char *ns = va_arg(ap, const char *);
            if (!ns) ns = "(null)";
            size_t len = strlen(ns);
            if (has_prec && (size_t)prec < len) len = (size_t)prec;
            int pad = (width > (int)len) ? (width - (int)len) : 0;
            if (!left_align) while (pad-- > 0 && out < max_chars) buf[out++] = ' ';
            for (size_t i = 0; i < len && out < max_chars; ++i) buf[out++] = (uint8_t)ns[i];
            if (left_align) while (pad-- > 0 && out < max_chars) buf[out++] = ' ';
        } else if (conv == 'c' || conv == 'C') {
            uint16_t ch = (uint16_t)va_arg(ap, int);
            if (out < max_chars) buf[out++] = ch;
        } else {
            char tmp[128];
            int n = 0;
            if (slen + 3 < sizeof(spec)) {
                if (conv == 'd' || conv == 'i') {
                    if (is_long >= 2) { spec[slen++] = 'l'; spec[slen++] = 'l'; }
                    else if (is_long == 1) { spec[slen++] = 'l'; }
                    spec[slen++] = (char)conv; spec[slen] = '\0';
                    if (is_long >= 2) n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, long long));
                    else if (is_long == 1) n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, long));
                    else n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, int));
                } else if (conv == 'u' || conv == 'x' || conv == 'X' || conv == 'o') {
                    if (is_long >= 2) { spec[slen++] = 'l'; spec[slen++] = 'l'; }
                    else if (is_long == 1) { spec[slen++] = 'l'; }
                    spec[slen++] = (char)conv; spec[slen] = '\0';
                    if (is_long >= 2) n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, unsigned long long));
                    else if (is_long == 1) n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, unsigned long));
                    else n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, unsigned int));
                } else if (conv == 'f' || conv == 'F' || conv == 'e' || conv == 'E' || conv == 'g' || conv == 'G') {
                    spec[slen++] = (char)conv; spec[slen] = '\0';
                    n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, double));
                } else if (conv == 'p') {
                    spec[slen++] = 'p'; spec[slen] = '\0';
                    n = snprintf(tmp, sizeof(tmp), spec, va_arg(ap, void *));
                } else {
                    tmp[0] = (char)conv; tmp[1] = '\0'; n = 1;
                }
            }
            for (int i = 0; i < n && out < max_chars; ++i) {
                buf[out++] = (uint8_t)tmp[i];
            }
        }
    }
    buf[out] = 0;
    return (int)out;
}

/* 16-bit UTF-16LE wchar_t functions (compiled with -fshort-wchar in fr3_game) */
size_t fr3_wcslen16(const uint16_t *s) {
    if (!s) return 0;
    size_t n = 0;
    while (s[n]) ++n;
    return n;
}

int fr3_wcscmp16(const uint16_t *a, const uint16_t *b) {
    if (!a) a = (const uint16_t *)u"";
    if (!b) b = (const uint16_t *)u"";
    while (*a && (*a == *b)) {
        ++a;
        ++b;
    }
    return (int)*a - (int)*b;
}

int fr3_wcsncmp16(const uint16_t *a, const uint16_t *b, size_t n) {
    if (!a) a = (const uint16_t *)u"";
    if (!b) b = (const uint16_t *)u"";
    for (size_t i = 0; i < n; ++i) {
        if (a[i] != b[i] || a[i] == 0) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}

uint16_t *fr3_wcscpy16(uint16_t *dst, const uint16_t *src) {
    uint16_t *d = dst;
    while ((*d++ = *src++) != 0) {}
    return dst;
}

uint16_t *fr3_wcsncpy16(uint16_t *dst, const uint16_t *src, size_t n) {
    size_t i = 0;
    for (; i < n && src[i] != 0; ++i) dst[i] = src[i];
    for (; i < n; ++i) dst[i] = 0;
    return dst;
}

uint16_t *fr3_wcscat16(uint16_t *dst, const uint16_t *src) {
    uint16_t *d = dst;
    while (*d) ++d;
    while ((*d++ = *src++) != 0) {}
    return dst;
}

uint16_t *fr3_wcschr16(const uint16_t *s, uint16_t c) {
    if (!s) return NULL;
    while (*s) {
        if (*s == c) return (uint16_t *)s;
        ++s;
    }
    return c == 0 ? (uint16_t *)s : NULL;
}

uint16_t *fr3_wcsstr16(const uint16_t *haystack, const uint16_t *needle) {
    if (!haystack || !needle) return NULL;
    if (*needle == 0) return (uint16_t *)haystack;
    for (const uint16_t *h = haystack; *h; ++h) {
        const uint16_t *p = h;
        const uint16_t *q = needle;
        while (*p && *q && *p == *q) { ++p; ++q; }
        if (*q == 0) return (uint16_t *)h;
    }
    return NULL;
}

/* Native ARM64 replacement for unnamed/fpu.c (x87 fistp + control word) */
void set_fpu_control_word(void) {}
void set_fpu_precision_24(void) {}
void set_fpu_precision_53(void) {}
void set_fpu_precision_64(void) {}
void initialise_floating_point(void) {}
void func_40a100(void) {}
void func_40a110(void) {}
void func_40a120(void) {}
void func_40a130(void) {}
void func_40a140(void) {}
void func_40a150(void) {}

void float_to_int(float value, int *result) {
    if (result) *result = (int)lrintf(value);
}

void double_to_int(double value, int *result) {
    if (result) *result = (int)lrint(value);
}

/* FR3 uses portlibs zlib 1.3.1 (-lz, shared with FreeType2/libpng16); no custom zlib pool needed. */
void initialise_zlib_memory_pool(void) {}
