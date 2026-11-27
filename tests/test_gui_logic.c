/* Eagle Ear C: GUI logic tests (console; never opens a window).
 * Expected strings were produced by the Eagle Ear widget's Python
 * style_text rules (eagle_core.py), so the C port is checked against them. */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <locale.h>
#include "../gui/ee_style.h"

typedef struct { const wchar_t *in; int p, l, a; const wchar_t *want; } tc;
static const tc T[] = {
    { L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?", 1, 0, 0, L"Hello world It's 3.14 well known e mail web OK" },
    { L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?", 0, 1, 0, L"H3ll0, w0rld! 17'5 3.14 -- w3ll-kn0wn 3-m41l/w3b.  0K?" },
    { L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?", 0, 0, 1, L"hElLo, WoRlD! iT's 3.14 -- WeLl-KnOwN e-MaIl/WeB.  oK?" },
    { L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?", 1, 1, 1, L"h3Ll0 W0rLd 17'5 3.14 W3lL kN0wN 3 m41L w3B 0k" },
    { L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?", 0, 0, 0, L"Hello, world! It's 3.14 -- well-known e-mail/web.  OK?" },
    { L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 ", 1, 0, 0, L"Quoted paren x y 5 2 7 z done" },
    { L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 ", 0, 1, 0, L"  \"Qu073d\" (p4r3n) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 d0n3\u2026 " },
    { L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 ", 0, 0, 1, L"  \"qUoTeD\" (pArEn) [X] {y} $5 + 2 = 7 ~ ^ | < > `Z` \u2014 dOnE\u2026 " },
    { L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 ", 1, 1, 1, L"qU073d P4r3N x Y 5 2 7 z D0n3" },
    { L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 ", 0, 0, 0, L"  \"Quoted\" (paren) [x] {y} $5 + 2 = 7 ~ ^ | < > `z` \u2014 done\u2026 " },
    { L"don\u2019t stop \u2013 go", 1, 0, 0, L"don\u2019t stop go" },
    { L"don\u2019t stop \u2013 go", 0, 1, 0, L"d0n\u20197 570p \u2013 g0" },
    { L"don\u2019t stop \u2013 go", 0, 0, 1, L"dOn\u2019T sToP \u2013 gO" },
    { L"don\u2019t stop \u2013 go", 1, 1, 1, L"d0N\u20197 570p G0" },
    { L"don\u2019t stop \u2013 go", 0, 0, 0, L"don\u2019t stop \u2013 go" },
    { L"1,000.50 dollars, i.e. a lot; 'single' quotes.", 1, 0, 0, L"1,000.50 dollars ie a lot single quotes" },
    { L"1,000.50 dollars, i.e. a lot; 'single' quotes.", 0, 1, 0, L"1,000.50 d0ll4r5, 1.3. 4 l07; '51ngl3' qu0735." },
    { L"1,000.50 dollars, i.e. a lot; 'single' quotes.", 0, 0, 1, L"1,000.50 dOlLaRs, I.e. A lOt; 'SiNgLe' QuOtEs." },
    { L"1,000.50 dollars, i.e. a lot; 'single' quotes.", 1, 1, 1, L"1,000.50 d0Ll4R5 13 4 l07 51NgL3 qU0735" },
    { L"1,000.50 dollars, i.e. a lot; 'single' quotes.", 0, 0, 0, L"1,000.50 dollars, i.e. a lot; 'single' quotes." },
    { L"tab\there\t\tand  two", 1, 0, 0, L"tab\there and two" },
    { L"tab\there\t\tand  two", 0, 1, 0, L"74b\th3r3\t\t4nd  7w0" },
    { L"tab\there\t\tand  two", 0, 0, 1, L"tAb\tHeRe\t\tAnD  tWo" },
    { L"tab\there\t\tand  two", 1, 1, 1, L"74b\tH3r3 4Nd 7W0" },
    { L"tab\there\t\tand  two", 0, 0, 0, L"tab\there\t\tand  two" },
    { L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb", 1, 0, 0, L"Qu\u00e9 S\u00ed hola" },
    { L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb", 0, 1, 0, L"\u00bfQu\u00e9? \u00a15\u00ed! \u00abh0l4\u00bb" },
    { L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb", 0, 0, 1, L"\u00bfqU\u00e9? \u00a1S\u00ed! \u00abHoLa\u00bb" },
    { L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb", 1, 1, 1, L"qU\u00e9 5\u00cd h0L4" },
    { L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb", 0, 0, 0, L"\u00bfQu\u00e9? \u00a1S\u00ed! \u00abhola\u00bb" },
    { L"Leet test, Is it Ok?", 1, 0, 0, L"Leet test Is it Ok" },
    { L"Leet test, Is it Ok?", 0, 1, 0, L"L337 7357, 15 17 0k?" },
    { L"Leet test, Is it Ok?", 0, 0, 1, L"lEeT tEsT, iS iT oK?" },
    { L"Leet test, Is it Ok?", 1, 1, 1, L"l337 7357 15 17 0K" },
    { L"Leet test, Is it Ok?", 0, 0, 0, L"Leet test, Is it Ok?" },
    { L"rock-n-roll / 24/7 -dash- end-", 1, 0, 0, L"rock n roll 24 7 dash end" },
    { L"rock-n-roll / 24/7 -dash- end-", 0, 1, 0, L"r0ck-n-r0ll / 24/7 -d45h- 3nd-" },
    { L"rock-n-roll / 24/7 -dash- end-", 0, 0, 1, L"rOcK-n-RoLl / 24/7 -DaSh- EnD-" },
    { L"rock-n-roll / 24/7 -dash- end-", 1, 1, 1, L"r0Ck N r0Ll 24 7 D45h 3Nd" },
    { L"rock-n-roll / 24/7 -dash- end-", 0, 0, 0, L"rock-n-roll / 24/7 -dash- end-" },
};
int main(void) {
    int pass = 0, fail = 0;
#ifndef _WIN32
    setlocale(LC_ALL, "C.UTF-8");
#endif
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) {
        wchar_t out[512]; int k = 0;
        ee_style_text(T[i].in, out, 512, T[i].p, T[i].l, T[i].a, &k);
        if (!wcscmp(out, T[i].want)) pass++;
        else { fail++; printf("FAIL style case %zu (p%d l%d a%d)\n", i, T[i].p, T[i].l, T[i].a); }
    }
    /* aLtCaPs counts letters across inserted phrases of one message */
    { wchar_t o1[64], o2[64]; int k = 0;
      ee_style_text(L"abc", o1, 64, 0, 0, 1, &k); ee_style_text(L"de", o2, 64, 0, 0, 1, &k);
      if (!wcscmp(o1, L"aBc") && !wcscmp(o2, L"De") && k == 5) pass++; else { fail++; printf("FAIL altcaps carry\n"); } }
    /* truncation stays terminated */
    { wchar_t o[4]; int k = 0; ee_style_text(L"abcdef", o, 4, 0, 0, 0, &k); if (!wcscmp(o, L"abc")) pass++; else { fail++; printf("FAIL truncation\n"); } }
    printf("%d PASS / %d FAIL\n", pass, fail);
    return fail ? 1 : 0;
}
