/* Eagle Ear C GUI: transcript styling (port of the Eagle Ear widget's
 * eagle_core.style_text): punctuation strip -> leet -> aLtCaPs, in place on
 * UTF-16 text. Pure functions, unit-tested in tests/test_gui_logic.c. */
#ifndef EE_STYLE_H
#define EE_STYLE_H
#include <wchar.h>
/* Writes the styled text into out (cap wchar_t incl. terminator). *alt_k is
 * the running aLtCaPs letter counter (0 at the start of a message). */
void ee_style_text(const wchar_t *in, wchar_t *out, size_t cap, int punct_strip, int leet, int altcaps, int *alt_k);
int  ee_is_punct(wchar_t c);
#endif
