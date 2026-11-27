/* Eagle Ear C core: streaming dictation (rolling segment, energy VAD).
 * Moved verbatim out of NTSE parakeet-c's main.c so both the console
 * front end and a native GUI can link it. Single caller thread; the math
 * pool is started and joined around every decode (phase boundaries). */
#ifndef EE_DICTATION_H
#define EE_DICTATION_H
#include "pk.h"

typedef void (*pk_dict_emit_fn)(const char *kind, int segid, const char *text, void *u);
typedef struct {
    const pk_model *m;
    int threads;
    float *seg; int n, cap;
    int last_dec_n, speech, last_speech_end, speech_frames;
    double noise_db, fe; int fn;
    int segid; char *partial;
    float level_db; int speaking;
    int hop, pause, maxlen, preroll, tail;
    pk_dict_emit_fn emit; void *u;
    pk_timing last;
    double last_dec_s;
} pk_dict;

/* pool start -> pk_transcribe -> pool join (one phase) */
char *pk_run_transcribe(const pk_model *m, int threads, const float *x, int n, pk_timing *tm);

void pk_dict_init(pk_dict *d, const pk_model *m, int threads, pk_dict_emit_fn e, void *u);
void pk_dict_reset(pk_dict *d);
void pk_dict_push(pk_dict *d, const float *x, int k);   /* append 16 kHz mono samples */
void pk_dict_step(pk_dict *d);                          /* may run one decode, emits PARTIAL/FINAL/STAT */
void pk_dict_stop(pk_dict *d);                          /* finalize what is open, then reset */
void pk_dict_free(pk_dict *d);
#endif
