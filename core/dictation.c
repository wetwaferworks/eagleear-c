/* Eagle Ear C core: streaming dictation. The logic below is NTSE
 * parakeet-c's (src/main.c at 9f49681), unchanged except that it is now
 * a library unit (pk_dict_*) and carries its own thread count. */
#include "dictation.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* Returns the text (malloc), or NULL when memory ran out (Eagle Ear C: the
 * process used to exit; now the transcription's buffers are freed and the
 * caller reports it). Allocation happens on this thread only, between
 * parallel jobs, so the pool is idle whenever the scope unwinds. */
char *pk_run_transcribe(const pk_model *m, int threads, const float *x, int n, pk_timing *tm) {
    pk_timing scratch, *volatile tmv = tm ? tm : &scratch;
    pk_pool_start(threads);
    pk_oom_scope sc; char *volatile s = NULL;
    pk_oom_enter(&sc);
    if (setjmp(sc.jb) == 0) { s = pk_transcribe(m, x, n, tmv); pk_oom_leave(&sc, 0); }
    else { pk_oom_leave(&sc, 1); s = NULL; memset(tmv, 0, sizeof *tmv); }
    pk_pool_stop();
    return s;
}

/* ------------------------------------------------------------ streaming dictation
 * Rolling segment: partials re-decode the open segment every hop; a segment
 * is finalized at a pause (>= pause_ms silence after speech) or when it gets
 * long (cut at the quietest 100 ms of its last few seconds). */
void pk_dict_init(pk_dict *d, const pk_model *m, int threads, pk_dict_emit_fn e, void *u) {
    memset(d, 0, sizeof *d);
    d->m = m; d->threads = threads; d->emit = e; d->u = u;
    d->cap = 60 * PK_SR; d->seg = malloc(sizeof(float) * d->cap);   /* callers check d->seg */
    d->noise_db = -60; d->level_db = -90;
    d->hop = PK_SR * 4 / 10;      /* partial every 0.4 s of new audio (adaptive, see dict_step) */
    d->pause = PK_SR * 7 / 10;    /* 0.7 s pause finalizes */
    d->maxlen = PK_SR * 12;       /* hard cap per segment (keeps partials < ~1 s) */
    d->preroll = PK_SR * 4 / 10;  /* keep 0.4 s before speech */
    d->tail = PK_SR * 3 / 10;     /* keep 0.3 s after speech */
    /* Eagle Ear C: clamp the tuning variables. atoi("0") made a partial every
     * 10 ms step; a huge value overflowed int (undefined behaviour). */
    const char *e1 = getenv("PARAKEET_HOP_MS");
    if (e1 && *e1) { long v = strtol(e1, NULL, 10); if (v < 100) v = 100; if (v > 10000) v = 10000; d->hop = (int)(v * PK_SR / 1000); }
    const char *e2 = getenv("PARAKEET_PAUSE_MS");
    if (e2 && *e2) { long v = strtol(e2, NULL, 10); if (v < 150) v = 150; if (v > 10000) v = 10000; d->pause = (int)(v * PK_SR / 1000); }
}
void pk_dict_reset(pk_dict *d) { d->speech_frames = 0; d->n = 0; d->last_dec_n = 0; d->speech = 0; d->last_speech_end = 0; free(d->partial); d->partial = NULL; d->fe = 0; d->fn = 0; }

static int is_filler(const char *s) {
    static const char *f[] = { "uh", "um", "uhm", "mm", "mhm", "hmm", "hm", "ah", "eh", "er", NULL };
    char w[16]; int n = 0;
    for (const char *c = s; *c; c++) { if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z')) { if (n < 15) w[n++] = (char)(*c | 32); } else if (*c != ' ' && *c != '.' && *c != ',' && *c != '?' && *c != '!') return 0; else if (*c == ' ' && n) return 0; }
    w[n] = 0; if (!n) return 0;
    for (int i = 0; f[i]; i++) if (!strcmp(w, f[i])) return 1;
    return 0;
}
static void dict_decode(pk_dict *d, int end, int final) {
    pk_timing tm;
    char *s = pk_run_transcribe(d->m, d->threads, d->seg, end, &tm);
    if (!s) {   /* Eagle Ear C: out of memory - say so, close the phrase, keep dictating */
        d->emit("ERROR", d->segid, "out of memory: this phrase could not be transcribed", d->u);
        d->last_dec_s = 0;
        if (final) { d->speech_frames = 0; d->emit("FINAL", d->segid, "", d->u); d->segid++; free(d->partial); d->partial = NULL; }
        return;
    }
    d->last = tm; d->last_dec_s = tm.total_s;
    if (final) {
        if (d->speech_frames < 10 || is_filler(s)) s[0] = 0;   /* < 0.2 s of speech or a lone "uh": drop */
        d->speech_frames = 0;
        d->emit("FINAL", d->segid, s, d->u);
        d->segid++;
        free(s); free(d->partial); d->partial = NULL;
    } else {
        if (!d->partial || strcmp(d->partial, s)) d->emit("PARTIAL", d->segid, s, d->u);
        free(d->partial); d->partial = s;
    }
    char st[200];
    snprintf(st, sizeof st, "audio=%.2f mel=%.3f enc=%.3f dec=%.3f total=%.3f rtf=%.3f final=%d",
             tm.audio_s, tm.mel_s, tm.enc_s, tm.dec_s, tm.total_s, tm.audio_s > 0 ? tm.total_s / tm.audio_s : 0, final);
    d->emit("STAT", d->segid, st, d->u);
}
static void dict_finalize(pk_dict *d, int end, int keep_speech) {
    if (end > d->n) end = d->n;
    if (end > PK_SR / 4) dict_decode(d, end, 1);
    else if (d->partial) { d->emit("FINAL", d->segid, "", d->u); d->segid++; free(d->partial); d->partial = NULL; }
    memmove(d->seg, d->seg + end, sizeof(float) * (d->n - end));
    d->n -= end; d->last_dec_n = 0;
    d->speech = keep_speech; d->last_speech_end = keep_speech ? d->n : 0;
}

void pk_dict_push(pk_dict *d, const float *x, int k) {
    for (int i = 0; i < k; i++) {
        if (d->n == d->cap) dict_finalize(d, d->n, 0);
        d->seg[d->n++] = x[i];
        d->fe += (double)x[i] * x[i];
        if (++d->fn == 320) { /* 20 ms frame */
            double db = 10 * log10(d->fe / 320 + 1e-12);
            d->fe = 0; d->fn = 0;
            if (db < d->noise_db) d->noise_db += (db - d->noise_db) * 0.3; else d->noise_db += (db - d->noise_db) * 0.005;
            if (d->noise_db < -80) d->noise_db = -80;
            double thr = d->noise_db + 10; if (thr < -50) thr = -50;
            d->level_db = (float)db;
            d->speaking = db > thr;
            if (d->speaking) { d->speech = 1; d->last_speech_end = d->n; d->speech_frames++; }
            else if (!d->speech && d->n > d->preroll) { /* trim leading silence */
                int drop = d->n - d->preroll;
                memmove(d->seg, d->seg + drop, sizeof(float) * d->preroll); d->n = d->preroll; d->last_dec_n = 0;
            }
            /* Eagle Ear C: the pause and length checks used to run only in
             * pk_dict_step, after a whole pushed chunk. When a decode made the
             * caller fall behind, one chunk could hold "pause + new speech",
             * the pause was never seen and two phrases merged. Checking at
             * every 20 ms frame makes the cut points depend on the audio only.
             * The cut end (last_speech_end + tail) does not depend on when the
             * check runs, so real-time callers get the same phrases as before. */
            if (d->speech && d->n - d->last_speech_end >= d->pause && d->n >= PK_SR * 8 / 10) {
                int end = d->last_speech_end + d->tail; if (end > d->n) end = d->n;
                dict_finalize(d, end, 0);
            } else if (d->speech && d->n >= d->maxlen) {
                int win = PK_SR / 10, lo = d->n - 5 * PK_SR, hi = d->n - PK_SR, cut = d->n - 2 * PK_SR; double best = 1e30;
                for (int s = lo; s + win <= hi; s += win / 4) { double e = 0; for (int j = 0; j < win; j++) e += (double)d->seg[s + j] * d->seg[s + j]; if (e < best) { best = e; cut = s + win / 2; } }
                dict_finalize(d, cut, 1);
            }
        }
    }
}
/* call after pushing; may run one decode */
void pk_dict_step(pk_dict *d) {
    if (!d->speech) return;
    if (d->n - d->last_speech_end >= d->pause && d->n >= PK_SR * 8 / 10) {
        int end = d->last_speech_end + d->tail; if (end > d->n) end = d->n;
        dict_finalize(d, end, 0);
        return;
    }
    if (d->n >= d->maxlen) {
        int win = PK_SR / 10, lo = d->n - 5 * PK_SR, hi = d->n - PK_SR, cut = d->n - 2 * PK_SR; double best = 1e30;
        for (int s = lo; s + win <= hi; s += win / 4) { double e = 0; for (int i = 0; i < win; i++) e += (double)d->seg[s + i] * d->seg[s + i]; if (e < best) { best = e; cut = s + win / 2; } }
        dict_finalize(d, cut, 1);
        return;
    }
    int hop = d->hop, adapt = (int)(d->last_dec_s * 1.25 * PK_SR); if (adapt > hop) hop = adapt; /* never queue up behind the CPU */
    if (d->n - d->last_dec_n >= hop && d->n >= PK_SR * 6 / 10) { d->last_dec_n = d->n; dict_decode(d, d->n, 0); }
}
void pk_dict_stop(pk_dict *d) {
    if (d->speech) { int end = d->last_speech_end + d->tail; if (end > d->n) end = d->n; dict_finalize(d, end, 0); }
    else if (d->partial) dict_finalize(d, 0, 0);
    pk_dict_reset(d);
}
void pk_dict_free(pk_dict *d) { free(d->seg); free(d->partial); memset(d, 0, sizeof *d); }
