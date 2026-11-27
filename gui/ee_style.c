/* Eagle Ear C GUI: transcript styling. See ee_style.h. */
#include "ee_style.h"
#include <wctype.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
/* Unicode-aware case mapping independent of the CRT locale */
static wchar_t up1(wchar_t c) { CharUpperBuffW(&c, 1); return c; }
static wchar_t lo1(wchar_t c) { CharLowerBuffW(&c, 1); return c; }
#else
static wchar_t up1(wchar_t c) { return (wchar_t)towupper(c); }
static wchar_t lo1(wchar_t c) { return (wchar_t)towlower(c); }
#endif

/* Python's unicodedata category P* plus the symbols the widget also strips
 * ("`^~|<>=+$"): every ASCII punctuation/symbol, and the common non-ASCII
 * punctuation (Latin-1 marks, General Punctuation, CJK punctuation). */
int ee_is_punct(wchar_t c) {
    if (c < 128) return c > 32 && c < 127 && !iswalnum(c);
    if (c == 0x00A1 || c == 0x00A7 || c == 0x00AB || c == 0x00B6 || c == 0x00B7 || c == 0x00BB || c == 0x00BF) return 1;
    if (c >= 0x2010 && c <= 0x2027) return 1;
    if (c >= 0x2030 && c <= 0x205E) return 1;
    if (c >= 0x3001 && c <= 0x3003) return 1;
    if (c >= 0x3008 && c <= 0x3011) return 1;
    if (c >= 0xFF01 && c <= 0xFF0F) return 1;
    return 0;
}
static int is_apos(wchar_t c) { return c == L'\'' || c == 0x2019; }
static int is_dash(wchar_t c) { return c == L'-' || c == L'/' || c == 0x2013 || c == 0x2014; }

static void strip_punct(const wchar_t *in, wchar_t *out, size_t cap) {
    size_t n = wcslen(in), o = 0;
    for (size_t i = 0; i < n && o + 1 < cap; i++) {
        wchar_t ch = in[i];
        if (!ee_is_punct(ch)) { out[o++] = ch; continue; }
        wchar_t prev = i ? in[i - 1] : 0, nxt = i + 1 < n ? in[i + 1] : 0;
        if (is_apos(ch) && prev && nxt && iswalpha(prev) && iswalpha(nxt)) out[o++] = ch;
        else if ((ch == L'.' || ch == L',') && prev && nxt && iswdigit(prev) && iswdigit(nxt)) out[o++] = ch;
        else if (is_dash(ch) && prev && nxt && iswalnum(prev) && iswalnum(nxt)) out[o++] = L' ';
    }
    out[o] = 0;
    /* re.sub(r"[ \t]{2,}", " ") then strip() */
    size_t w = 0, r = 0;
    while (out[r]) {
        if (out[r] == L' ' || out[r] == L'\t') {
            size_t k = r; while (out[k] == L' ' || out[k] == L'\t') k++;
            out[w++] = (k - r >= 2) ? L' ' : out[r]; r = k;
        } else out[w++] = out[r++];
    }
    out[w] = 0;
    size_t a = 0; while (out[a] && iswspace(out[a])) a++;
    size_t b = wcslen(out); while (b > a && iswspace(out[b - 1])) b--;
    memmove(out, out + a, (b - a) * sizeof(wchar_t)); out[b - a] = 0;
}

void ee_style_text(const wchar_t *in, wchar_t *out, size_t cap, int punct_strip, int leet, int altcaps, int *alt_k) {
    if (!cap) return;
    if (punct_strip) strip_punct(in, out, cap);
    else { size_t n = wcslen(in); if (n >= cap) n = cap - 1; memcpy(out, in, n * sizeof(wchar_t)); out[n] = 0; }
    if (leet) for (wchar_t *p = out; *p; p++) {
        switch (*p) {
        case L'a': case L'A': *p = L'4'; break;
        case L'e': case L'E': *p = L'3'; break;
        case L'i': case L'I': *p = L'1'; break;
        case L'o': case L'O': *p = L'0'; break;
        case L's': case L'S': *p = L'5'; break;
        case L't': case L'T': *p = L'7'; break;
        default: break;
        }
    }
    if (altcaps) {
        int k = alt_k ? *alt_k : 0;
        for (wchar_t *p = out; *p; p++) if (iswalpha(*p)) { *p = (k % 2 == 0) ? lo1(*p) : up1(*p); k++; }
        if (alt_k) *alt_k = k;
    }
}
