/* Numerical identity probe (test tooling). For each WAV: hashes of the
 * decoded audio, the mel features, the encoder output and the token ids
 * (FNV-1a 64 over raw bytes), so two builds of the core can be compared
 * bit for bit, not only by transcript. Build it against either source tree:
 * it uses only the pk.h API that NTSE parakeet-c and Eagle Ear C share. */
#include "pk.h"
#include <stdlib.h>
#include <string.h>
static unsigned long long fnv(const void *p, size_t n) {
    const unsigned char *b = p; unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}
int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: ee_numdump MODEL_DIR THREADS file.wav ...\n"); return 1; }
    pk_model m; if (pk_model_load(&m, argv[1])) { fprintf(stderr, "model load failed\n"); return 2; }
    int th = atoi(argv[2]);
    for (int i = 3; i < argc; i++) {
        pk_audio a; if (pk_wav_read(argv[i], &a)) { printf("%s READ-ERROR\n", argv[i]); continue; }
        pk_pool_start(th);
        float *feats = NULL; int T = pk_mel_compute(&m.mel, a.x, a.n, &feats);
        float *enc = NULL; int Te = T >= 2 ? pk_encode(&m, feats, T, &enc) : 0;
        int *tok = NULL, *ts = NULL; int nt = Te ? pk_decode_greedy(&m, enc, Te, &tok, &ts) : 0;
        pk_pool_stop();
        printf("%s audio=%d:%016llx mel=%dx%d:%016llx enc=%dx%d:%016llx tok=%d:%016llx ts=%016llx\n", argv[i],
               a.n, fnv(a.x, sizeof(float) * a.n), T, m.mel.nmel, fnv(feats, sizeof(float) * (size_t)T * m.mel.nmel),
               Te, m.d_model, enc ? fnv(enc, sizeof(float) * (size_t)Te * m.d_model) : 0ULL, nt, tok ? fnv(tok, sizeof(int) * nt) : 0ULL,
               ts ? fnv(ts, sizeof(int) * nt) : 0ULL);
        free(tok); free(ts); pk_free(feats); pk_free(enc); free(a.x);
    }
    pk_model_free(&m); return 0;
}
