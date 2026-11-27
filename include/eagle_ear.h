/* Eagle Ear C: public C ABI for the native Parakeet speech-to-text core.
 * Link eagle_ear_core.lib statically (define nothing) or use eagle_ear.dll
 * (define EE_USE_DLL). One engine per process is the supported pattern:
 * calls are made from one thread; the math pool lives only inside a call. */
#ifndef EAGLE_EAR_H
#define EAGLE_EAR_H
#ifdef __cplusplus
extern "C" {
#endif

#if defined(EE_BUILD_DLL)
#define EE_API __declspec(dllexport)
#elif defined(EE_USE_DLL)
#define EE_API __declspec(dllimport)
#else
#define EE_API
#endif

#define EE_VERSION_MAJOR 1
#define EE_VERSION_MINOR 0
#define EE_SAMPLE_RATE 16000

typedef struct ee_engine ee_engine;
typedef struct ee_dictation ee_dictation;
typedef struct ee_mic ee_mic;
typedef struct { double audio_s, mel_s, enc_s, dec_s, total_s; int frames, tokens; } ee_timing;

/* "1.0 (core: NTSE parakeet-c 9f49681)" */
EE_API const char *ee_version_string(void);
/* Threading: the core keeps process-wide state (its worker pool and the
 * tokenizer's piece types), so a process may have one engine, and only one
 * thread at a time may call ee_transcribe_* / ee_warm / ee_dictation_step /
 * ee_dictation_stop. The microphone functions may run on another thread.
 * Every function accepts NULL handles and then does nothing (or returns
 * NULL / 0 / -1). */

/* Model folder lookup: explicit arg, then EAGLE_EAR_MODEL, PARAKEET_MODEL,
 * then the first line of eagle-ear-model.txt next to the executable, then
 * models\parakeet-tdt-0.6b-v2. Writes the chosen path into buf. */
EE_API const char *ee_resolve_model_dir(const char *arg, char *buf, int cap);

/* threads <= 0: EAGLE_EAR_THREADS / PARAKEET_THREADS, else min(8, physical
 * cores the process may run on). Results do not depend on the thread count. */
EE_API ee_engine *ee_open(const char *model_dir, int threads, char *err, int errlen);
EE_API void ee_close(ee_engine *e);
EE_API int  ee_threads(const ee_engine *e);
EE_API const char *ee_model_info(const ee_engine *e);   /* "24L d1024 TDT vocab=1024 mel=128" */
EE_API void ee_warm(ee_engine *e);                        /* page in weights + a 1 s decode */

/* Text results are UTF-8, malloc'd by the library: release with ee_free.
 * NULL means bad arguments, an unreadable WAV (*rc != 0) or out of memory;
 * the engine stays usable. Dictation reports out of memory as an "ERROR"
 * event and closes the phrase. */
EE_API char *ee_transcribe_pcm(ee_engine *e, const float *pcm16k_mono, int n, ee_timing *tm);
/* WAV PCM 8/16/24/32 or float, any rate or channel count. NULL + *rc != 0 on error. */
EE_API char *ee_transcribe_wav(ee_engine *e, const char *path, ee_timing *tm, int *rc);
EE_API void  ee_free(void *p);

/* Streaming dictation. Events: PARTIAL seg text, FINAL seg text, STAT seg stats,
 * ERROR seg message. */
typedef void (*ee_event_fn)(const char *kind, int seg, const char *text, void *user);
EE_API ee_dictation *ee_dictation_new(ee_engine *e, ee_event_fn fn, void *user);
EE_API void ee_dictation_push(ee_dictation *d, const float *pcm16k_mono, int n);
EE_API void ee_dictation_step(ee_dictation *d);
EE_API void ee_dictation_stop(ee_dictation *d);
EE_API void ee_dictation_reset(ee_dictation *d);
EE_API void ee_dictation_level(const ee_dictation *d, float *level01, int *speaking);
EE_API void ee_dictation_free(ee_dictation *d);

/* WASAPI microphone (default endpoint, or PARAKEET_MIC=<part of name>). */
EE_API ee_mic *ee_mic_open(char *err, int errlen);
EE_API int  ee_mic_start(ee_mic *m);
EE_API int  ee_mic_read(ee_mic *m, float *dst, int cap);   /* 16 kHz mono floats; -1 = device removed or failed */
EE_API unsigned ee_mic_gaps(const ee_mic *m);              /* times audio was lost since start (reads too late) */
EE_API void ee_mic_stop(ee_mic *m);
EE_API void ee_mic_close(ee_mic *m);
EE_API const char *ee_mic_describe(ee_mic *m);

#ifdef __cplusplus
}
#endif
#endif
