/* Eagle Ear C: the desktop app (EagleEar-C.exe).
 *
 * A native Win32 C front end over eagle_ear_core.lib: no console window, a
 * tray icon, and a small dark always-on-top dictation bar modelled on the
 * Eagle Ear widget (see docs/GUI-TARGET.md). Built /SUBSYSTEM:WINDOWS with
 * the static CRT; imports only Windows system DLLs.
 *
 * Threads: the UI thread owns every window; one engine thread owns the
 * model, the microphone and the dictation state. UI -> engine commands go
 * through a single-producer/single-consumer ring (Interlocked indices plus
 * an auto-reset event, no mutex); engine -> UI events are PostMessage'd
 * with heap strings the UI frees.
 *
 * Copyright (c) 2026 Wet Wafer Works. MIT License. */
#define COBJMACROS
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <richedit.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <stdio.h>
#include <stdarg.h>
#include <wctype.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../include/eagle_ear.h"
#include "ee_style.h"
#include "resource.h"

/* ------------------------------------------------------------ GDI+ flat API (gdiplus.dll, part of Windows) */
typedef struct { UINT32 GdiplusVersion; void *DebugEventCallback; BOOL SuppressBackgroundThread; BOOL SuppressExternalCodecs; } GpStartupInput;
typedef void GpGraphics; typedef void GpBrush; typedef void GpPen; typedef void GpPath;
int WINAPI GdiplusStartup(ULONG_PTR *token, const GpStartupInput *in, void *out);
void WINAPI GdiplusShutdown(ULONG_PTR token);
int WINAPI GdipCreateFromHDC(HDC hdc, GpGraphics **g);
int WINAPI GdipDeleteGraphics(GpGraphics *g);
int WINAPI GdipSetSmoothingMode(GpGraphics *g, int mode);
int WINAPI GdipCreateSolidFill(DWORD argb, GpBrush **b);
int WINAPI GdipDeleteBrush(GpBrush *b);
int WINAPI GdipFillEllipse(GpGraphics *g, GpBrush *b, float x, float y, float w, float h);
int WINAPI GdipCreatePen1(DWORD argb, float width, int unit, GpPen **p);
int WINAPI GdipDeletePen(GpPen *p);
int WINAPI GdipDrawEllipse(GpGraphics *g, GpPen *p, float x, float y, float w, float h);
int WINAPI GdipCreatePath(int fillmode, GpPath **p);
int WINAPI GdipDeletePath(GpPath *p);
int WINAPI GdipAddPathArc(GpPath *p, float x, float y, float w, float h, float start, float sweep);
int WINAPI GdipClosePathFigure(GpPath *p);
int WINAPI GdipFillPath(GpGraphics *g, GpBrush *b, GpPath *p);
int WINAPI GdipDrawPath(GpGraphics *g, GpPen *pen, GpPath *p);
#define GP_AA 4
#define GP_UNIT_PIXEL 2

/* ------------------------------------------------------------ palette (Eagle Ear widget) */
#define RGBX(h) RGB(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)
#define ARGB(a, h) ((DWORD)(a) << 24 | (DWORD)(h))
#define C_BORDER   0x2a2f3c
#define C_BG       0x171a21
#define C_TEXT_BG  0x1f232d
#define C_FG       0xe6e8ee
#define C_MUTED    0x8a90a0
#define C_DIM      0x5d6375
#define C_HOVER_BG 0x262b37
#define C_ACCENT   0x7aa2f7
#define C_GREEN    0x8bd5a0
#define C_AMBER    0xf2c46d
#define C_RED      0xf7606c
#define C_RED_HOVER 0xff7883
#define C_RED_REC  0xef4b5a
#define C_GRAY_DISC 0x454c5e

/* ------------------------------------------------------------ messages, ids */
#define WM_EE_EVENT  (WM_APP + 1)
#define WM_EE_TRAY   (WM_APP + 2)
#define WM_EE_REMOTE (WM_APP + 3)
enum { EVT_LOADING = 1, EVT_READY, EVT_LOADFAIL, EVT_UNLOADED, EVT_REC, EVT_PARTIAL, EVT_FINAL, EVT_DONE, EVT_LEVEL, EVT_ERR, EVT_NOAUDIO, EVT_FAIL };
enum { RC_SHOW = 1, RC_HIDE, RC_TOGGLE, RC_RECORD, RC_QUIT };
enum { T_ANIM = 1, T_PTT, T_TYPED, T_PASTEWATCH, T_FLASH, T_SAVE };
enum { HK_MAIN = 1 };
enum {
    ID_MIC_DEFAULT = 100, ID_MIC_FIRST = 101, ID_MIC_LAST = 160,
    ID_PAUSE_FIRST = 200, ID_OPAC_FIRST = 220,
    ID_AUTOCOPY = 300, ID_FRESH, ID_CTRLV, ID_SHOWHK, ID_PARTIALS, ID_TOPMOST,
    ID_LOAD, ID_UNLOAD, ID_MODELDIR, ID_COPYALL, ID_CLEAR, ID_RESTORE, ID_OPENCFG, ID_README,
    ID_HIDE, ID_QUIT, ID_SHOW, ID_RECORD, ID_HOTKEYINFO, ID_ABOUT,
    ID_CUT, ID_COPY, ID_PASTE, ID_SELALL
};
static const double k_pauses[] = { 0.3, 0.5, 0.7, 1.0, 1.5 };
static const int k_opac[] = { 100, 97, 90, 80, 70 };

/* ------------------------------------------------------------ config (%APPDATA%\EagleEarC\config.ini) */
typedef struct {
    int x, y, w, h;           /* 96-dpi units; x/y in screen pixels (-1 = default placement) */
    int autocopy, punct_strip, leet, altcaps, topmost, show_on_hotkey, clear_on_return, paste_detect, live_partials;
    int opacity;              /* percent */
    int pause_ms;             /* PARAKEET_PAUSE_MS for the dictation (core default 700) */
    int threads;              /* 0 = auto */
    int partial_ms;           /* PARAKEET_HOP_MS: live text cadence (widget: 800) */
    int clip_history;         /* 1 = auto-copies go into Win+V history too */
    int font_pt;
    wchar_t mic[256];         /* "" = Windows default */
    wchar_t model[MAX_PATH];  /* "" = lookup */
} config;
static config g_cfg;
static wchar_t g_cfg_dir[MAX_PATH], g_cfg_path[MAX_PATH], g_log_path[MAX_PATH];

static int ini_int(const wchar_t *k, int def) { return (int)GetPrivateProfileIntW(L"EagleEarC", k, def, g_cfg_path); }
static void ini_put_int(const wchar_t *k, int v) { wchar_t b[32]; swprintf(b, 32, L"%d", v); WritePrivateProfileStringW(L"EagleEarC", k, b, g_cfg_path); }
static void cfg_load(void) {
    wchar_t ad[MAX_PATH];
    if (!GetEnvironmentVariableW(L"APPDATA", ad, MAX_PATH)) wcscpy(ad, L".");
    swprintf(g_cfg_dir, MAX_PATH, L"%ls\\EagleEarC", ad);
    CreateDirectoryW(g_cfg_dir, NULL);
    swprintf(g_cfg_path, MAX_PATH, L"%ls\\config.ini", g_cfg_dir);
    swprintf(g_log_path, MAX_PATH, L"%ls\\eagle-ear-c.log", g_cfg_dir);
    config *c = &g_cfg;
    c->x = ini_int(L"x", -1); c->y = ini_int(L"y", -1);
    c->w = ini_int(L"width", 800); c->h = ini_int(L"height", 165);
    c->autocopy = ini_int(L"autocopy", 1); c->punct_strip = ini_int(L"punct_strip", 1);
    c->leet = ini_int(L"leet", 0); c->altcaps = ini_int(L"altcaps", 0);
    c->topmost = ini_int(L"topmost", 1); c->show_on_hotkey = ini_int(L"show_on_hotkey", 1);
    c->clear_on_return = ini_int(L"clear_on_return", 1); c->paste_detect = ini_int(L"paste_detect", 1);
    c->live_partials = ini_int(L"live_partials", 1); c->opacity = ini_int(L"opacity", 97);
    c->pause_ms = ini_int(L"pause_ms", 700); c->threads = ini_int(L"threads", 0);
    c->partial_ms = ini_int(L"partial_ms", 800); c->clip_history = ini_int(L"clip_history", 0);
    if (c->partial_ms < 200 || c->partial_ms > 5000) c->partial_ms = 800;
    c->font_pt = ini_int(L"font_size", 11);
    GetPrivateProfileStringW(L"EagleEarC", L"mic", L"", c->mic, 256, g_cfg_path);
    GetPrivateProfileStringW(L"EagleEarC", L"model", L"", c->model, MAX_PATH, g_cfg_path);
    if (c->w < 420) c->w = 420;
    if (c->h < 110) c->h = 110;
    if (c->opacity < 30 || c->opacity > 100) c->opacity = 97;
    if (c->pause_ms < 150 || c->pause_ms > 5000) c->pause_ms = 700;
    if (c->font_pt < 8 || c->font_pt > 28) c->font_pt = 11;
}
static void cfg_save(void) {
    config *c = &g_cfg;
    ini_put_int(L"x", c->x); ini_put_int(L"y", c->y); ini_put_int(L"width", c->w); ini_put_int(L"height", c->h);
    ini_put_int(L"autocopy", c->autocopy); ini_put_int(L"punct_strip", c->punct_strip); ini_put_int(L"leet", c->leet);
    ini_put_int(L"altcaps", c->altcaps); ini_put_int(L"topmost", c->topmost); ini_put_int(L"show_on_hotkey", c->show_on_hotkey);
    ini_put_int(L"clear_on_return", c->clear_on_return); ini_put_int(L"paste_detect", c->paste_detect);
    ini_put_int(L"live_partials", c->live_partials); ini_put_int(L"opacity", c->opacity); ini_put_int(L"pause_ms", c->pause_ms);
    ini_put_int(L"threads", c->threads); ini_put_int(L"partial_ms", c->partial_ms); ini_put_int(L"clip_history", c->clip_history); ini_put_int(L"font_size", c->font_pt);
    WritePrivateProfileStringW(L"EagleEarC", L"mic", c->mic, g_cfg_path);
    WritePrivateProfileStringW(L"EagleEarC", L"model", c->model, g_cfg_path);
}

/* small log next to the config: start-up, model load, errors. Never transcripts. */
static void logf_(const char *fmt, ...) {
    HANDLE h = CreateFileW(g_log_path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER sz; if (GetFileSizeEx(h, &sz) && sz.QuadPart > (1 << 20)) { CloseHandle(h); h = CreateFileW(g_log_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); if (h == INVALID_HANDLE_VALUE) return; }
    char b[1200]; SYSTEMTIME t; GetLocalTime(&t);
    int n = snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); n += vsnprintf(b + n, sizeof b - n - 3, fmt, ap); va_end(ap);
    if (n > (int)sizeof b - 3) n = (int)sizeof b - 3;
    b[n++] = '\r'; b[n++] = '\n';
    DWORD w; WriteFile(h, b, n, &w, NULL); CloseHandle(h);
}

static char *w2u(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = malloc(n > 0 ? n : 1); if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else *s = 0; return s;
}
static wchar_t *u2w(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, NULL, 0);
    wchar_t *w = malloc(sizeof(wchar_t) * (n > 0 ? n : 1)); if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, w, n); else *w = 0; return w;
}

/* ------------------------------------------------------------ engine thread */
enum { CMD_START = 1, CMD_STOP, CMD_CANCEL, CMD_LOAD, CMD_UNLOAD, CMD_SETMIC, CMD_SETPAUSE, CMD_QUIT };
typedef struct { int cmd, arg; wchar_t s[MAX_PATH]; } ecmd;
#define QN 32
static ecmd g_q[QN];
static volatile LONG g_qh, g_qt;          /* head: engine reads; tail: UI writes */
static HANDLE g_wake, g_engine_thread;
static HWND g_hwnd;

static void cmd_push(int cmd, int arg, const wchar_t *s) {
    LONG t = InterlockedCompareExchange(&g_qt, 0, 0), h = InterlockedCompareExchange(&g_qh, 0, 0);
    if ((t + 1) % QN == h) return;           /* full: drop (UI never sends 32 commands unanswered) */
    g_q[t].cmd = cmd; g_q[t].arg = arg; g_q[t].s[0] = 0;
    if (s) { wcsncpy(g_q[t].s, s, MAX_PATH - 1); g_q[t].s[MAX_PATH - 1] = 0; }
    InterlockedExchange(&g_qt, (t + 1) % QN);
    SetEvent(g_wake);
}
static int cmd_pop(ecmd *out) {
    LONG h = InterlockedCompareExchange(&g_qh, 0, 0), t = InterlockedCompareExchange(&g_qt, 0, 0);
    if (h == t) return 0;
    *out = g_q[h];
    InterlockedExchange(&g_qh, (h + 1) % QN);
    return 1;
}
static void post_ev(int kind, const char *text) {
    wchar_t *w = text ? u2w(text) : NULL;
    if (!g_hwnd || !PostMessageW(g_hwnd, WM_EE_EVENT, kind, (LPARAM)w)) free(w);
}
static void on_dict_event(const char *kind, int seg, const char *text, void *user) {
    (void)seg; (void)user;
    if (!strcmp(kind, "PARTIAL")) post_ev(EVT_PARTIAL, text);
    else if (!strcmp(kind, "FINAL")) post_ev(EVT_FINAL, text);
    else if (!strcmp(kind, "ERROR")) { logf_("decode error: %s", text); post_ev(EVT_FAIL, text); }   /* out of memory during a decode */
}

/* ------------------------------------------------------------ capture thread
 * Review fix: the engine thread used to read the microphone between decodes.
 * A partial or final decode that took longer than the 2 s WASAPI buffer (we
 * measured 7 s decodes on the loaded workstation) silently lost audio, and
 * the dictation stitched the remaining pieces together. The capture thread
 * owns the mic (opened on this thread, so its COM apartment is its own) and
 * copies audio into a 30 s single-producer/single-consumer ring every 10 ms,
 * whatever the engine is doing. Coordination is Interlocked + events only. */
enum { CAP_NONE, CAP_START, CAP_STOP, CAP_CLOSE, CAP_QUIT };
#define RING_N (16000 * 30)
static float g_ring[RING_N];
static volatile LONG64 g_ring_w, g_ring_r;    /* total samples written / read */
static volatile LONG g_cap_req, g_cap_rc, g_cap_lost, g_cap_overflow;
static HANDLE g_cap_wake, g_cap_ack, g_cap_thread;
static char g_cap_msg[512];                    /* error or mic description, valid after the ack */

static void ring_reset(void) { InterlockedExchange64(&g_ring_r, InterlockedCompareExchange64(&g_ring_w, 0, 0)); }
static void ring_write(const float *x, int n) {   /* capture thread only */
    LONG64 w = InterlockedCompareExchange64(&g_ring_w, 0, 0), r = InterlockedCompareExchange64(&g_ring_r, 0, 0);
    LONG64 room = RING_N - (w - r);
    if (n > room) { InterlockedIncrement(&g_cap_overflow); n = (int)room; }   /* engine 30 s behind: drop the newest */
    for (int i = 0; i < n; i++) g_ring[(w + i) % RING_N] = x[i];
    InterlockedExchange64(&g_ring_w, w + n);      /* full barrier: samples before index */
}
static int ring_read(float *dst, int cap) {        /* engine thread only */
    LONG64 w = InterlockedCompareExchange64(&g_ring_w, 0, 0), r = InterlockedCompareExchange64(&g_ring_r, 0, 0);
    int n = (int)(w - r < cap ? w - r : cap);
    for (int i = 0; i < n; i++) dst[i] = g_ring[(r + i) % RING_N];
    InterlockedExchange64(&g_ring_r, r + n);
    return n;
}
static int cap_call(int req) {                     /* engine thread: blocking request to the capture thread */
    InterlockedExchange(&g_cap_req, req); SetEvent(g_cap_wake);
    WaitForSingleObject(g_cap_ack, INFINITE);
    return (int)InterlockedCompareExchange(&g_cap_rc, 0, 0);
}
static DWORD WINAPI capture_main(LPVOID arg) {
    (void)arg;
    ee_mic *mic = NULL; int running = 0; float *tmp = malloc(sizeof(float) * 16000 * 4);
    if (!tmp) snprintf(g_cap_msg, sizeof g_cap_msg, "out of memory");
    for (;;) {
        int req = (int)InterlockedExchange(&g_cap_req, CAP_NONE);
        if (req != CAP_NONE) {
            LONG rc = 0;
            if (req == CAP_START && !running && !tmp) rc = -1;
            else if (req == CAP_START && !running) {
                if (!mic) mic = ee_mic_open(g_cap_msg, sizeof g_cap_msg);
                if (!mic) rc = -1;
                else if (ee_mic_start(mic)) { snprintf(g_cap_msg, sizeof g_cap_msg, "microphone would not start"); ee_mic_close(mic); mic = NULL; rc = -1; }
                else { running = 1; InterlockedExchange(&g_cap_lost, 0); InterlockedExchange(&g_cap_overflow, 0); snprintf(g_cap_msg, sizeof g_cap_msg, "%s", ee_mic_describe(mic)); }
            } else if (req == CAP_STOP || req == CAP_CLOSE || req == CAP_QUIT) {
                if (running) { int k; while ((k = ee_mic_read(mic, tmp, 16000 * 4)) > 0) ring_write(tmp, k); ee_mic_stop(mic); running = 0; }
                if (req != CAP_STOP && mic) { ee_mic_close(mic); mic = NULL; }
            }
            InterlockedExchange(&g_cap_rc, rc);
            SetEvent(g_cap_ack);
            if (req == CAP_QUIT) { free(tmp); return 0; }
        }
        if (running) {
            int k = ee_mic_read(mic, tmp, 16000 * 4);
            if (k > 0) ring_write(tmp, k);
            else if (k < 0) { ee_mic_stop(mic); running = 0; ee_mic_close(mic); mic = NULL; InterlockedExchange(&g_cap_lost, 1); SetEvent(g_wake); }
        }
        WaitForSingleObject(g_cap_wake, running ? 10 : INFINITE);
    }
}

static DWORD WINAPI engine_main(LPVOID arg) {
    (void)arg;
    ee_engine *e = NULL; ee_dictation *d = NULL;
    int rec = 0, want_load = 1, want_start = 0, start_load_tried = 0, rebuild_dict = 0;
    wchar_t model_w[MAX_PATH]; wcscpy(model_w, g_cfg.model);
    const int cap = 16000 * 4; float *buf = malloc(sizeof(float) * cap);
    double last_level = 0, rec_t0 = 0, heard = 0; LARGE_INTEGER f, c; QueryPerformanceFrequency(&f);
    #define NOW() (QueryPerformanceCounter(&c), (double)c.QuadPart / (double)f.QuadPart)
    char err[512];
    for (;;) {
        if (want_load && !e) {
            want_load = 0;
            char *mu = w2u(model_w), dir[1024];
            /* configured folder, else EAGLE_EAR_MODEL / PARAKEET_MODEL, eagle-ear-model.txt
             * next to the exe, models\parakeet-tdt-0.6b-v2 (no machine-specific default) */
            ee_resolve_model_dir(*mu ? mu : NULL, dir, sizeof dir);
            free(mu);
            post_ev(EVT_LOADING, dir);
            double t0 = NOW();
            logf_("loading model %s", dir);
            e = ee_open(dir, g_cfg.threads, err, sizeof err);
            if (!e) { logf_("model load failed: %s", err); post_ev(EVT_LOADFAIL, err); }
            else {
                ee_warm(e);
                d = ee_dictation_new(e, on_dict_event, NULL);
                char info[300]; snprintf(info, sizeof info, "%s, %d threads, loaded in %.1f s", ee_model_info(e), ee_threads(e), NOW() - t0);
                logf_("model ready: %s", info);
                post_ev(EVT_READY, info);
            }
        }
        ecmd cm;
        while (cmd_pop(&cm)) {
            switch (cm.cmd) {
            case CMD_START: if (!rec) want_start = 1; break;
            case CMD_STOP: case CMD_CANCEL:
                want_start = 0; start_load_tried = 0;
                if (rec) {
                    int k;
                    cap_call(CAP_STOP);   /* the capture thread drains the endpoint into the ring first */
                    while ((k = ring_read(buf, cap)) > 0) if (cm.cmd == CMD_STOP) ee_dictation_push(d, buf, k);
                    rec = 0;
                    if (cm.cmd == CMD_STOP) ee_dictation_stop(d); else ee_dictation_reset(d);
                }
                post_ev(EVT_DONE, NULL);
                if (rebuild_dict && e) { ee_dictation_free(d); d = ee_dictation_new(e, on_dict_event, NULL); rebuild_dict = 0; }
                break;
            case CMD_LOAD:
                if (cm.s[0] || cm.arg) {   /* new model folder: drop the loaded one */
                    if (rec) { cap_call(CAP_STOP); rec = 0; post_ev(EVT_DONE, NULL); }
                    if (d) { ee_dictation_free(d); d = NULL; }
                    if (e) { ee_close(e); e = NULL; }
                    wcscpy(model_w, cm.s);
                }
                if (!e) want_load = 1;
                break;
            case CMD_UNLOAD:
                if (rec) { cap_call(CAP_STOP); rec = 0; ee_dictation_reset(d); post_ev(EVT_DONE, NULL); }
                if (d) { ee_dictation_free(d); d = NULL; }
                if (e) { ee_close(e); e = NULL; logf_("model unloaded"); }
                cap_call(CAP_CLOSE);
                post_ev(EVT_UNLOADED, NULL);
                break;
            case CMD_SETMIC: {
                if (rec) { int k; cap_call(CAP_STOP); while ((k = ring_read(buf, cap)) > 0) ee_dictation_push(d, buf, k); rec = 0; ee_dictation_stop(d); post_ev(EVT_DONE, NULL); }
                cap_call(CAP_CLOSE);   /* the next start opens the newly chosen device (on the capture thread) */
                char *u = w2u(cm.s); _putenv_s("PARAKEET_MIC", u); free(u);
                break; }
            case CMD_SETPAUSE: {
                char b[32]; snprintf(b, sizeof b, "%d", cm.arg); _putenv_s("PARAKEET_PAUSE_MS", b);
                if (e && !rec) { ee_dictation_free(d); d = ee_dictation_new(e, on_dict_event, NULL); } else rebuild_dict = 1;
                break; }
            case CMD_QUIT:
                cap_call(CAP_QUIT);
                if (d) ee_dictation_free(d);
                if (e) ee_close(e);
                free(buf);
                return 0;
            }
        }
        if (want_start) {
            if (!e) {   /* model not loaded (unloaded or failed): load once, then start or give up */
                if (!start_load_tried) { start_load_tried = 1; want_load = 1; continue; }
                want_start = 0; start_load_tried = 0;
            } else {
                want_start = 0; start_load_tried = 0;
                ee_dictation_reset(d);
                ring_reset();
                if (cap_call(CAP_START)) { logf_("mic: %s", g_cap_msg); post_ev(EVT_ERR, g_cap_msg); post_ev(EVT_DONE, NULL); }
                else { rec = 1; rec_t0 = NOW(); heard = 0; post_ev(EVT_REC, g_cap_msg); }
            }
        }
        if (rec) {
            int k = ring_read(buf, cap);
            if (k > 0) {
                for (int i = 0; i < k && !heard; i++) if (buf[i] != 0.f) heard = 1;
                ee_dictation_push(d, buf, k); ee_dictation_step(d);
            }
            if (InterlockedCompareExchange(&g_cap_lost, 0, 0)) {   /* device unplugged or disabled */
                while ((k = ring_read(buf, cap)) > 0) ee_dictation_push(d, buf, k);
                ee_dictation_stop(d); rec = 0;
                post_ev(EVT_ERR, "the microphone was disconnected or disabled"); post_ev(EVT_DONE, NULL);
                continue;
            }
            double now = NOW();
            if (now - last_level >= 0.08) {
                float lv = 0; int sp = 0; ee_dictation_level(d, &lv, &sp);
                int packed = (int)(lv * 1000.f) | (sp ? 0x10000 : 0);
                PostMessageW(g_hwnd, WM_EE_EVENT, EVT_LEVEL, (LPARAM)packed);   /* small int, not a pointer */
                last_level = now;
            }
            if (!heard && now - rec_t0 > 3.0) { heard = 1; post_ev(EVT_NOAUDIO, NULL); }   /* one warning per take */
            WaitForSingleObject(g_wake, 10);
        } else WaitForSingleObject(g_wake, want_load ? 0 : INFINITE);
    }
}

/* ------------------------------------------------------------ UI state */
enum { M_UNLOADED, M_LOADING, M_READY, M_FAILED };
static HINSTANCE g_inst;
static HWND g_edit;
static WNDPROC g_edit_proc;
static ULONG_PTR g_gdip;
static UINT g_dpi = 96, WM_TASKBARCREATED;
static HFONT g_f_ui, g_f_small, g_f_glyph, g_f_mic;
static HICON g_ic_app, g_ic_ready, g_ic_rec, g_ic_load, g_ic_off;
static int g_model = M_UNLOADED, g_rec, g_stopping, g_start_pending, g_hotkey_ok, g_tray_ok;
static float g_level; static int g_speaking;
static wchar_t g_mic_desc[256], g_status_err[400], g_flash[64], g_model_info[300];
static COLORREF g_flash_col;
static int g_partial_len;      /* chars of the grey partial (0 = none) */
static int g_partial_start = -1; static wchar_t g_partial_txt[4100];   /* where it is and what it says */
static int g_prog;             /* >0 while the app itself edits the box */
static int g_alt_k;            /* aLtCaPs running letter counter for this message */
/* clear-on-return */
static int g_copied, g_left, g_pasted, g_edited, g_cv_down;
static HWND g_fg_at_copy;
static wchar_t *g_restore;     /* last cleared message */
static int g_restore_alt_k;
/* pointer */
static int g_hover = -1, g_press = -1, g_tracking, g_ptt_started, g_press_was_rec;
static POINT g_press_pt; static DWORD g_press_t;
static double g_anim_t0;
static wchar_t g_mic_names[ID_MIC_LAST - ID_MIC_FIRST + 1][256]; static int g_mic_count;
static wchar_t g_exe_dir[MAX_PATH];

static int S(int v) { return MulDiv(v, (int)g_dpi, 96); }
static double now_s(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart; }

/* ------------------------------------------------------------ layout: hit targets */
enum { HT_MIC = 0, HT_T_PUNCT, HT_T_LEET, HT_T_ALT, HT_COPY, HT_CLEAR, HT_GEAR, HT_MIN, HT_CLOSE, HT_N };
static RECT g_rc[HT_N];
static int g_mic_cx, g_mic_cy, g_mic_r;
static RECT g_edit_rc, g_status_rc;

static void layout(HWND h) {
    RECT r; GetClientRect(h, &r);
    int W = r.right, H = r.bottom, left = S(132);
    g_mic_r = S(34); g_mic_cx = S(66); g_mic_cy = H / 2;
    SetRect(&g_rc[HT_MIC], g_mic_cx - g_mic_r - S(6), g_mic_cy - g_mic_r - S(6), g_mic_cx + g_mic_r + S(6), g_mic_cy + g_mic_r + S(6));
    int top = S(8), bh = S(26), x = W - S(10);
    static const int order[] = { HT_CLOSE, HT_MIN, HT_GEAR, HT_CLEAR, HT_COPY };
    for (int i = 0; i < 5; i++) { x -= S(28); SetRect(&g_rc[order[i]], x, top, x + S(26), top + bh); x -= S(2); }
    /* text toggles to the left of the icons */
    HDC dc = GetDC(h); HFONT of = SelectObject(dc, g_f_small);
    static const wchar_t *lbl[] = { L"No punct", L"Leet", L"aLtCaPs" };
    int tx = x - S(8);
    for (int i = 2; i >= 0; i--) {
        SIZE sz; GetTextExtentPoint32W(dc, lbl[i], (int)wcslen(lbl[i]), &sz);
        int w = sz.cx + S(18); tx -= w;
        SetRect(&g_rc[HT_T_PUNCT + i], tx, top + S(2), tx + w, top + bh - S(2)); tx -= S(4);
    }
    SelectObject(dc, of); ReleaseDC(h, dc);
    SetRect(&g_status_rc, left + S(14), top, tx - S(8), top + bh);
    SetRect(&g_edit_rc, left, top + bh + S(6), W - S(12), H - S(12));
    if (g_edit) MoveWindow(g_edit, g_edit_rc.left + S(10), g_edit_rc.top + S(6), g_edit_rc.right - g_edit_rc.left - S(14), g_edit_rc.bottom - g_edit_rc.top - S(10), TRUE);
}
static int hit_item(int x, int y) {
    POINT p = { x, y };
    int dx = x - g_mic_cx, dy = y - g_mic_cy;
    if (dx * dx + dy * dy <= (g_mic_r + S(6)) * (g_mic_r + S(6))) return HT_MIC;
    for (int i = 1; i < HT_N; i++) if (PtInRect(&g_rc[i], p)) return i;
    return -1;
}

/* ------------------------------------------------------------ fonts */
static int font_exists_cb_found;
static int CALLBACK font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD t, LPARAM p) { (void)lf; (void)tm; (void)t; (void)p; font_exists_cb_found = 1; return 0; }
static int font_exists(const wchar_t *face) {
    LOGFONTW lf = { 0 }; lf.lfCharSet = DEFAULT_CHARSET; wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    HDC dc = GetDC(NULL); font_exists_cb_found = 0; EnumFontFamiliesExW(dc, &lf, font_cb, 0, 0); ReleaseDC(NULL, dc);
    return font_exists_cb_found;
}
static HFONT mkfont(const wchar_t *face, int px, int weight) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}
static void make_fonts(void) {
    HFONT old[] = { g_f_ui, g_f_small, g_f_glyph, g_f_mic };
    const wchar_t *gf = font_exists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    g_f_ui = mkfont(L"Segoe UI", 13, FW_NORMAL);
    g_f_small = mkfont(L"Segoe UI", 12, FW_NORMAL);
    g_f_glyph = mkfont(gf, 13, FW_NORMAL);
    g_f_mic = mkfont(gf, 26, FW_NORMAL);
    for (int i = 0; i < 4; i++) if (old[i]) DeleteObject(old[i]);
}

/* ------------------------------------------------------------ rich edit helpers */
static int re_len(void) { GETTEXTLENGTHEX gl = { GTL_NUMCHARS | GTL_PRECISE, 1200 }; return (int)SendMessageW(g_edit, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0); }
static void re_set_default_format(void) {
    CHARFORMAT2W cf; memset(&cf, 0, sizeof cf); cf.cbSize = sizeof cf;
    cf.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE | CFM_CHARSET; cf.crTextColor = RGBX(C_FG);
    cf.yHeight = g_cfg.font_pt * 20; cf.bCharSet = DEFAULT_CHARSET; wcscpy(cf.szFaceName, L"Segoe UI");
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
}
/* replace [from, to) with text in colour; keeps the user's caret unless it was at the end */
static void re_replace(int from, int to, const wchar_t *text, COLORREF col) {
    g_prog++;
    CHARRANGE old; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&old);
    int n = re_len(), at_end = old.cpMin >= n || (to == n && old.cpMin >= from);
    SendMessageW(g_edit, WM_SETREDRAW, FALSE, 0);
    CHARRANGE cr = { from, to }; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    CHARFORMAT2W cf; memset(&cf, 0, sizeof cf); cf.cbSize = sizeof cf; cf.dwMask = CFM_COLOR; cf.crTextColor = col;
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    SendMessageW(g_edit, EM_REPLACESEL, FALSE, (LPARAM)text);
    n = re_len();
    CHARRANGE cr2 = { n, n };
    if (!at_end && old.cpMin >= to) {   /* the user's caret was after the replaced range: shift it */
        int dlt = (int)wcslen(text) - (to - from); old.cpMin += dlt; old.cpMax += dlt;
    }
    if (at_end) SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr2); else SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&old);
    SendMessageW(g_edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_edit, NULL, TRUE);
    if (at_end) SendMessageW(g_edit, WM_VSCROLL, SB_BOTTOM, 0);
    g_prog--;
}
/* the box text with one char per character position (paragraphs as \r) */
static wchar_t *re_raw(int *len) {
    int n = re_len();
    wchar_t *t = malloc(sizeof(wchar_t) * (n + 1));
    GETTEXTEX gt; memset(&gt, 0, sizeof gt); gt.cb = (DWORD)((n + 1) * sizeof(wchar_t)); gt.flags = GT_DEFAULT; gt.codepage = 1200;
    int got = (int)SendMessageW(g_edit, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)t);
    t[got < 0 ? 0 : got > n ? n : got] = 0; if (len) *len = (int)wcslen(t);
    return t;
}
/* Review fix: the partial used to be "the last g_partial_len chars", so text
 * typed after it while listening was overwritten by the next partial. Now
 * its position is tracked and re-found if the user edited around it. */
static int partial_where(void) {
    if (!g_partial_len) return -1;
    int n; wchar_t *t = re_raw(&n); int at = -1;
    if (g_partial_start >= 0 && g_partial_start + g_partial_len <= n && !wcsncmp(t + g_partial_start, g_partial_txt, g_partial_len)) at = g_partial_start;
    else { for (wchar_t *p = t; (p = wcsstr(p, g_partial_txt)) != NULL; p++) at = (int)(p - t); }
    free(t);
    return at;
}
/* text for copying: the partial left out, line breaks as CRLF (the raw text has lone CRs) */
static wchar_t *re_text(int drop_partial) {
    int n; wchar_t *t = re_raw(&n);
    int ps = drop_partial ? partial_where() : -1;
    wchar_t *o = malloc(sizeof(wchar_t) * (2 * n + 1)); int w = 0;
    for (int i = 0; i < n; i++) {
        if (ps >= 0 && i >= ps && i < ps + g_partial_len) continue;
        if (t[i] == L'\r') { o[w++] = L'\r'; if (i + 1 >= n || t[i + 1] != L'\n') o[w++] = L'\n'; }
        else o[w++] = t[i];
    }
    o[w] = 0; free(t);
    return o;
}
static wchar_t *trim_dup(const wchar_t *s) {
    while (*s && iswspace(*s)) s++;
    size_t n = wcslen(s); while (n && iswspace(s[n - 1])) n--;
    wchar_t *o = malloc(sizeof(wchar_t) * (n + 1)); memcpy(o, s, n * sizeof(wchar_t)); o[n] = 0; return o;
}

/* ------------------------------------------------------------ status / flash */
static void flash(const wchar_t *msg, DWORD col) {
    wcsncpy(g_flash, msg, 63); g_flash[63] = 0; g_flash_col = RGBX(col);
    SetTimer(g_hwnd, T_FLASH, 1600, NULL); InvalidateRect(g_hwnd, &g_status_rc, FALSE);
}

/* ------------------------------------------------------------ clipboard */
static int clip_set(const wchar_t *t, int auto_copy) {
    size_t n = wcslen(t);
    for (int tries = 0; tries < 5; tries++) {
        if (OpenClipboard(g_hwnd)) {
            EmptyClipboard();
            HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t)); int ok = 0;
            if (g) { wchar_t *p = GlobalLock(g); memcpy(p, t, (n + 1) * sizeof(wchar_t)); GlobalUnlock(g); ok = SetClipboardData(CF_UNICODETEXT, g) != NULL; if (!ok) GlobalFree(g); }
            if (ok && auto_copy && !g_cfg.clip_history) {
                /* Review fix: every phrase re-copies the growing message, which filled
                 * Win+V history with near-duplicates. Documented opt-out format: */
                static UINT fmt; if (!fmt) fmt = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
                HGLOBAL z = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
                if (z) { *(DWORD *)GlobalLock(z) = 0; GlobalUnlock(z); if (!SetClipboardData(fmt, z)) GlobalFree(z); }
            }
            CloseClipboard(); return ok;
        }
        Sleep(15);
    }
    return 0;
}
static void paste_watch_update(void);
static void copy_message(int user) {
    wchar_t *t = re_text(1), *s = trim_dup(t); free(t);
    if (!*s) { if (user) flash(L"Nothing to copy", C_MUTED); free(s); return; }
    if (clip_set(s, !user)) {
        flash(L"Copied", C_GREEN);
        g_copied = 1; g_pasted = 0; g_left = 0; g_edited = 0; g_fg_at_copy = GetForegroundWindow();
        g_cv_down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState('V') & 0x8000);
    } else flash(L"Not copied (clipboard busy)", C_AMBER);
    free(s);
    paste_watch_update();
}

/* ------------------------------------------------------------ the message box */
static void clear_box(int keep_restore) {
    wchar_t *t = re_text(1), *s = trim_dup(t); free(t);
    if (keep_restore && *s) { free(g_restore); g_restore = s; g_restore_alt_k = g_alt_k; } else free(s);
    g_prog++; SetWindowTextW(g_edit, L""); re_set_default_format(); g_prog--;
    g_partial_len = 0; g_partial_start = -1; g_alt_k = 0;
    g_copied = g_left = g_pasted = g_edited = 0; paste_watch_update();
    InvalidateRect(g_edit, NULL, TRUE);
}
static void restore_box(void) {
    if (!g_restore) { flash(L"Nothing to restore", C_MUTED); return; }
    wchar_t *t = re_text(1), *cur = trim_dup(t); free(t);
    if (*cur) { free(cur); flash(L"Clear the box first", C_MUTED); return; }
    free(cur);
    g_prog++; SetWindowTextW(g_edit, L""); re_set_default_format(); g_prog--;
    g_partial_len = 0; g_partial_start = -1; re_replace(0, 0, g_restore, RGBX(C_FG)); g_alt_k = g_restore_alt_k;
    flash(L"Restored", C_ACCENT);
}
/* a new take: if the last message was copied and then used elsewhere, start fresh */
static void fresh_if_returned(void) {
    if (!g_cfg.clear_on_return || !g_copied || g_edited) return;
    HWND fg = GetForegroundWindow();
    if (fg != g_hwnd && fg != g_fg_at_copy && fg) g_left = 1;
    if (g_left || g_pasted) clear_box(1);
}
static void insert_text(const wchar_t *raw, int final) {
    if (!final && !g_cfg.live_partials) return;
    wchar_t styled[4096]; int k = g_alt_k;
    ee_style_text(raw, styled, 4096, g_cfg.punct_strip, g_cfg.leet, g_cfg.altcaps, &k);
    int base = partial_where();
    if (base < 0) { g_partial_len = 0; base = re_len(); }   /* none, or the user deleted it: append */
    int to = base + g_partial_len;
    wchar_t buf[4100]; buf[0] = 0;
    if (*styled) {
        /* separator: a space after earlier text, unless it already ends in whitespace */
        int need_sp = 0;
        if (base > 0) {
            TEXTRANGEW tr; wchar_t last[2] = { 0 }; tr.chrg.cpMin = base - 1; tr.chrg.cpMax = base; tr.lpstrText = last;
            SendMessageW(g_edit, EM_GETTEXTRANGE, 0, (LPARAM)&tr); need_sp = !iswspace(last[0]);
        }
        swprintf(buf, 4100, L"%ls%ls", need_sp ? L" " : L"", styled);
    }
    re_replace(base, to, buf, RGBX(final ? C_FG : C_DIM));
    if (final || !*buf) { g_partial_len = 0; g_partial_start = -1; if (final) g_alt_k = k; }
    else { g_partial_len = (int)wcslen(buf); g_partial_start = base; wcscpy(g_partial_txt, buf); }
}

/* ------------------------------------------------------------ Ctrl+V watch (only while a copied message waits) */
static void paste_watch_update(void) {
    int want = g_cfg.paste_detect && g_cfg.clear_on_return && g_copied && !g_pasted && !g_edited;
    if (want) SetTimer(g_hwnd, T_PASTEWATCH, 48, NULL); else KillTimer(g_hwnd, T_PASTEWATCH);
}
static void paste_watch_tick(void) {
    HWND fg = GetForegroundWindow();
    if (fg && fg != g_hwnd && fg != g_fg_at_copy) g_left = 1;
    int down = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState('V') & 0x8000);
    if (down && !g_cv_down && fg != g_hwnd) {
        g_pasted = 1; paste_watch_update();
        if (g_rec) {   /* pasted while still talking: finish the take, start the next message fresh */
            g_stopping = 1; cmd_push(CMD_STOP, 0, NULL);
        }
    }
    g_cv_down = down;
}

/* ------------------------------------------------------------ tray */
static void tray_update(int add) {
    NOTIFYICONDATAW nd; memset(&nd, 0, sizeof nd); nd.cbSize = sizeof nd; nd.hWnd = g_hwnd; nd.uID = 1;
    nd.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE; nd.uCallbackMessage = WM_EE_TRAY;
    const wchar_t *st;
    if (g_rec) { nd.hIcon = g_ic_rec; st = L"listening"; }
    else if (g_model == M_READY) { nd.hIcon = g_ic_ready; st = L"ready (Ctrl+Alt+Space)"; }
    else if (g_model == M_LOADING) { nd.hIcon = g_ic_load; st = L"loading model"; }
    else if (g_model == M_FAILED) { nd.hIcon = g_ic_off; st = L"model not loaded"; }
    else { nd.hIcon = g_ic_off; st = L"model unloaded"; }
    swprintf(nd.szTip, 128, L"Eagle Ear C: %ls", st);
    if (add) { g_tray_ok = Shell_NotifyIconW(NIM_ADD, &nd); }
    else if (!Shell_NotifyIconW(NIM_MODIFY, &nd)) g_tray_ok = Shell_NotifyIconW(NIM_ADD, &nd);
}
static void tray_remove(void) {
    NOTIFYICONDATAW nd; memset(&nd, 0, sizeof nd); nd.cbSize = sizeof nd; nd.hWnd = g_hwnd; nd.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nd);
}

/* ------------------------------------------------------------ window show/hide */
static void apply_topmost(void) {
    SetWindowPos(g_hwnd, g_cfg.topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
static void apply_opacity(void) { SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_cfg.opacity * 255 / 100), LWA_ALPHA); }
static void show_widget(int activate) {
    if (activate) { ShowWindow(g_hwnd, SW_SHOW); SetForegroundWindow(g_hwnd); SetFocus(g_edit); }
    else ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
    apply_topmost();
}
static void hide_widget(void) { ShowWindow(g_hwnd, SW_HIDE); }

/* ------------------------------------------------------------ recording control */
static void start_rec(void) {
    if (g_rec || g_start_pending) return;
    fresh_if_returned();
    g_status_err[0] = 0;
    g_start_pending = 1;
    cmd_push(CMD_START, 0, NULL);
    if (g_model != M_READY) { g_model = M_LOADING; flash(L"Loading model, then listening", C_AMBER); }
    SetTimer(g_hwnd, T_ANIM, 33, NULL);
    InvalidateRect(g_hwnd, NULL, FALSE);
}
static void stop_rec(void) {
    if (g_start_pending && !g_rec) { g_start_pending = 0; cmd_push(CMD_CANCEL, 0, NULL); InvalidateRect(g_hwnd, NULL, FALSE); return; }
    if (!g_rec || g_stopping) return;
    g_stopping = 1; cmd_push(CMD_STOP, 0, NULL);
    InvalidateRect(g_hwnd, NULL, FALSE);
}
static void toggle_rec(void) { if (g_rec || g_start_pending) stop_rec(); else start_rec(); }

/* ------------------------------------------------------------ painting */
static void fill_circle(GpGraphics *g, float cx, float cy, float r, DWORD argb) {
    GpBrush *b; GdipCreateSolidFill(argb, &b); GdipFillEllipse(g, b, cx - r, cy - r, 2 * r, 2 * r); GdipDeleteBrush(b);
}
static void ring(GpGraphics *g, float cx, float cy, float r, float w, DWORD argb) {
    GpPen *p; GdipCreatePen1(argb, w, GP_UNIT_PIXEL, &p); GdipDrawEllipse(g, p, cx - r, cy - r, 2 * r, 2 * r); GdipDeletePen(p);
}
static void round_rect(GpGraphics *g, float x, float y, float w, float h, float r, DWORD fill, DWORD line) {
    GpPath *p; GdipCreatePath(0, &p); float d = 2 * r;
    GdipAddPathArc(p, x, y, d, d, 180, 90); GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
    GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90); GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
    GdipClosePathFigure(p);
    if (fill) { GpBrush *b; GdipCreateSolidFill(fill, &b); GdipFillPath(g, b, p); GdipDeleteBrush(b); }
    if (line) { GpPen *pn; GdipCreatePen1(line, (float)S(1), GP_UNIT_PIXEL, &pn); GdipDrawPath(g, pn, p); GdipDeletePen(pn); }
    GdipDeletePath(p);
}
static void draw_glyph(HDC dc, const RECT *r, wchar_t ch, COLORREF col, HFONT f) {
    wchar_t s[2] = { ch, 0 }; RECT rr = *r;
    SelectObject(dc, f); SetTextColor(dc, col); DrawTextW(dc, s, 1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
static void paint(HWND h, HDC dc) {
    RECT cr; GetClientRect(h, &cr);
    HBRUSH bg = CreateSolidBrush(RGBX(C_BG)); FillRect(dc, &cr, bg); DeleteObject(bg);
    GpGraphics *g; GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, GP_AA);
    /* frame and text panel */
    round_rect(g, 0.5f, 0.5f, (float)cr.right - 1, (float)cr.bottom - 1, (float)S(8), 0, ARGB(255, C_BORDER));
    round_rect(g, (float)g_edit_rc.left, (float)g_edit_rc.top, (float)(g_edit_rc.right - g_edit_rc.left), (float)(g_edit_rc.bottom - g_edit_rc.top), (float)S(6), ARGB(255, C_TEXT_BG), ARGB(255, C_BORDER));
    /* mic button */
    float cx = (float)g_mic_cx, cy = (float)g_mic_cy, r = (float)g_mic_r;
    double t = now_s() - g_anim_t0;
    if (g_rec) {
        float pulse = (float)(0.5 + 0.5 * sin(t * 2 * 3.14159265 * 0.9));
        float lv = g_level < 0 ? 0 : g_level > 1 ? 1 : g_level;
        float rr = r + S(3) + S(6) * pulse + S(8) * lv;
        fill_circle(g, cx, cy, rr, ARGB((int)(40 + 50 * lv), C_RED_REC));
        ring(g, cx, cy, rr, (float)S(2), ARGB((int)(90 + 120 * (g_speaking ? 1 : pulse)), C_RED_REC));
        fill_circle(g, cx, cy, r, ARGB(255, g_hover == HT_MIC ? C_RED_HOVER : C_RED));
        float q = (float)S(11); round_rect(g, cx - q, cy - q, 2 * q, 2 * q, (float)S(3), ARGB(255, 0xffffff), 0);
    } else {
        DWORD disc = C_GRAY_DISC;
        if (g_model == M_READY) disc = g_hover == HT_MIC ? C_RED_HOVER : C_RED;
        if (g_start_pending || g_stopping || g_model == M_LOADING) {
            float pulse = (float)(0.5 + 0.5 * sin(t * 2 * 3.14159265 * 0.7));
            ring(g, cx, cy, r + S(5), (float)S(2), ARGB((int)(60 + 120 * pulse), C_AMBER));
        }
        fill_circle(g, cx, cy, r, ARGB(255, disc));
    }
    GdipDeleteGraphics(g);
    SetBkMode(dc, TRANSPARENT);
    if (!g_rec) { RECT mr = { g_mic_cx - g_mic_r, g_mic_cy - g_mic_r, g_mic_cx + g_mic_r, g_mic_cy + g_mic_r }; draw_glyph(dc, &mr, 0xE720, RGB(255, 255, 255), g_f_mic); }
    /* status line: dot + text */
    wchar_t st[512]; DWORD dotc;
    if (g_flash[0]) { wcscpy(st, g_flash); dotc = C_ACCENT; }
    else if (g_status_err[0]) { wcsncpy(st, g_status_err, 511); st[511] = 0; dotc = C_RED; }
    else if (g_rec) { swprintf(st, 512, L"Listening \u00b7 %ls", g_mic_desc); dotc = C_RED_REC; }
    else if (g_stopping) { wcscpy(st, L"Finishing\u2026"); dotc = C_AMBER; }
    else if (g_model == M_LOADING) { wcscpy(st, g_start_pending ? L"Loading model\u2026 will listen when ready" : L"Loading model\u2026"); dotc = C_AMBER; }
    else if (g_model == M_READY) { wcscpy(st, g_hotkey_ok ? L"Ready \u00b7 Ctrl+Alt+Space to talk" : L"Ready \u00b7 click the mic (Ctrl+Alt+Space is taken by another app)"); dotc = C_GREEN; }
    else if (g_model == M_FAILED) { wcscpy(st, L"Model not loaded \u00b7 gear \u203a Model folder\u2026"); dotc = C_RED; }
    else { wcscpy(st, L"Model unloaded \u00b7 click the mic to load"); dotc = C_DIM; }
    GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, GP_AA);
    fill_circle(g, (float)g_status_rc.left - S(8), (float)(g_status_rc.top + g_status_rc.bottom) / 2, (float)S(4), ARGB(255, dotc));
    GdipDeleteGraphics(g);
    SelectObject(dc, g_f_ui); SetTextColor(dc, g_flash[0] ? g_flash_col : RGBX(C_MUTED));
    RECT sr = g_status_rc; DrawTextW(dc, st, -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    /* toggles */
    static const wchar_t *lbl[] = { L"No punct", L"Leet", L"aLtCaPs" };
    int on[] = { g_cfg.punct_strip, g_cfg.leet, g_cfg.altcaps };
    for (int i = 0; i < 3; i++) {
        RECT tr = g_rc[HT_T_PUNCT + i];
        GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, GP_AA);
        DWORD fill = on[i] ? ARGB(255, 0x34405e) : (g_hover == HT_T_PUNCT + i ? ARGB(255, C_HOVER_BG) : 0);
        round_rect(g, (float)tr.left, (float)tr.top, (float)(tr.right - tr.left), (float)(tr.bottom - tr.top), (float)S(4), fill, ARGB(255, on[i] ? C_ACCENT : C_BORDER));
        GdipDeleteGraphics(g);
        SelectObject(dc, g_f_small); SetTextColor(dc, on[i] ? RGBX(C_FG) : RGBX(C_MUTED));
        DrawTextW(dc, lbl[i], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    /* icon buttons */
    static const wchar_t gl[] = { 0xE8C8, 0xE74D, 0xE713, 0xE921, 0xE8BB };
    for (int i = 0; i < 5; i++) {
        int id = HT_COPY + i; RECT br = g_rc[id];
        if (g_hover == id) {
            HBRUSH hb = CreateSolidBrush(id == HT_CLOSE ? RGBX(C_RED) : RGBX(C_HOVER_BG)); FillRect(dc, &br, hb); DeleteObject(hb);
        }
        draw_glyph(dc, &br, gl[i], g_hover == id ? RGBX(C_FG) : RGBX(C_MUTED), g_f_glyph);
    }
    /* resize grip dots */
    GdipCreateFromHDC(dc, &g); GdipSetSmoothingMode(g, GP_AA);
    for (int i = 0; i < 3; i++) for (int j = 0; j <= i; j++)
        fill_circle(g, (float)(cr.right - S(4) - S(4) * j), (float)(cr.bottom - S(4) - S(4) * (i - j)), (float)S(1), ARGB(200, C_DIM));
    GdipDeleteGraphics(g);
}

/* ------------------------------------------------------------ microphones (for the menu) */
static const GUID k_CLSID_MMDE = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x91, 0x29, 0x2E } };
static const GUID k_IID_IMMDE  = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
static const PROPERTYKEY k_PKEY_FriendlyName = { { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };
static void enum_mics(void) {
    g_mic_count = 0;
    IMMDeviceEnumerator *en = NULL; IMMDeviceCollection *col = NULL;
    if (FAILED(CoCreateInstance(&k_CLSID_MMDE, NULL, CLSCTX_ALL, &k_IID_IMMDE, (void **)&en))) return;
    if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(en, eCapture, DEVICE_STATE_ACTIVE, &col))) {
        UINT n = 0; IMMDeviceCollection_GetCount(col, &n);
        for (UINT i = 0; i < n && g_mic_count <= ID_MIC_LAST - ID_MIC_FIRST; i++) {
            IMMDevice *dev = NULL; IPropertyStore *ps = NULL;
            if (FAILED(IMMDeviceCollection_Item(col, i, &dev))) continue;
            if (SUCCEEDED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps))) {
                PROPVARIANT pv; PropVariantInit(&pv);
                if (SUCCEEDED(IPropertyStore_GetValue(ps, &k_PKEY_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
                    wcsncpy(g_mic_names[g_mic_count], pv.pwszVal, 255); g_mic_names[g_mic_count][255] = 0; g_mic_count++;
                }
                PropVariantClear(&pv); IPropertyStore_Release(ps);
            }
            IMMDevice_Release(dev);
        }
        IMMDeviceCollection_Release(col);
    }
    IMMDeviceEnumerator_Release(en);
}

/* ------------------------------------------------------------ menus */
static void add(HMENU m, UINT id, const wchar_t *txt, int checked, int enabled) {
    AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : 0) | (enabled ? 0 : MF_GRAYED), id, txt);
}
static HMENU build_menu(int tray) {
    HMENU m = CreatePopupMenu();
    if (tray) {
        add(m, ID_SHOW, IsWindowVisible(g_hwnd) ? L"Hide widget" : L"Show widget", 0, 1);
        add(m, ID_RECORD, g_rec ? L"Stop listening" : L"Start listening", 0, 1);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    }
    HMENU mics = CreatePopupMenu(); enum_mics();
    add(mics, ID_MIC_DEFAULT, L"Windows default", g_cfg.mic[0] == 0, 1);
    for (int i = 0; i < g_mic_count; i++) add(mics, ID_MIC_FIRST + i, g_mic_names[i], !wcscmp(g_cfg.mic, g_mic_names[i]), 1);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)mics, L"Microphone");
    HMENU pz = CreatePopupMenu();
    for (int i = 0; i < 5; i++) { wchar_t b[64]; swprintf(b, 64, L"%.1f s%ls", k_pauses[i], i == 2 ? L" (default)" : L""); add(pz, ID_PAUSE_FIRST + i, b, g_cfg.pause_ms == (int)(k_pauses[i] * 1000 + 0.5), 1); }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pz, L"Pause that ends a phrase");
    HMENU op = CreatePopupMenu();
    for (int i = 0; i < 5; i++) { wchar_t b[32]; swprintf(b, 32, L"%d%%", k_opac[i]); add(op, ID_OPAC_FIRST + i, b, g_cfg.opacity == k_opac[i], 1); }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)op, L"Opacity");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    add(m, ID_AUTOCOPY, L"Auto-copy to clipboard", g_cfg.autocopy, 1);
    add(m, ID_FRESH, L"Fresh message after pasting elsewhere", g_cfg.clear_on_return, 1);
    add(m, ID_CTRLV, L"Ctrl+V counts as pasting", g_cfg.paste_detect, g_cfg.clear_on_return);
    add(m, ID_SHOWHK, L"Show widget when the hotkey starts listening", g_cfg.show_on_hotkey, 1);
    add(m, ID_PARTIALS, L"Show live text while talking", g_cfg.live_partials, 1);
    add(m, ID_TOPMOST, L"Always on top", g_cfg.topmost, 1);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (g_model == M_READY || g_model == M_LOADING) add(m, ID_UNLOAD, L"Unload model (free memory)", 0, g_model == M_READY);
    else add(m, ID_LOAD, L"Load model", 0, 1);
    add(m, ID_MODELDIR, L"Model folder\u2026", 0, 1);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    add(m, ID_COPYALL, L"Copy message", 0, 1);
    add(m, ID_CLEAR, L"Clear", 0, 1);
    add(m, ID_RESTORE, L"Restore last message\tCtrl+Z", 0, g_restore != NULL);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    add(m, ID_OPENCFG, L"Open settings folder", 0, 1);
    add(m, ID_README, L"Open README", 0, 1);
    add(m, ID_HOTKEYINFO, g_hotkey_ok ? L"Hotkey: Ctrl+Alt+Space" : L"Hotkey: Ctrl+Alt+Space (in use by another app)", 0, 0);
    add(m, ID_ABOUT, L"About Eagle Ear C", 0, 1);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (!tray) add(m, ID_HIDE, L"Hide to tray\tEsc", 0, 1);
    add(m, ID_QUIT, L"Quit Eagle Ear C", 0, 1);
    return m;
}
static void popup(HMENU m, int x, int y) {
    SetForegroundWindow(g_hwnd);
    UINT id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, x, y, 0, g_hwnd, NULL);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (id) SendMessageW(g_hwnd, WM_COMMAND, id, 0);
}
static void open_path(const wchar_t *p) { ShellExecuteW(NULL, L"open", p, NULL, NULL, SW_SHOWNORMAL); }
static void choose_model_dir(void) {
    BROWSEINFOW bi; memset(&bi, 0, sizeof bi);
    wchar_t name[MAX_PATH]; bi.hwndOwner = g_hwnd; bi.pszDisplayName = name;
    bi.lpszTitle = L"Choose the Parakeet model folder (it holds model_weights.safetensors)";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return;
    wchar_t path[MAX_PATH];
    if (SHGetPathFromIDListW(pidl, path)) {
        wchar_t probe[MAX_PATH + 40]; swprintf(probe, MAX_PATH + 40, L"%ls\\model_weights.safetensors", path);
        if (GetFileAttributesW(probe) == INVALID_FILE_ATTRIBUTES) MessageBoxW(g_hwnd, L"That folder has no model_weights.safetensors.", L"Eagle Ear C", MB_OK | MB_ICONWARNING);
        else { wcscpy(g_cfg.model, path); cfg_save(); g_model = M_LOADING; cmd_push(CMD_LOAD, 1, path); }
    }
    CoTaskMemFree(pidl);
    InvalidateRect(g_hwnd, NULL, FALSE); tray_update(0);
}

/* ------------------------------------------------------------ text box subclass */
static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { hide_widget(); return 0; }
        if (wp == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000) && g_restore && re_len() == 0) { restore_box(); return 0; }
        break;
    case WM_CHAR:
        if (wp == 27) return 0;
        break;
    case WM_PASTE: {   /* plain text only, in the box's own font */
        if (!OpenClipboard(g_hwnd)) return 0;
        HANDLE d = GetClipboardData(CF_UNICODETEXT);
        if (d) { const wchar_t *t = GlobalLock(d); if (t) { SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)t); GlobalUnlock(d); } }
        CloseClipboard(); return 0; }
    case WM_CONTEXTMENU: {
        HMENU m = CreatePopupMenu(); CHARRANGE cr; SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&cr);
        int sel = cr.cpMax > cr.cpMin;
        add(m, ID_CUT, L"Cut", 0, sel); add(m, ID_COPY, L"Copy", 0, sel);
        add(m, ID_PASTE, L"Paste", 0, IsClipboardFormatAvailable(CF_UNICODETEXT)); add(m, ID_SELALL, L"Select all", 0, 1);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        add(m, ID_COPYALL, L"Copy message", 0, 1); add(m, ID_CLEAR, L"Clear", 0, 1);
        add(m, ID_RESTORE, L"Restore last message\tCtrl+Z", 0, g_restore != NULL);
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (x == -1 && y == -1) { POINT p = { 10, 10 }; ClientToScreen(h, &p); x = p.x; y = p.y; }
        popup(m, x, y); return 0; }
    case WM_PAINT: {
        LRESULT r = CallWindowProcW(g_edit_proc, h, msg, wp, lp);
        if (re_len() == 0) {   /* placeholder */
            HDC dc = GetDC(h); RECT rc; SendMessageW(h, EM_GETRECT, 0, (LPARAM)&rc);
            HFONT f = mkfont(L"Segoe UI", MulDiv(g_cfg.font_pt, 96, 72), FW_NORMAL), of = SelectObject(dc, f);
            SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGBX(C_DIM));
            DrawTextW(dc, g_hotkey_ok ? L"Click the mic or press Ctrl+Alt+Space and talk." : L"Click the mic and talk.", -1, &rc, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(dc, of); DeleteObject(f); ReleaseDC(h, dc);
        }
        return r; }
    }
    return CallWindowProcW(g_edit_proc, h, msg, wp, lp);
}

/* ------------------------------------------------------------ commands */
static void on_command(UINT id) {
    if (id >= ID_MIC_DEFAULT && id <= ID_MIC_LAST) {
        if (id == ID_MIC_DEFAULT) g_cfg.mic[0] = 0; else { wcsncpy(g_cfg.mic, g_mic_names[id - ID_MIC_FIRST], 255); g_cfg.mic[255] = 0; }
        cfg_save(); cmd_push(CMD_SETMIC, 0, g_cfg.mic); flash(L"Microphone set", C_ACCENT); return;
    }
    if (id >= ID_PAUSE_FIRST && id < ID_PAUSE_FIRST + 5) { g_cfg.pause_ms = (int)(k_pauses[id - ID_PAUSE_FIRST] * 1000 + 0.5); cfg_save(); cmd_push(CMD_SETPAUSE, g_cfg.pause_ms, NULL); return; }
    if (id >= ID_OPAC_FIRST && id < ID_OPAC_FIRST + 5) { g_cfg.opacity = k_opac[id - ID_OPAC_FIRST]; apply_opacity(); cfg_save(); return; }
    switch (id) {
    case ID_AUTOCOPY: g_cfg.autocopy = !g_cfg.autocopy; break;
    case ID_FRESH: g_cfg.clear_on_return = !g_cfg.clear_on_return; paste_watch_update(); break;
    case ID_CTRLV: g_cfg.paste_detect = !g_cfg.paste_detect; paste_watch_update(); break;
    case ID_SHOWHK: g_cfg.show_on_hotkey = !g_cfg.show_on_hotkey; break;
    case ID_PARTIALS: g_cfg.live_partials = !g_cfg.live_partials; break;
    case ID_TOPMOST: g_cfg.topmost = !g_cfg.topmost; apply_topmost(); break;
    case ID_LOAD: g_model = M_LOADING; cmd_push(CMD_LOAD, 0, NULL); tray_update(0); InvalidateRect(g_hwnd, NULL, FALSE); return;
    case ID_UNLOAD: cmd_push(CMD_UNLOAD, 0, NULL); return;
    case ID_MODELDIR: choose_model_dir(); return;
    case ID_COPYALL: copy_message(1); return;
    case ID_CLEAR: clear_box(1); return;
    case ID_RESTORE: restore_box(); return;
    case ID_OPENCFG: open_path(g_cfg_dir); return;
    case ID_README: {
        wchar_t p[MAX_PATH + 40]; swprintf(p, MAX_PATH + 40, L"%ls..\\README.md", g_exe_dir);
        if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) swprintf(p, MAX_PATH + 40, L"%lsREADME.md", g_exe_dir);
        open_path(p); return; }
    case ID_ABOUT: {
        wchar_t *v = u2w(ee_version_string()), b[1200];
        swprintf(b, 1200, L"Eagle Ear C %ls\n\nOffline speech to text for Windows, in C.\nModel: %ls\n%ls\n\nNVIDIA Parakeet TDT 0.6B v2 (CC-BY-4.0).\nCopyright (c) 2026 Wet Wafer Works. MIT License.\nSee CREDITS.md.",
                 v, g_cfg.model[0] ? g_cfg.model : L"(automatic)", g_model_info);
        free(v); MessageBoxW(g_hwnd, b, L"About Eagle Ear C", MB_OK | MB_ICONINFORMATION); return; }
    case ID_HIDE: hide_widget(); return;
    case ID_SHOW: if (IsWindowVisible(g_hwnd)) hide_widget(); else show_widget(1); return;
    case ID_RECORD: toggle_rec(); return;
    case ID_QUIT: DestroyWindow(g_hwnd); return;
    case ID_CUT: SendMessageW(g_edit, WM_CUT, 0, 0); return;
    case ID_COPY: SendMessageW(g_edit, WM_COPY, 0, 0); return;
    case ID_PASTE: SendMessageW(g_edit, WM_PASTE, 0, 0); return;
    case ID_SELALL: { CHARRANGE cr = { 0, -1 }; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr); return; }
    default: return;
    }
    cfg_save();
}

static void remote(int rc) {
    switch (rc) {
    case RC_SHOW: show_widget(1); break;
    case RC_HIDE: hide_widget(); break;
    case RC_TOGGLE: if (IsWindowVisible(g_hwnd)) hide_widget(); else show_widget(1); break;
    case RC_RECORD: if (!IsWindowVisible(g_hwnd) && g_cfg.show_on_hotkey) show_widget(0); toggle_rec(); break;
    case RC_QUIT: DestroyWindow(g_hwnd); break;
    }
}

static void save_placement(void) {
    RECT r; GetWindowRect(g_hwnd, &r);
    g_cfg.x = r.left; g_cfg.y = r.top;
    g_cfg.w = MulDiv(r.right - r.left, 96, (int)g_dpi); g_cfg.h = MulDiv(r.bottom - r.top, 96, (int)g_dpi);
    cfg_save();
}

/* ------------------------------------------------------------ main window */
static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TASKBARCREATED && WM_TASKBARCREATED) { tray_update(1); return 0; }
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = h;
        g_dpi = GetDpiForWindow(h); make_fonts();
        LoadLibraryW(L"Msftedit.dll");
        g_edit = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL,
                                 0, 0, 10, 10, h, (HMENU)10, g_inst, NULL);
        SendMessageW(g_edit, EM_SETBKGNDCOLOR, 0, RGBX(C_TEXT_BG));
        SendMessageW(g_edit, EM_SETEVENTMASK, 0, ENM_CHANGE);
        SendMessageW(g_edit, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO, 0);
        SendMessageW(g_edit, EM_SETLANGOPTIONS, 0, SendMessageW(g_edit, EM_GETLANGOPTIONS, 0, 0) & ~IMF_AUTOFONT);
        SetWindowTheme(g_edit, L"DarkMode_Explorer", NULL);
        re_set_default_format();
        g_edit_proc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)edit_proc);
        int pref = 2; /* DWMWCP_ROUND */ DwmSetWindowAttribute(h, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &pref, sizeof pref);
        BOOL dark = TRUE; DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
        layout(h);
        apply_opacity();
        g_hotkey_ok = RegisterHotKey(h, HK_MAIN, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_SPACE);
        if (!g_hotkey_ok) logf_("hotkey Ctrl+Alt+Space is registered by another app");
        tray_update(1);
        return 0; }
    case WM_SIZE: if (wp == SIZE_MINIMIZED) { ShowWindow(h, SW_RESTORE); hide_widget(); return 0; } layout(h); InvalidateRect(h, NULL, FALSE); return 0;
    case WM_GETMINMAXINFO: { MINMAXINFO *mm = (MINMAXINFO *)lp; mm->ptMinTrackSize.x = S(420); mm->ptMinTrackSize.y = S(110); return 0; }
    case WM_DPICHANGED: {
        g_dpi = HIWORD(wp); make_fonts();
        RECT *r = (RECT *)lp; SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        layout(h); InvalidateRect(h, NULL, TRUE); return 0; }
    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ScreenToClient(h, &p);
        RECT r; GetClientRect(h, &r); int e = S(5);
        if (p.x >= r.right - S(14) && p.y >= r.bottom - S(14)) return HTBOTTOMRIGHT;
        if (p.y < e) return p.x < e ? HTTOPLEFT : p.x >= r.right - e ? HTTOPRIGHT : HTTOP;
        if (p.y >= r.bottom - e) return p.x < e ? HTBOTTOMLEFT : HTBOTTOM;
        if (p.x < e) return HTLEFT;
        if (p.x >= r.right - e) return HTRIGHT;
        if (hit_item(p.x, p.y) >= 0) return HTCLIENT;
        return HTCAPTION; }
    case WM_NCRBUTTONUP: if (wp == HTCAPTION) { popup(build_menu(0), GET_X_LPARAM(lp), GET_Y_LPARAM(lp)); return 0; } break;
    case WM_NCCALCSIZE: if (wp) return 0; break;   /* resizable, but no visible frame: the client is the whole window */
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        HDC mem = CreateCompatibleDC(dc); HBITMAP bm = CreateCompatibleBitmap(dc, r.right, r.bottom), ob = SelectObject(mem, bm);
        paint(h, mem);
        BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bm); DeleteDC(mem); EndPaint(h, &ps); return 0; }
    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        if (!g_tracking) { TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t); g_tracking = 1; }
        if (g_press == HT_MIC && (wp & MK_LBUTTON) && !g_ptt_started && (abs(x - g_press_pt.x) > S(4) || abs(y - g_press_pt.y) > S(4))) {
            /* dragging by the round button moves the window instead */
            g_press = -1; KillTimer(h, T_PTT); ReleaseCapture();
            SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); return 0;
        }
        int hv = hit_item(x, y);
        if (hv != g_hover) { g_hover = hv; InvalidateRect(h, NULL, FALSE); }
        return 0; }
    case WM_MOUSELEAVE: g_tracking = 0; if (g_hover != -1) { g_hover = -1; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), it = hit_item(x, y);
        g_press = it; g_press_pt.x = x; g_press_pt.y = y; g_press_t = GetTickCount();
        if (it == HT_MIC) {
            SetCapture(h); g_ptt_started = 0; g_press_was_rec = g_rec || g_start_pending;
            if (!g_press_was_rec) SetTimer(h, T_PTT, 150, NULL);   /* held: start now (push-to-talk) */
        }
        return 0; }
    case WM_LBUTTONUP: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), it = hit_item(x, y), was = g_press;
        g_press = -1;
        if (was == HT_MIC) {
            ReleaseCapture(); KillTimer(h, T_PTT);
            DWORD held = GetTickCount() - g_press_t;
            if (g_press_was_rec) stop_rec();                       /* click while listening: stop */
            else if (g_ptt_started) { if (held >= 400) stop_rec(); } /* push-to-talk release; a short press keeps listening */
            else start_rec();                                       /* quick click: start */
            g_ptt_started = 0; return 0;
        }
        if (it != was || it < 0) return 0;
        switch (it) {
        case HT_T_PUNCT: g_cfg.punct_strip = !g_cfg.punct_strip; cfg_save(); break;
        case HT_T_LEET: g_cfg.leet = !g_cfg.leet; cfg_save(); break;
        case HT_T_ALT: g_cfg.altcaps = !g_cfg.altcaps; cfg_save(); break;
        case HT_COPY: copy_message(1); break;
        case HT_CLEAR: clear_box(1); break;
        case HT_GEAR: { RECT r = g_rc[HT_GEAR]; POINT p = { r.left, r.bottom }; ClientToScreen(h, &p); popup(build_menu(0), p.x, p.y); break; }
        case HT_MIN: case HT_CLOSE: hide_widget(); break;
        }
        InvalidateRect(h, NULL, FALSE); return 0; }
    case WM_RBUTTONUP: { POINT p = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) }; ClientToScreen(h, &p); popup(build_menu(0), p.x, p.y); return 0; }
    case WM_TIMER:
        switch (wp) {
        case T_PTT: KillTimer(h, T_PTT); if (g_press == HT_MIC && !g_rec) { g_ptt_started = 1; start_rec(); } break;
        case T_ANIM:
            if (!g_rec && !g_start_pending && !g_stopping && g_model != M_LOADING) KillTimer(h, T_ANIM);
            InvalidateRect(h, &g_rc[HT_MIC], FALSE); break;
        case T_TYPED: KillTimer(h, T_TYPED); if (g_cfg.autocopy) { copy_message(0); g_edited = 1; paste_watch_update(); } break;
        case T_PASTEWATCH: paste_watch_tick(); break;
        case T_FLASH: KillTimer(h, T_FLASH); g_flash[0] = 0; InvalidateRect(h, &g_status_rc, FALSE); break;
        }
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == EN_CHANGE && (HWND)lp == g_edit) {
            if (!g_prog) { g_edited = 1; paste_watch_update(); SetTimer(h, T_TYPED, 400, NULL); }
            return 0;
        }
        on_command(LOWORD(wp)); return 0;
    case WM_HOTKEY:
        if (wp == HK_MAIN) {
            if (!IsWindowVisible(h) && g_cfg.show_on_hotkey && !g_rec) show_widget(0);
            toggle_rec();
        }
        return 0;
    case WM_EE_TRAY:
        switch (LOWORD(lp)) {
        case WM_LBUTTONUP: if (IsWindowVisible(h)) hide_widget(); else show_widget(1); break;
        case WM_RBUTTONUP: case WM_CONTEXTMENU: { POINT p; GetCursorPos(&p); popup(build_menu(1), p.x, p.y); break; }
        }
        return 0;
    case WM_EE_REMOTE: remote((int)wp); return 0;
    case WM_EE_EVENT: {
        wchar_t *s = (wp == EVT_LEVEL) ? NULL : (wchar_t *)lp;
        switch (wp) {
        case EVT_LOADING: g_model = M_LOADING; SetTimer(h, T_ANIM, 33, NULL); break;
        case EVT_READY: g_model = M_READY; wcsncpy(g_model_info, s ? s : L"", 299); g_model_info[299] = 0; g_status_err[0] = 0; break;
        case EVT_LOADFAIL: g_model = M_FAILED; g_start_pending = 0; swprintf(g_status_err, 400, L"Model not loaded: %ls", s ? s : L"?"); break;
        case EVT_UNLOADED: g_model = M_UNLOADED; g_model_info[0] = 0; break;
        case EVT_REC: g_rec = 1; g_start_pending = 0; g_stopping = 0; g_anim_t0 = now_s(); wcsncpy(g_mic_desc, s ? s : L"", 255); g_mic_desc[255] = 0; SetTimer(h, T_ANIM, 33, NULL); break;
        case EVT_PARTIAL: if (s) insert_text(s, 0); break;
        case EVT_FINAL:
            if (s) insert_text(s, 1);
            if (s && *s && g_cfg.autocopy && !g_pasted) copy_message(0);
            break;
        case EVT_DONE:
            g_rec = 0; g_stopping = 0; g_start_pending = 0; g_level = 0;
            if (g_partial_len) insert_text(L"", 1);
            if (g_pasted && g_cfg.clear_on_return) clear_box(1);   /* Ctrl+V while talking: the next take starts fresh */
            break;
        case EVT_LEVEL: g_level = (float)((int)lp & 0xFFFF) / 1000.f; g_speaking = ((int)lp >> 16) & 1; break;
        case EVT_ERR: g_start_pending = 0; swprintf(g_status_err, 400, L"Microphone: %ls", s ? s : L"?"); break;
        case EVT_NOAUDIO: flash(L"No sound from the microphone (muted?)", C_AMBER); break;
        case EVT_FAIL: swprintf(g_status_err, 400, L"%ls", s ? s : L"error"); break;
        }
        free(s);
        if (wp != EVT_LEVEL && wp != EVT_PARTIAL) tray_update(0);
        InvalidateRect(h, wp == EVT_LEVEL ? &g_rc[HT_MIC] : NULL, FALSE);
        return 0; }
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE && g_copied) { HWND to = (HWND)lp; if (!to || GetAncestor(to, GA_ROOT) != h) g_left = 1; }
        else if (LOWORD(wp) != WA_INACTIVE) SetFocus(g_edit);
        return 0;
    case WM_EXITSIZEMOVE: save_placement(); return 0;
    case WM_SYSCOMMAND: if ((wp & 0xFFF0) == SC_MINIMIZE || (wp & 0xFFF0) == SC_CLOSE) { hide_widget(); return 0; } break;
    case WM_CLOSE: hide_widget(); return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if (wp) { save_placement(); tray_remove(); } return 0;
    case WM_DESTROY:
        save_placement();
        ShowWindow(h, SW_HIDE);   /* Review: gone at once even if the engine needs seconds to finish */
        UnregisterHotKey(h, HK_MAIN);
        tray_remove();
        cmd_push(CMD_QUIT, 0, NULL);
        if (g_engine_thread) WaitForSingleObject(g_engine_thread, 4000);
        logf_("quit");
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ------------------------------------------------------------ entry */
static int parse_remote(const wchar_t *cl, int *tray_only) {
    int rc = 0; *tray_only = 0;
    if (wcsstr(cl, L"--tray")) *tray_only = 1;
    const wchar_t *c = wcsstr(cl, L"--cmd");
    if (c) {
        c += 5; while (*c == L' ' || *c == L'=') c++;
        if (!wcsncmp(c, L"show", 4)) rc = RC_SHOW; else if (!wcsncmp(c, L"hide", 4)) rc = RC_HIDE;
        else if (!wcsncmp(c, L"toggle", 6)) rc = RC_TOGGLE; else if (!wcsncmp(c, L"record", 6)) rc = RC_RECORD;
        else if (!wcsncmp(c, L"quit", 4)) rc = RC_QUIT;
    }
    return rc;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cl, int show) {
    (void)prev; (void)show;
    g_inst = inst;
    int tray_only, rc = parse_remote(cl ? cl : L"", &tray_only);
    /* single instance: a second launch forwards its request and exits */
    HANDLE inst_ev = CreateEventW(NULL, FALSE, FALSE, L"Local\\WetWaferWorks.EagleEarC.Instance");
    if (inst_ev && GetLastError() == ERROR_ALREADY_EXISTS) {
        for (int i = 0; i < 50; i++) {
            HWND w = FindWindowW(L"EagleEarC.Widget", NULL);
            if (w) {
                DWORD pid = 0; GetWindowThreadProcessId(w, &pid); AllowSetForegroundWindow(pid);
                PostMessageW(w, WM_EE_REMOTE, rc ? rc : (tray_only ? 0 : RC_SHOW), 0); break;
            }
            Sleep(100);
        }
        return 0;
    }
    if (rc == RC_QUIT) return 0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GetModuleFileNameW(NULL, g_exe_dir, MAX_PATH); { wchar_t *sl = wcsrchr(g_exe_dir, L'\\'); if (sl) sl[1] = 0; }
    cfg_load();
    logf_("start %s", ee_version_string());
    { char b[32]; snprintf(b, sizeof b, "%d", g_cfg.pause_ms); _putenv_s("PARAKEET_PAUSE_MS", b); }
    /* Review: partials re-decode the whole open phrase, so the cadence is the main
     * CPU cost while talking. 0.8 s (the widget's value) halves it; finals and file
     * transcripts are not affected. */
    { char b[32]; snprintf(b, sizeof b, "%d", g_cfg.partial_ms); _putenv_s("PARAKEET_HOP_MS", b); }
    if (g_cfg.mic[0]) { char *u = w2u(g_cfg.mic); _putenv_s("PARAKEET_MIC", u); free(u); }
    GpStartupInput gi = { 1, NULL, FALSE, FALSE }; GdiplusStartup(&g_gdip, &gi, NULL);
    WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");

    g_ic_app = LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    int cx = GetSystemMetrics(SM_CXSMICON), cy = GetSystemMetrics(SM_CYSMICON);
    g_ic_ready = LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY_READY), IMAGE_ICON, cx, cy, 0);
    g_ic_rec = LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY_REC), IMAGE_ICON, cx, cy, 0);
    g_ic_load = LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY_LOAD), IMAGE_ICON, cx, cy, 0);
    g_ic_off = LoadImageW(inst, MAKEINTRESOURCEW(IDI_TRAY_OFF), IMAGE_ICON, cx, cy, 0);

    WNDCLASSEXW wc; memset(&wc, 0, sizeof wc); wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS; wc.lpfnWndProc = wnd_proc; wc.hInstance = inst;
    wc.hIcon = g_ic_app; wc.hIconSm = g_ic_ready; wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = L"EagleEarC.Widget";
    RegisterClassExW(&wc);

    /* placement: saved position if it is still on a monitor, else bottom-centre of the primary work area */
    UINT sdpi = GetDpiForSystem();
    int w = MulDiv(g_cfg.w, (int)sdpi, 96), h = MulDiv(g_cfg.h, (int)sdpi, 96), x = g_cfg.x, y = g_cfg.y;
    RECT want = { x, y, x + w, y + h };
    if (x == -1 || !MonitorFromRect(&want, MONITOR_DEFAULTTONULL)) {
        RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        x = wa.left + (wa.right - wa.left - w) / 2; y = wa.bottom - h - MulDiv(48, (int)sdpi, 96);
    }
    DWORD ex = WS_EX_TOOLWINDOW | WS_EX_LAYERED | (g_cfg.topmost ? WS_EX_TOPMOST : 0);
    HWND hw = CreateWindowExW(ex, wc.lpszClassName, L"Eagle Ear C", WS_POPUP | WS_CLIPCHILDREN | WS_THICKFRAME, x, y, w, h, NULL, NULL, inst, NULL);
    if (!hw) { logf_("CreateWindow failed %lu", GetLastError()); return 1; }

    /* the engine loads the model in the background; the window and tray are up already */
    g_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_cap_wake = CreateEventW(NULL, FALSE, FALSE, NULL); g_cap_ack = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_cap_thread = CreateThread(NULL, 1 << 18, capture_main, NULL, 0, NULL);
    SetThreadPriority(g_cap_thread, THREAD_PRIORITY_ABOVE_NORMAL);   /* tiny work every 10 ms; must not starve */
    g_engine_thread = CreateThread(NULL, 1 << 20, engine_main, NULL, 0, NULL);
    g_model = M_LOADING; SetTimer(hw, T_ANIM, 33, NULL);
    tray_update(0);

    if (!tray_only && rc != RC_HIDE) show_widget(1);
    if (rc == RC_RECORD) remote(RC_RECORD);

    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    GdiplusShutdown(g_gdip);
    CoUninitialize();
    if (inst_ev) CloseHandle(inst_ev);
    return 0;
}
