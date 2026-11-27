/* Eagle Ear C: the public ABI (include/eagle_ear.h) over the parakeet-c core. */
#include "../include/eagle_ear.h"
#include "pk.h"
#include "dictation.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

struct ee_engine { pk_model m; int threads; char info[160]; };
struct ee_dictation { pk_dict d; ee_event_fn fn; void *user; };

const char *ee_version_string(void) { return "1.0 (core: NTSE parakeet-c 9f49681)"; }

static int file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return 0; fclose(f); return 1; }
#ifdef _WIN32
static void trim_eol(char *s) { size_t n = strlen(s); while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0; }
#endif

const char *ee_resolve_model_dir(const char *arg, char *buf, int cap) {
    const char *e;
    if (arg && *arg) { snprintf(buf, cap, "%s", arg); return buf; }
    if ((e = getenv("EAGLE_EAR_MODEL")) && *e) { snprintf(buf, cap, "%s", e); return buf; }
    if ((e = getenv("PARAKEET_MODEL")) && *e) { snprintf(buf, cap, "%s", e); return buf; }
#ifdef _WIN32
    {   /* eagle-ear-model.txt next to the exe (machine-local, never committed) */
        char exe[1024]; DWORD n = GetModuleFileNameA(NULL, exe, sizeof exe);
        if (n > 0 && n < sizeof exe) {
            char *slash = strrchr(exe, '\\'); if (slash) slash[1] = 0;
            char cfg[1100]; snprintf(cfg, sizeof cfg, "%seagle-ear-model.txt", exe);
            FILE *f = fopen(cfg, "rb");
            if (f) { char line[1024]; if (fgets(line, sizeof line, f)) { trim_eol(line); if (*line) { fclose(f); snprintf(buf, cap, "%s", line); return buf; } } fclose(f); }
        }
    }
#endif
    {
        const char *c[] = { "models\\parakeet-tdt-0.6b-v2", "../models/parakeet-tdt-0.6b-v2", NULL };
        for (int i = 0; c[i]; i++) {
            char p[1100]; snprintf(p, sizeof p, "%s%cmodel_weights.safetensors", c[i],
#ifdef _WIN32
                                   '\\'
#else
                                   '/'
#endif
            );
            if (file_exists(p)) { snprintf(buf, cap, "%s", c[i]); return buf; }
        }
        snprintf(buf, cap, "%s", c[0]); return buf;
    }
}

static int default_threads(void) {
    const char *e = getenv("EAGLE_EAR_THREADS"); if (!e || !*e) e = getenv("PARAKEET_THREADS");
    if (e && atoi(e) > 0) return atoi(e);
#ifdef _WIN32
    DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
#else
    long n = 8;
#endif
    int t = (int)n; if (t > 8) t = 8; if (t < 1) t = 1; return t;
}

ee_engine *ee_open(const char *model_dir, int threads, char *err, int errlen) {
    ee_engine *e = calloc(1, sizeof *e);
    if (!e) { if (err) snprintf(err, errlen, "out of memory"); return NULL; }
    char buf[1024]; const char *dir = ee_resolve_model_dir(model_dir, buf, sizeof buf);
    if (pk_model_load(&e->m, dir)) {
        if (err) snprintf(err, errlen, "cannot load model from %s", dir);
        pk_model_free(&e->m);   /* Eagle Ear C: a failed load used to keep the mapping, handles and copies */
        free(e); return NULL;
    }
    e->threads = threads > 0 ? threads : default_threads();
    snprintf(e->info, sizeof e->info, "%dL d%d %s vocab=%d mel=%d", e->m.n_layers, e->m.d_model,
             e->m.is_tdt == 1 ? "TDT" : e->m.is_tdt == 2 ? "CTC" : "RNNT", e->m.vocab, e->m.mel.nmel);
    return e;
}
void ee_close(ee_engine *e) { if (!e) return; pk_model_free(&e->m); free(e); }
int ee_threads(const ee_engine *e) { return e ? e->threads : 0; }
const char *ee_model_info(const ee_engine *e) { return e ? e->info : ""; }
void ee_warm(ee_engine *e) {
    if (!e) return;
    volatile unsigned s = 0; for (size_t i = 0; i < e->m.st.size; i += 4096) s += e->m.st.base[i]; (void)s;
    float *z = calloc(EE_SAMPLE_RATE, sizeof(float)); pk_timing tm;
    if (z) { free(pk_run_transcribe(&e->m, e->threads, z, EE_SAMPLE_RATE, &tm)); free(z); }
}
static void copy_tm(ee_timing *o, const pk_timing *t) {
    if (!o) return;
    o->audio_s = t->audio_s; o->mel_s = t->mel_s; o->enc_s = t->enc_s; o->dec_s = t->dec_s; o->total_s = t->total_s;
    o->frames = t->frames; o->tokens = t->tokens;
}
char *ee_transcribe_pcm(ee_engine *e, const float *x, int n, ee_timing *tm) {
    if (!e || (!x && n > 0) || n < 0) return NULL;
    pk_timing t; char *s = pk_run_transcribe(&e->m, e->threads, x, n, &t); copy_tm(tm, &t); return s;
}
char *ee_transcribe_wav(ee_engine *e, const char *path, ee_timing *tm, int *rc) {
    if (!e || !path) { if (rc) *rc = -1; return NULL; }
    pk_audio a; int r = pk_wav_read(path, &a);
    if (rc) *rc = r;
    if (r) return NULL;
    char *s = ee_transcribe_pcm(e, a.x, a.n, tm); free(a.x); return s;
}
void ee_free(void *p) { free(p); }

static void dict_tramp(const char *kind, int seg, const char *text, void *u) {
    ee_dictation *d = u; if (d->fn) d->fn(kind, seg, text, d->user);
}
ee_dictation *ee_dictation_new(ee_engine *e, ee_event_fn fn, void *user) {
    if (!e) return NULL;
    ee_dictation *d = calloc(1, sizeof *d); if (!d) return NULL;
    d->fn = fn; d->user = user; pk_dict_init(&d->d, &e->m, e->threads, dict_tramp, d);
    if (!d->d.seg) { free(d); return NULL; }
    return d;
}
void ee_dictation_push(ee_dictation *d, const float *x, int n) { if (d && x && n > 0) pk_dict_push(&d->d, x, n); }
void ee_dictation_step(ee_dictation *d) { if (d) pk_dict_step(&d->d); }
void ee_dictation_stop(ee_dictation *d) { if (d) pk_dict_stop(&d->d); }
void ee_dictation_reset(ee_dictation *d) { if (d) pk_dict_reset(&d->d); }
void ee_dictation_level(const ee_dictation *d, float *level01, int *speaking) {
    if (!d) { if (level01) *level01 = 0; if (speaking) *speaking = 0; return; }
    float l = (d->d.level_db + 60) / 60; if (l < 0) l = 0; if (l > 1) l = 1;
    if (level01) *level01 = l;
    if (speaking) *speaking = d->d.speaking;
}
void ee_dictation_free(ee_dictation *d) { if (!d) return; pk_dict_free(&d->d); free(d); }

ee_mic *ee_mic_open(char *err, int errlen) { return (ee_mic *)pk_mic_open(err, errlen); }
int  ee_mic_start(ee_mic *m) { return m ? pk_mic_start((pk_mic *)m) : -1; }
int  ee_mic_read(ee_mic *m, float *dst, int cap) { return m && dst && cap > 0 ? pk_mic_read((pk_mic *)m, dst, cap) : (m ? 0 : -1); }
void ee_mic_stop(ee_mic *m) { if (m) pk_mic_stop((pk_mic *)m); }
void ee_mic_close(ee_mic *m) { pk_mic_close((pk_mic *)m); }   /* NULL-safe already */
const char *ee_mic_describe(ee_mic *m) { return m ? pk_mic_describe((pk_mic *)m) : ""; }
unsigned ee_mic_gaps(const ee_mic *m) { return pk_mic_gaps((const pk_mic *)m); }
