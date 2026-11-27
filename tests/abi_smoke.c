/* Eagle Ear C: smoke test of the public C ABI through eagle_ear.dll.
 *   eagle_ear_abi_test.exe MODEL_DIR THREADS file.wav [...]
 * Prints each transcript exactly as eagle_ear_c.exe does ("%s\n"), so the
 * two outputs can be compared byte for byte. */
#define EE_USE_DLL
#include "../include/eagle_ear.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int events;
static void on_event(const char *kind, int seg, const char *text, void *u) { (void)kind; (void)seg; (void)text; (void)u; events++; }
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: eagle_ear_abi_test MODEL_DIR THREADS file.wav ...\n"); return 1; }
    char err[256]; ee_engine *e = ee_open(argv[1], atoi(argv[2]), err, sizeof err);
    if (!e) { fprintf(stderr, "ee_open: %s\n", err); return 2; }
    fprintf(stderr, "eagle_ear.dll %s, model %s, threads %d\n", ee_version_string(), ee_model_info(e), ee_threads(e));
    int bad = 0;
    for (int i = 3; i < argc; i++) {
        ee_timing tm; int rc = 0; char *s = ee_transcribe_wav(e, argv[i], &tm, &rc);
        if (!s) { fprintf(stderr, "%s: read error %d\n", argv[i], rc); bad++; continue; }
        printf("%s\n", s); fflush(stdout); ee_free(s);
        fprintf(stderr, "[%s] audio %.2fs total %.3fs\n", argv[i], tm.audio_s, tm.total_s);
    }
    /* dictation object: push 1 s of silence, stop; must not emit text or crash */
    ee_dictation *d = ee_dictation_new(e, on_event, NULL);
    float *z = calloc(EE_SAMPLE_RATE, sizeof(float));
    if (!d || !z) { fprintf(stderr, "dictation alloc failed\n"); return 3; }
    ee_dictation_push(d, z, EE_SAMPLE_RATE); ee_dictation_step(d); ee_dictation_stop(d);
    float lv = -1; int sp = -1; ee_dictation_level(d, &lv, &sp);
    fprintf(stderr, "dictation on silence: %d events, level %.3f speaking %d\n", events, lv, sp);
    if (events != 0 || lv < 0 || lv > 1 || sp != 0) bad++;
    ee_dictation_free(d); free(z);
    ee_close(e);
    return bad ? 4 : 0;
}
