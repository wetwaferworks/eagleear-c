/* eagle_ear_c.exe - Eagle Ear C, native Windows speech-to-text for NVIDIA
 * Parakeet models. Thin console front end over the core library (core/).
 * Derived from NTSE parakeet-c's src/main.c at 9f49681; the streaming
 * dictation engine now lives in core/dictation.c.
 *   eagle_ear_c.exe [--model DIR] [--threads N] [--timing] file.wav [...]
 *   eagle_ear_c.exe --mic [--seconds N]      live dictation in the console
 *   eagle_ear_c.exe --stdio                  line protocol for a GUI front end
 *   eagle_ear_c.exe --mic-test [N]           mic level test (no model needed)
 * The main thread does all I/O and decoding; a capture thread (core pk_cap)
 * fills a ring from the mic; the math pool is started and joined around each
 * decode (phase boundaries). No mutexes. */
#include "../core/pk.h"
#include "../core/dictation.h"
#include "../include/eagle_ear.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <conio.h>
#include <io.h>
#include <fcntl.h>
static void sleep_ms(int ms) { Sleep(ms); }
#else
#include <unistd.h>
#include <poll.h>
static void sleep_ms(int ms) { usleep(ms * 1000); }
#endif

static int g_threads = 0;
static int default_threads(void) { return pk_default_threads(); }   /* min(8, usable physical cores) */
static char *run_transcribe(const pk_model *m, const float *x, int n, pk_timing *tm) {
    return pk_run_transcribe(m, g_threads, x, n, tm);
}
typedef pk_dict dict;
#define dict_init(d, m, e, u) pk_dict_init(d, m, g_threads, e, u)
#define dict_reset pk_dict_reset
#define dict_push pk_dict_push
#define dict_step pk_dict_step
#define dict_stop pk_dict_stop

/* ------------------------------------------------------------ stdin polling (single thread) */
static char g_in[8192]; static int g_inn;
static int g_bom_checked;
static int poll_line(char *out, int cap) {
    for (;;) {
        /* Eagle Ear C: a .NET or PowerShell client may start its stdin with a
         * UTF-8 BOM; it made the first command (usually PING) unknown */
        if (!g_bom_checked && g_inn >= 3) {
            g_bom_checked = 1;
            if ((unsigned char)g_in[0] == 0xEF && (unsigned char)g_in[1] == 0xBB && (unsigned char)g_in[2] == 0xBF) { memmove(g_in, g_in + 3, g_inn - 3); g_inn -= 3; }
        }
        for (int i = 0; i < g_inn; i++) if (g_in[i] == '\n') {
            int l = i; if (l && g_in[l - 1] == '\r') l--;
            if (l >= cap) l = cap - 1;
            memcpy(out, g_in, l); out[l] = 0;
            memmove(g_in, g_in + i + 1, g_inn - i - 1); g_inn -= i + 1;
            return 1;
        }
        if (g_inn >= (int)sizeof g_in - 1) g_inn = 0;
#ifdef _WIN32
        HANDLE h = GetStdHandle(STD_INPUT_HANDLE); DWORD avail = 0, got = 0;
        DWORD type = GetFileType(h);
        if (type == FILE_TYPE_PIPE) {
            if (!PeekNamedPipe(h, NULL, 0, NULL, &avail, NULL)) return -1; /* pipe closed */
            if (!avail) return 0;
            DWORD want = (DWORD)(sizeof g_in - 1 - g_inn); if (avail < want) want = avail;
            if (!ReadFile(h, g_in + g_inn, want, &got, NULL) || !got) return -1;
            g_inn += got;
        } else if (type == FILE_TYPE_CHAR) {
            if (!_kbhit()) return 0;
            if (!fgets(g_in + g_inn, sizeof g_in - g_inn, stdin)) return -1;
            g_inn += (int)strlen(g_in + g_inn);
        } else {
            if (!fgets(g_in + g_inn, sizeof g_in - g_inn, stdin)) return -1;
            g_inn += (int)strlen(g_in + g_inn);
        }
#else
        struct pollfd p = { 0, POLLIN, 0 };
        if (poll(&p, 1, 0) <= 0) return 0;
        ssize_t r = read(0, g_in + g_inn, sizeof g_in - 1 - g_inn);
        if (r <= 0) return -1;
        g_inn += (int)r;
#endif
    }
}


/* ------------------------------------------------------------ output helpers */
static void out_line(const char *kind, const char *text) {
    fputs(kind, stdout);
    if (text) { fputc(' ', stdout); for (const char *c = text; *c; c++) fputc((*c == '\n' || *c == '\r') ? ' ' : *c, stdout); }
    fputc('\n', stdout); fflush(stdout);
}
static void emit_stdio(const char *kind, int segid, const char *text, void *u) {
    (void)u;
    if (!strcmp(kind, "ERROR")) { out_line("ERR", text); return; }   /* Eagle Ear C: out of memory during a decode */
    char head[64]; snprintf(head, sizeof head, "%s %d", kind, segid); out_line(head, text);
}

static void warm_pages(const pk_model *m) { pk_prefetch(m->st.base, m->st.size); }

static const char *find_model_dir(const char *arg, char *buf, int cap) {
    return ee_resolve_model_dir(arg, buf, cap);   /* --model, EAGLE_EAR_MODEL, PARAKEET_MODEL, eagle-ear-model.txt, models\ */
}

/* ------------------------------------------------------------ modes */
static int mode_stdio(pk_model *m) {
    dict d; dict_init(&d, m, emit_stdio, NULL);
    char err[512]; pk_cap *cap = NULL; int rec = 0; unsigned lost_told = 0;
    float *buf = malloc(sizeof(float) * PK_SR * 4);
    if (!d.seg || !buf) { out_line("ERR", "out of memory"); pk_dict_free(&d); free(buf); return 3; }
    char line[4096]; double last_level = 0; int warned_zero = 0, nonzero = 0, zero_n = 0;
    pk_audio sim = { NULL, 0 }; int sim_pos = 0; double sim_t0 = 0;
    {   /* warm up: page in weights and run a short decode so the first click is fast */
        double t0 = pk_now(); warm_pages(m);
        float *z = calloc(PK_SR, sizeof(float)); pk_timing tm; free(run_transcribe(m, z, PK_SR, &tm)); free(z);
        char info[256]; snprintf(info, sizeof info, "model=%dL d%d %s vocab=%d threads=%d warm=%.2fs",
                                 m->n_layers, m->d_model, m->is_tdt == 1 ? "TDT" : m->is_tdt == 2 ? "CTC" : "RNNT", m->vocab, g_threads, pk_now() - t0);
        out_line("READY", info);
    }
    for (;;) {
        int r = poll_line(line, sizeof line);
        if (r < 0) break;
        if (r > 0) {
            if (!strcmp(line, "QUIT")) break;
            else if (!strcmp(line, "PING")) out_line("PONG", NULL);
            else if (!strcmp(line, "START")) {
                if (rec) { out_line("ERR", "already recording"); continue; }
                if (!cap && !(cap = pk_cap_new(30, err, sizeof err))) { out_line("ERR", err); continue; }
                dict_reset(&d);
                if (pk_cap_start(cap, err, sizeof err)) { out_line("ERR", err); continue; }
                lost_told = 0;
                rec = 1; warned_zero = 0; nonzero = 0; zero_n = 0; out_line("REC", err);
            } else if (!strcmp(line, "STOP") || !strcmp(line, "CANCEL")) {
                if (rec == 2) { rec = 0; if (line[0] == 'S') dict_stop(&d); else dict_reset(&d); }
                else if (rec) {
                    pk_cap_stop(cap);   /* the capture thread drains the endpoint into the ring first */
                    int k; while ((k = pk_cap_read(cap, buf, PK_SR * 4)) > 0) if (line[0] == 'S') dict_push(&d, buf, k);
                    rec = 0;
                    if (line[0] == 'S') dict_stop(&d); else dict_reset(&d);
                }
                out_line("DONE", NULL);
            } else if (!strncmp(line, "SIMFILE ", 8)) {   /* test hook: replay a WAV as if it were the mic */
                free(sim.x); sim.x = NULL;
                if (pk_wav_read(line + 8, &sim)) { sim.x = NULL; out_line("ERR", "cannot read wav"); continue; }
                dict_reset(&d); sim_pos = 0; sim_t0 = pk_now(); rec = 2; out_line("REC", "simulated mic (WAV replay)");
            } else if (!strncmp(line, "FILE ", 5)) {
                pk_audio a; if (pk_wav_read(line + 5, &a)) { out_line("ERR", "cannot read wav"); continue; }
                pk_timing tm; char *s = run_transcribe(m, a.x, a.n, &tm); free(a.x);
                if (!s) { out_line("ERR", "out of memory"); continue; }
                out_line("RESULT", s); free(s);
                char st[160]; snprintf(st, sizeof st, "-1 audio=%.2f total=%.3f rtf=%.3f", tm.audio_s, tm.total_s, tm.total_s / (tm.audio_s + 1e-9)); out_line("STAT", st);
            } else out_line("ERR", "unknown command");
        }
        if (rec == 2) {   /* WAV replay at real-time pace, then silence until STOP */
            int due = (int)((pk_now() - sim_t0) * PK_SR);
            if (due > sim_pos) {
                int real_end = due < sim.n ? due : sim.n;
                if (real_end > sim_pos) { dict_push(&d, sim.x + sim_pos, real_end - sim_pos); sim_pos = real_end; }
                static const float z[320];
                while (due - sim_pos >= 320) { dict_push(&d, z, 320); sim_pos += 320; }
                dict_step(&d);
            }
            double now = pk_now();
            if (now - last_level > 0.08) { char lv[64]; float l = (d.level_db + 60) / 60; if (l < 0) l = 0; if (l > 1) l = 1; snprintf(lv, sizeof lv, "%.3f %d", l, d.speaking); out_line("LEVEL", lv); last_level = now; }
            sleep_ms(10);
        } else if (rec) {
            /* Eagle Ear C: read everything the capture thread queued while the last
             * decode ran (it used to sit in the 2 s WASAPI buffer and overflow) */
            int k, got = 0;
            while ((k = pk_cap_read(cap, buf, PK_SR * 4)) > 0) {
                got = 1;
                if (!warned_zero) { for (int i = 0; i < k; i++) if (buf[i] != 0.f) { nonzero = 1; break; } zero_n += k;
                    if (!nonzero && zero_n > 2 * PK_SR) { char w[700]; snprintf(w, sizeof w, "mic sends pure digital silence: %s. If you are talking, check that device (NVIDIA Broadcast source/mute) or set PARAKEET_MIC to another mic", err); out_line("WARN", w); warned_zero = 1; } }
                dict_push(&d, buf, k);
            }
            if (k < 0) {   /* device unplugged or disabled */
                out_line("ERR", "the microphone was disconnected or disabled");
                dict_stop(&d); rec = 0; out_line("DONE", NULL);
            } else if (got) dict_step(&d);
            if (rec) { unsigned lost = pk_cap_lost_audio(cap); if (lost > lost_told) { out_line("WARN", "some audio was lost (the decoder fell more than 30 s behind)"); lost_told = lost; } }
            double now = pk_now();
            if (now - last_level > 0.08) {
                char lv[64]; float l = (d.level_db + 60) / 60; if (l < 0) l = 0; if (l > 1) l = 1;
                snprintf(lv, sizeof lv, "%.3f %d", l, d.speaking); out_line("LEVEL", lv); last_level = now;
            }
            sleep_ms(10);
        } else sleep_ms(15);
    }
    pk_cap_free(cap);
    free(buf);
    return 0;
}

static double g_t0;
static void emit_timed(const char *kind, int segid, const char *text, void *u) {
    (void)u; printf("%7.2fs %s %d %s\n", pk_now() - g_t0, kind, segid, text); fflush(stdout);
}
/* feed a WAV through the live dictation path at real-time pace (mic stand-in) */
static int mode_stream_test(pk_model *m, const char *path) {
    pk_audio a; if (pk_wav_read(path, &a)) { fprintf(stderr, "cannot read %s\n", path); return 2; }
    warm_pages(m);
    dict d; dict_init(&d, m, emit_timed, NULL);
    if (!d.seg) { fprintf(stderr, "out of memory\n"); free(a.x); return 3; }
    int chunk = PK_SR / 50, pos = 0; g_t0 = pk_now();
    while (pos < a.n) {
        double due = (double)pos / PK_SR;            /* audio time already delivered */
        while (pk_now() - g_t0 < due) sleep_ms(2);
        int k = a.n - pos < chunk ? a.n - pos : chunk;
        dict_push(&d, a.x + pos, k); pos += k; dict_step(&d);
    }
    printf("%7.2fs END-OF-AUDIO (%.2fs)\n", pk_now() - g_t0, a.n / (double)PK_SR);
    dict_stop(&d);
    printf("%7.2fs DONE\n", pk_now() - g_t0);
    free(a.x); return 0;
}

static void emit_console(const char *kind, int segid, const char *text, void *u) {
    (void)segid; int *timing = u;
    if (!strcmp(kind, "PARTIAL")) { fprintf(stderr, "\r\x1b[2K  ... %s", text); fflush(stderr); }
    else if (!strcmp(kind, "FINAL")) { fprintf(stderr, "\r\x1b[2K"); if (*text) { printf("%s\n", text); fflush(stdout); } }
    else if (!strcmp(kind, "STAT") && *timing) fprintf(stderr, "\r\x1b[2K  [%s]\n", text);
    else if (!strcmp(kind, "ERROR")) fprintf(stderr, "\r\x1b[2K  error: %s\n", text);
}
/* ------------------------------------------------------------ console stop key (--mic)
 * Eagle Ear C fix. The NTSE loop stopped on the first poll_line() != 0, so
 * (a) any key-down already waiting in the console buffer (for example the
 * Enter that launched the program), read through _kbhit + fgets, and
 * (b) an input that is not an interactive console (NUL, a closed or empty
 * pipe: fgets returns EOF = -1) both ended dictation at once, before a word
 * was spoken. Now: the console buffer is flushed when recording starts, only
 * a fresh Enter key-down stops (read as raw key events), end of input no
 * longer stops, and Ctrl+C / Ctrl+Break / closing the console finalize the
 * open phrase instead of killing the process. */
static volatile LONG g_stop_req;
static int g_stop_mode;   /* 1 console keys, 2 lines on a pipe/file, 0 no input */
static int g_stop_legacy; /* --enter-test --legacy: the old NTSE behaviour, for the regression test */
#ifdef _WIN32
static HANDLE g_conin;
static BOOL WINAPI on_console_ctrl(DWORD type) {
    (void)type; InterlockedExchange(&g_stop_req, 1); return TRUE;   /* finalize, then exit normally */
}
#endif
static void stop_key_init(int legacy) {
    g_stop_legacy = legacy; g_stop_req = 0;
    if (legacy) return;
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE); DWORD mode;
    if (h && h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode)) { g_conin = h; FlushConsoleInputBuffer(h); g_stop_mode = 1; }
    else g_stop_mode = (h && h != INVALID_HANDLE_VALUE && GetFileType(h) == FILE_TYPE_PIPE) ? 2 : 0;
    SetConsoleCtrlHandler(on_console_ctrl, TRUE);
#else
    g_stop_mode = 2;
#endif
}
static int stop_key_pressed(void) {
    char line[256];
    if (g_stop_legacy) return poll_line(line, sizeof line) != 0;
    if (g_stop_req) return 1;
#ifdef _WIN32
    if (g_stop_mode == 1) {
        DWORD n = 0;
        while (GetNumberOfConsoleInputEvents(g_conin, &n) && n) {
            INPUT_RECORD r; DWORD got = 0;
            if (!ReadConsoleInputW(g_conin, &r, 1, &got) || !got) return 0;
            if (r.EventType == KEY_EVENT && r.Event.KeyEvent.bKeyDown && r.Event.KeyEvent.wVirtualKeyCode == VK_RETURN) return 1;
        }
        return 0;
    }
#endif
    if (g_stop_mode == 2) {
        int r = poll_line(line, sizeof line);
        if (r < 0) { g_stop_mode = 0; return 0; }   /* end of input: keep listening (Ctrl+C or --seconds stop) */
        return r > 0;
    }
    return 0;
}
/* --enter-test SECS [--legacy]: the --mic stop logic without mic or model (regression test) */
static int mode_enter_test(double seconds, int legacy) {
    stop_key_init(legacy);
    double t0 = pk_now();
    while (pk_now() - t0 < seconds) {
        if (stop_key_pressed()) { printf("STOPPED after %.2fs (%s)\n", pk_now() - t0, legacy ? "legacy" : "fixed"); fflush(stdout); return 0; }
        sleep_ms(10);
    }
    printf("NO-STOP after %.2fs (%s)\n", pk_now() - t0, legacy ? "legacy" : "fixed"); fflush(stdout);
    return 0;
}

/* Eagle Ear C: the mic is read by a capture thread (pk_cap) into a 30 s ring.
 * Reading it here between decodes lost audio whenever a decode outlasted the
 * 2 s WASAPI buffer, and the dictation stitched the pieces together. */
static int mode_mic(pk_model *m, double seconds, int timing) {
    char msg[512]; pk_cap *cap = pk_cap_new(30, msg, sizeof msg);
    if (!cap || pk_cap_open(cap, msg, sizeof msg)) { fprintf(stderr, "mic: %s\n", msg); pk_cap_free(cap); return 2; }
    fprintf(stderr, "mic: %s\nSpeak. Press Enter or Ctrl+C to stop.\n", msg);
    warm_pages(m);
    dict d; dict_init(&d, m, emit_console, &timing);
    float *buf = malloc(sizeof(float) * PK_SR * 4);
    if (!d.seg || !buf) { fprintf(stderr, "out of memory\n"); pk_dict_free(&d); free(buf); pk_cap_free(cap); return 3; }
    stop_key_init(0);   /* after warm-up: keys pressed before "Speak." are discarded */
    if (pk_cap_start(cap, msg, sizeof msg)) { fprintf(stderr, "mic: %s\n", msg); pk_dict_free(&d); free(buf); pk_cap_free(cap); return 2; }
    double t0 = pk_now(); int rc = 0;
    for (;;) {
        int k, got = 0;
        while ((k = pk_cap_read(cap, buf, PK_SR * 4)) > 0) { dict_push(&d, buf, k); got = 1; }
        if (k < 0) { fprintf(stderr, "\r\x1b[2Kmic: the microphone was disconnected or disabled\n"); rc = 2; break; }
        if (got) dict_step(&d);
        if (seconds > 0 && pk_now() - t0 >= seconds) break;
        if (stop_key_pressed()) break;
        sleep_ms(10);
    }
    pk_cap_stop(cap);
    { int k; while ((k = pk_cap_read(cap, buf, PK_SR * 4)) > 0) dict_push(&d, buf, k); }
    dict_stop(&d);
    unsigned lost = pk_cap_lost_audio(cap);
    if (lost) fprintf(stderr, "note: audio was lost %u time(s) (the decoder fell far behind)\n", lost);
    pk_cap_free(cap); pk_dict_free(&d); free(buf);
    return rc;
}
static int g_save;
static int mode_mic_test(double seconds) {
    char err[256]; pk_mic *mic = pk_mic_open(err, sizeof err);
    if (!mic) { fprintf(stderr, "mic: %s\n", err); return 2; }
    printf("mic: %s\n", pk_mic_describe(mic));
    int cap = (int)(seconds * PK_SR) + PK_SR, n = 0; float *all = malloc(sizeof(float) * cap);
    pk_mic_start(mic); double t0 = pk_now(), next = 0.1; int from = 0; double peak_all = 0;
    while (pk_now() - t0 < seconds) {
        int k = pk_mic_read(mic, all + n, cap - n); if (k > 0) n += k;   /* -1: device lost */
        if (pk_now() - t0 >= next && n > from) {
            double e = 0, pk = 0; for (int i = from; i < n; i++) { e += all[i] * all[i]; if (fabs(all[i]) > pk) pk = fabs(all[i]); }
            double db = 10 * log10(e / (n - from) + 1e-12); if (pk > peak_all) peak_all = pk;
            int bars = (int)((db + 70) / 2); if (bars < 0) bars = 0; if (bars > 35) bars = 35;
            printf("%5.1fs %6.1f dBFS peak %.3f |%.*s\n", pk_now() - t0, db, pk, bars, "###################################");
            from = n; next += 0.1;
        }
        sleep_ms(10);
    }
    pk_mic_stop(mic); pk_mic_close(mic);
    double e = 0; for (int i = 0; i < n; i++) e += all[i] * all[i];
    printf("captured %d samples (%.2fs at 16 kHz), rms %.1f dBFS, peak %.3f\n", n, n / (double)PK_SR, 10 * log10(e / (n + 1) + 1e-12), peak_all);
    if (g_save) { pk_wav_write16("mic-test.wav", all, n); printf("wrote mic-test.wav\n"); }
    free(all); return n > 0 ? 0 : 1;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    HANDLE ho = GetStdHandle(STD_ERROR_HANDLE); DWORD mode;
    if (GetConsoleMode(ho, &mode)) SetConsoleMode(ho, mode | 0x0004);
#endif
    const char *model_arg = NULL; int stdio_mode = 0, mic = 0, mictest = 0, timing = 0, bench = 0; double secs = 0; const char *stream_file = NULL;
    const char *files[64]; int nf = 0; double enter_test = 0; int legacy = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--model") && i + 1 < argc) model_arg = argv[++i];
        else if (!strcmp(argv[i], "--threads") && i + 1 < argc) g_threads = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--stdio")) stdio_mode = 1;
        else if (!strcmp(argv[i], "--mic")) mic = 1;
        else if (!strcmp(argv[i], "--mic-test")) { mictest = 1; if (i + 1 < argc && argv[i + 1][0] != '-') secs = atof(argv[++i]); }
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) secs = atof(argv[++i]);
        else if (!strcmp(argv[i], "--timing")) timing = 1;
        else if (!strcmp(argv[i], "--save")) g_save = 1;
        else if (!strcmp(argv[i], "--mic-list")) return pk_mic_list() ? 2 : 0;
        else if (!strcmp(argv[i], "--bench") && i + 1 < argc) bench = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--stream-test") && i + 1 < argc) stream_file = argv[++i];
        else if (!strcmp(argv[i], "--enter-test") && i + 1 < argc) enter_test = atof(argv[++i]);
        else if (!strcmp(argv[i], "--legacy")) legacy = 1;
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            printf("eagle_ear_c %s: native C speech-to-text for NVIDIA Parakeet TDT/CTC models\n"
                   "  eagle_ear_c [--model DIR] [--threads N] [--timing] [--bench N] file.wav ...\n"
                   "  eagle_ear_c --mic [--seconds N]   live dictation, partials on stderr, finals on stdout; Enter or Ctrl+C stops\n"
                   "  eagle_ear_c --stdio               GUI protocol (START/STOP/CANCEL/FILE path/SIMFILE path/PING/QUIT)\n"
                   "  eagle_ear_c --mic-test [N] [--save] mic level test (--save writes mic-test.wav)\n"
                   "  eagle_ear_c --stream-test f.wav   replay a WAV through the live dictation path in real time\n"
                   "  eagle_ear_c --mic-list            list microphones\n"
                   "  eagle_ear_c --version\n"
                   "model: --model DIR, else EAGLE_EAR_MODEL, PARAKEET_MODEL, eagle-ear-model.txt next to the exe, models\\parakeet-tdt-0.6b-v2\n"
                   "threads: --threads N, else EAGLE_EAR_THREADS / PARAKEET_THREADS, else min(8, physical cores in use)\n"
                   "env: PARAKEET_MIC=<name part>, PARAKEET_HOP_MS, PARAKEET_PAUSE_MS, PARAKEET_MIC_ROLE=communications\n", ee_version_string());
            return 0;
        } else if (!strcmp(argv[i], "--version")) { printf("eagle_ear_c %s\n", ee_version_string()); return 0; }
        else if (nf < 64) files[nf++] = argv[i];
    }
    if (g_threads <= 0 && getenv("EAGLE_EAR_THREADS")) g_threads = atoi(getenv("EAGLE_EAR_THREADS"));
    if (g_threads <= 0 && getenv("PARAKEET_THREADS")) g_threads = atoi(getenv("PARAKEET_THREADS"));
    if (g_threads <= 0) g_threads = default_threads();
    if (enter_test > 0) return mode_enter_test(enter_test, legacy);
    if (mictest) return mode_mic_test(secs > 0 ? secs : 5);
    char mbuf[1024]; const char *dir = find_model_dir(model_arg, mbuf, sizeof mbuf);
    pk_model m; double t0 = pk_now();
    int lrc = pk_model_load(&m, dir);
    if (lrc == PK_ERR_NOMEM) { if (stdio_mode) out_line("ERR", "out of memory loading the model"); fprintf(stderr, "not enough memory to load the model from %s\n", dir); return 3; }
    if (lrc) { if (stdio_mode) out_line("ERR", "model load failed"); fprintf(stderr, "cannot load model from %s\n", dir); return 2; }
    if (timing) fprintf(stderr, "model: %s  %d layers d%d heads %d ff %d %s vocab %d mel %d  (%.3fs)\n", dir, m.n_layers, m.d_model, m.n_heads, m.d_ff,
                        m.is_tdt == 1 ? "TDT" : m.is_tdt == 2 ? "CTC" : "RNNT", m.vocab, m.mel.nmel, pk_now() - t0);
    if (stdio_mode) return mode_stdio(&m);
    if (stream_file) return mode_stream_test(&m, stream_file);
    if (mic) return mode_mic(&m, secs, timing);
    if (!nf) { fprintf(stderr, "usage: parakeet-c file.wav | --mic | --stdio | --help\n"); return 1; }
    int rc_all = 0;
    for (int i = 0; i < nf; i++) {
        pk_audio a; if (pk_wav_read(files[i], &a)) { fprintf(stderr, "cannot read %s (WAV PCM/float only)\n", files[i]); continue; }
        int reps = bench > 0 ? bench : 1;
        for (int r = 0; r < reps; r++) {
            pk_timing tm; char *s = run_transcribe(&m, a.x, a.n, &tm);
            if (!s) { fprintf(stderr, "%s: out of memory\n", files[i]); rc_all = 3; break; }
            if (r == reps - 1) { printf("%s\n", s); fflush(stdout); }
            if (timing || bench) fprintf(stderr, "[%s] audio %.2fs  mel %.3f  enc %.3f  dec %.3f  total %.3fs  RTF %.3f  frames %d tokens %d threads %d\n",
                                         files[i], tm.audio_s, tm.mel_s, tm.enc_s, tm.dec_s, tm.total_s, tm.total_s / tm.audio_s, tm.frames, tm.tokens, g_threads);
            free(s);
        }
        free(a.x);
    }
    pk_model_free(&m);
    return rc_all;
}
