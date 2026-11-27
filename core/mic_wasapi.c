/* parakeet-c mic capture: WASAPI shared mode, default capture endpoint,
 * polled from one thread (no locks). Eagle Ear C adds pk_cap (bottom of
 * this file): a capture thread + ring for callers that decode in between.
 * Asks Windows for 16 kHz mono float with AUTOCONVERTPCM; if the endpoint
 * refuses, captures the mix format and runs our own streaming windowed-sinc
 * resampler + downmix. */
#include "pk.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifdef _WIN32
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

/* Eagle Ear C: MSVC's SDK declares these COM ids but its uuid.lib does not
 * define them (MinGW gets them from -luuid), so define them here once. */
#ifdef _MSC_VER
const CLSID CLSID_MMDeviceEnumerator = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
const IID IID_IMMDeviceEnumerator = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
const IID IID_IAudioClient = { 0x1CB9AD4C, 0xDBFA, 0x4C32, { 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2 } };
const IID IID_IAudioCaptureClient = { 0xC8ADBD64, 0xE71E, 0x48A0, { 0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17 } };
#endif
static const GUID PK_SUBTYPE_FLOAT = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

struct pk_mic {
    IMMDeviceEnumerator *en; IMMDevice *dev; IAudioClient *ac; IAudioCaptureClient *cc;
    int native_rate, native_ch, is_float, bits, converting;
    /* streaming resampler state (native mono -> 16k) */
    float *hist; int hn, hcap; double tpos;
    char desc[256];
    unsigned gaps;   /* Eagle Ear C: packets flagged DATA_DISCONTINUITY (audio lost: reads came too late) */
};

static void fill_fmt(WAVEFORMATEX *w, int rate, int ch) {
    memset(w, 0, sizeof *w);
    w->wFormatTag = WAVE_FORMAT_IEEE_FLOAT; w->nChannels = (WORD)ch; w->nSamplesPerSec = rate;
    w->wBitsPerSample = 32; w->nBlockAlign = (WORD)(4 * ch); w->nAvgBytesPerSec = rate * 4 * ch; w->cbSize = 0;
}

static void dev_name(IMMDevice *d, char *out, int cap) {
    IPropertyStore *ps = NULL; snprintf(out, cap, "?");
    if (SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &ps))) {
        PROPVARIANT pv; PropVariantInit(&pv);
        if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
            WideCharToMultiByte(CP_UTF8, 0, pv.pwszVal, -1, out, cap, NULL, NULL);
        PropVariantClear(&pv); IPropertyStore_Release(ps);
    }
}
static int ci_contains(const char *h, const char *n) {
    size_t ln = strlen(n);
    for (; *h; h++) { size_t i = 0; while (i < ln && h[i] && ((h[i] | 32) == (n[i] | 32))) i++; if (i == ln) return 1; }
    return 0;
}
static HRESULT pick_by_name(IMMDeviceEnumerator *en, const char *want, IMMDevice **out) {
    IMMDeviceCollection *col = NULL; UINT n = 0; HRESULT res = E_FAIL;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(en, eCapture, DEVICE_STATE_ACTIVE, &col))) return E_FAIL;
    IMMDeviceCollection_GetCount(col, &n);
    for (UINT i = 0; i < n && FAILED(res); i++) {
        IMMDevice *d = NULL; char nm[256];
        if (FAILED(IMMDeviceCollection_Item(col, i, &d))) continue;
        dev_name(d, nm, sizeof nm);
        if (ci_contains(nm, want)) { *out = d; res = S_OK; } else IMMDevice_Release(d);
    }
    IMMDeviceCollection_Release(col);
    return res;
}
int pk_mic_list(void) {
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) {}
    IMMDeviceEnumerator *en = NULL; IMMDeviceCollection *col = NULL; UINT n = 0;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en))) return -1;
    IMMDevice *def = NULL; char defn[256] = "";
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eCapture, eConsole, &def))) { dev_name(def, defn, sizeof defn); IMMDevice_Release(def); }
    IMMDeviceEnumerator_EnumAudioEndpoints(en, eCapture, DEVICE_STATE_ACTIVE, &col);
    if (col) IMMDeviceCollection_GetCount(col, &n);
    for (UINT i = 0; i < n; i++) {
        IMMDevice *d = NULL; char nm[256];
        if (FAILED(IMMDeviceCollection_Item(col, i, &d))) continue;
        dev_name(d, nm, sizeof nm);
        printf("%s %s\n", strcmp(nm, defn) ? " " : "*", nm);
        IMMDevice_Release(d);
    }
    if (col) IMMDeviceCollection_Release(col);
    IMMDeviceEnumerator_Release(en);
    printf("(* = Windows default; set PARAKEET_MIC=<part of name> to pick another)\n");
    return 0;
}

pk_mic *pk_mic_open(char *err, int errlen) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) { snprintf(err, errlen, "CoInitializeEx 0x%08lx", (unsigned long)hr); return NULL; }
    pk_mic *m = calloc(1, sizeof *m);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&m->en);
    if (FAILED(hr)) { snprintf(err, errlen, "MMDeviceEnumerator 0x%08lx", (unsigned long)hr); free(m); return NULL; }
    const char *role = getenv("PARAKEET_MIC_ROLE");
    ERole r = (role && !strcmp(role, "communications")) ? eCommunications : eConsole;
    const char *want_name = getenv("PARAKEET_MIC");
    hr = E_FAIL;
    if (want_name && *want_name) hr = pick_by_name(m->en, want_name, &m->dev);
    if (FAILED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(m->en, eCapture, r, &m->dev);
    if (FAILED(hr)) { snprintf(err, errlen, "no default microphone (0x%08lx)", (unsigned long)hr); pk_mic_close(m); return NULL; }
    IPropertyStore *ps = NULL;
    snprintf(m->desc, sizeof m->desc, "default microphone");
    if (SUCCEEDED(IMMDevice_OpenPropertyStore(m->dev, STGM_READ, &ps))) {
        PROPVARIANT pv; PropVariantInit(&pv);
        if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
            WideCharToMultiByte(CP_UTF8, 0, pv.pwszVal, -1, m->desc, sizeof m->desc, NULL, NULL);
        PropVariantClear(&pv); IPropertyStore_Release(ps);
    }
    hr = IMMDevice_Activate(m->dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&m->ac);
    if (FAILED(hr)) { snprintf(err, errlen, "IAudioClient 0x%08lx", (unsigned long)hr); pk_mic_close(m); return NULL; }
    REFERENCE_TIME buf = 20000000; /* 2 s, enough to ride out a decode */
    WAVEFORMATEX want; fill_fmt(&want, PK_SR, 1);
    const DWORD conv = 0x80000000 /*AUTOCONVERTPCM*/ | 0x08000000 /*SRC_DEFAULT_QUALITY*/;
    hr = IAudioClient_Initialize(m->ac, AUDCLNT_SHAREMODE_SHARED, conv, buf, 0, &want, NULL);
    if (SUCCEEDED(hr)) { m->native_rate = PK_SR; m->native_ch = 1; m->is_float = 1; m->bits = 32; m->converting = 0; }
    else {
        WAVEFORMATEX *mix = NULL;
        IAudioClient_Release(m->ac); m->ac = NULL;
        hr = IMMDevice_Activate(m->dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&m->ac);
        if (FAILED(hr) || FAILED(IAudioClient_GetMixFormat(m->ac, &mix))) { snprintf(err, errlen, "GetMixFormat failed"); pk_mic_close(m); return NULL; }
        m->native_rate = mix->nSamplesPerSec; m->native_ch = mix->nChannels; m->bits = mix->wBitsPerSample;
        m->is_float = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
            (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && IsEqualGUID(&((WAVEFORMATEXTENSIBLE *)mix)->SubFormat, &PK_SUBTYPE_FLOAT));
        hr = IAudioClient_Initialize(m->ac, AUDCLNT_SHAREMODE_SHARED, 0, buf, 0, mix, NULL);
        CoTaskMemFree(mix);
        if (FAILED(hr)) { snprintf(err, errlen, "IAudioClient_Initialize 0x%08lx", (unsigned long)hr); pk_mic_close(m); return NULL; }
        m->converting = 1;
        m->hcap = 1 << 18; m->hist = malloc(sizeof(float) * m->hcap);
    }
    hr = IAudioClient_GetService(m->ac, &IID_IAudioCaptureClient, (void **)&m->cc);
    if (FAILED(hr)) { snprintf(err, errlen, "IAudioCaptureClient 0x%08lx", (unsigned long)hr); pk_mic_close(m); return NULL; }
    size_t dl = strlen(m->desc);
    snprintf(m->desc + dl, sizeof m->desc - dl, " (%d Hz %dch %s%s)", m->native_rate, m->native_ch,
             m->is_float ? "float" : "pcm", m->converting ? ", own resampler" : ", Windows SRC");
    return m;
}
const char *pk_mic_describe(pk_mic *m) { return m->desc; }
int pk_mic_start(pk_mic *m) { m->hn = 0; m->tpos = 0; m->gaps = 0; return FAILED(IAudioClient_Start(m->ac)) ? -1 : 0; }
void pk_mic_stop(pk_mic *m) { IAudioClient_Stop(m->ac); IAudioClient_Reset(m->ac); }

/* windowed-sinc streaming resample of m->hist into dst */
static int resample_drain(pk_mic *m, float *dst, int cap) {
    const double ratio = (double)PK_SR / m->native_rate, cutoff = ratio < 1 ? ratio : 1;
    const int r = (int)ceil(16 / cutoff);
    int n = 0;
    while (n < cap) {
        double t = m->tpos; int c = (int)floor(t);
        if (c + r >= m->hn) break;
        double acc = 0;
        for (int k = c - r + 1; k <= c + r; k++) {
            if (k < 0) continue;
            double d = (t - k) * cutoff, s = fabs(d) < 1e-9 ? 1.0 : sin(M_PI * d) / (M_PI * d);
            double wx = (t - k) / r, win = fabs(wx) >= 1 ? 0 : 0.5 + 0.5 * cos(M_PI * wx);
            acc += m->hist[k] * s * win;
        }
        dst[n++] = (float)(acc * cutoff);
        m->tpos += 1.0 / ratio;
    }
    int drop = (int)floor(m->tpos) - r; /* keep r samples of history */
    if (drop > 0) { memmove(m->hist, m->hist + drop, sizeof(float) * (m->hn - drop)); m->hn -= drop; m->tpos -= drop; }
    return n;
}

int pk_mic_read(pk_mic *m, float *dst, int cap) {
    int n = 0; UINT32 pkt = 0; HRESULT hr = S_OK;
    /* Eagle Ear C: stop at a full dst (the rest stays queued in WASAPI instead of
     * being dropped), count lost-audio gaps, and report a removed or disabled
     * device as -1 instead of returning 0 (silence) forever. */
    while (n < cap && SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(m->cc, &pkt)) && pkt > 0) {
        BYTE *data; UINT32 frames; DWORD flags;
        if (!m->converting && pkt > (UINT32)(cap - n)) break;   /* would not fit: leave it for the next read */
        if (FAILED(hr = IAudioCaptureClient_GetBuffer(m->cc, &data, &frames, &flags, NULL, NULL))) break;
        if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) m->gaps++;
        const int ch = m->native_ch, silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
        for (UINT32 i = 0; i < frames; i++) {
            float s = 0;
            if (!silent) for (int c = 0; c < ch; c++) {
                if (m->is_float) s += ((float *)data)[i * ch + c];
                else if (m->bits == 16) s += ((int16_t *)data)[i * ch + c] / 32768.f;
                else if (m->bits == 32) s += ((int32_t *)data)[i * ch + c] / 2147483648.f;
                else if (m->bits == 24) { const uint8_t *q = data + (i * ch + c) * 3; s += ((int32_t)((uint32_t)q[0] << 8 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 24) >> 8) / 8388608.f; }
            }
            s /= ch;
            if (!m->converting) { if (n < cap) dst[n++] = s; }
            else {
                if (m->hn == m->hcap) {
                    float *h2 = realloc(m->hist, sizeof(float) * m->hcap * 2);
                    if (!h2) continue;   /* out of memory: drop the sample rather than crash */
                    m->hist = h2; m->hcap *= 2;
                }
                m->hist[m->hn++] = s;
            }
        }
        IAudioCaptureClient_ReleaseBuffer(m->cc, frames);
        if (m->converting) n += resample_drain(m, dst + n, cap - n);
    }
    if (FAILED(hr) && n == 0) return -1;   /* AUDCLNT_E_DEVICE_INVALIDATED etc. */
    return n;
}
unsigned pk_mic_gaps(const pk_mic *m) { return m ? m->gaps : 0; }
void pk_mic_close(pk_mic *m) {
    if (!m) return;
    if (m->cc) IAudioCaptureClient_Release(m->cc);
    if (m->ac) IAudioClient_Release(m->ac);
    if (m->dev) IMMDevice_Release(m->dev);
    if (m->en) IMMDeviceEnumerator_Release(m->en);
    free(m->hist); free(m);
}

/* ------------------------------------------------------------ capture thread */
enum { CAPQ_NONE, CAPQ_OPEN, CAPQ_START, CAPQ_STOP, CAPQ_QUIT };
struct pk_cap {
    HANDLE th, wake, ack;
    volatile LONG req, rc, lost, overflow;
    volatile LONG64 w, r;            /* total samples written / read */
    float *ring; int n;
    pk_mic *mic; int running; float *tmp; unsigned gaps0;
    char msg[512];                   /* valid after the ack */
};
static void cap_ring_write(pk_cap *c, const float *x, int n) {   /* capture thread */
    LONG64 w = InterlockedCompareExchange64(&c->w, 0, 0), r = InterlockedCompareExchange64(&c->r, 0, 0);
    LONG64 room = c->n - (w - r);
    if (n > room) { InterlockedIncrement(&c->overflow); n = (int)room; }   /* caller 30 s behind: drop the newest */
    for (int i = 0; i < n; i++) c->ring[(w + i) % c->n] = x[i];
    InterlockedExchange64(&c->w, w + n);   /* full barrier: samples before the index */
}
static DWORD WINAPI cap_main(LPVOID arg) {
    pk_cap *c = arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        int req = (int)InterlockedExchange(&c->req, CAPQ_NONE);
        if (req != CAPQ_NONE) {
            LONG rc = 0;
            if ((req == CAPQ_OPEN || req == CAPQ_START) && !c->mic) {
                c->mic = pk_mic_open(c->msg, sizeof c->msg);
                if (!c->mic) rc = -1;
            }
            if (!rc && req == CAPQ_OPEN) snprintf(c->msg, sizeof c->msg, "%s", pk_mic_describe(c->mic));
            if (!rc && req == CAPQ_START && !c->running) {
                InterlockedExchange64(&c->r, InterlockedCompareExchange64(&c->w, 0, 0));   /* empty ring (the reader waits on the ack) */
                if (pk_mic_start(c->mic)) { snprintf(c->msg, sizeof c->msg, "microphone would not start"); pk_mic_close(c->mic); c->mic = NULL; rc = -1; }
                else { c->running = 1; c->gaps0 = 0; InterlockedExchange(&c->lost, 0); InterlockedExchange(&c->overflow, 0); snprintf(c->msg, sizeof c->msg, "%s", pk_mic_describe(c->mic)); }
            }
            if (req == CAPQ_STOP || req == CAPQ_QUIT) {
                if (c->running) { int k; while ((k = pk_mic_read(c->mic, c->tmp, PK_SR * 4)) > 0) cap_ring_write(c, c->tmp, k); c->gaps0 = pk_mic_gaps(c->mic); pk_mic_stop(c->mic); c->running = 0; }
                if (req == CAPQ_QUIT && c->mic) { pk_mic_close(c->mic); c->mic = NULL; }
            }
            InterlockedExchange(&c->rc, rc);
            SetEvent(c->ack);
            if (req == CAPQ_QUIT) return 0;
        }
        if (c->running) {
            int k = pk_mic_read(c->mic, c->tmp, PK_SR * 4);
            if (k > 0) cap_ring_write(c, c->tmp, k);
            else if (k < 0) { c->gaps0 = pk_mic_gaps(c->mic); pk_mic_stop(c->mic); pk_mic_close(c->mic); c->mic = NULL; c->running = 0; InterlockedExchange(&c->lost, 1); }
        }
        WaitForSingleObject(c->wake, c->running ? 10 : INFINITE);
    }
}
static int cap_call(pk_cap *c, int req) {
    InterlockedExchange(&c->req, req); SetEvent(c->wake);
    WaitForSingleObject(c->ack, INFINITE);
    return (int)InterlockedCompareExchange(&c->rc, 0, 0);
}
pk_cap *pk_cap_new(int ring_seconds, char *err, int errlen) {
    if (ring_seconds < 2) ring_seconds = 2;
    if (ring_seconds > 600) ring_seconds = 600;
    pk_cap *c = calloc(1, sizeof *c);
    if (c) { c->n = ring_seconds * PK_SR; c->ring = malloc(sizeof(float) * c->n); c->tmp = malloc(sizeof(float) * PK_SR * 4); }
    if (c && c->ring && c->tmp) {
        c->wake = CreateEventW(NULL, FALSE, FALSE, NULL); c->ack = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (c->wake && c->ack) c->th = CreateThread(NULL, 1 << 18, cap_main, c, 0, NULL);
        if (c->th) return c;
    }
    if (err) snprintf(err, errlen, "cannot start the capture thread (out of memory or resources)");
    if (c) { if (c->wake) CloseHandle(c->wake); if (c->ack) CloseHandle(c->ack); free(c->ring); free(c->tmp); free(c); }
    return NULL;
}
static int cap_msg_call(pk_cap *c, int req, char *msg, int msglen) {
    if (!c) { if (msg) snprintf(msg, msglen, "no capture"); return -1; }
    int rc = cap_call(c, req);
    if (msg) snprintf(msg, msglen, "%s", c->msg);
    return rc;
}
int pk_cap_open(pk_cap *c, char *msg, int msglen) { return cap_msg_call(c, CAPQ_OPEN, msg, msglen); }
int pk_cap_start(pk_cap *c, char *msg, int msglen) { return cap_msg_call(c, CAPQ_START, msg, msglen); }
void pk_cap_stop(pk_cap *c) { if (c) cap_call(c, CAPQ_STOP); }
int pk_cap_read(pk_cap *c, float *dst, int cap) {
    if (!c || !dst || cap <= 0) return 0;
    LONG64 w = InterlockedCompareExchange64(&c->w, 0, 0), r = InterlockedCompareExchange64(&c->r, 0, 0);
    int n = (int)(w - r < cap ? w - r : cap);
    if (n == 0 && InterlockedCompareExchange(&c->lost, 0, 0)) return -1;
    for (int i = 0; i < n; i++) dst[i] = c->ring[(r + i) % c->n];
    InterlockedExchange64(&c->r, r + n);
    return n;
}
unsigned pk_cap_lost_audio(const pk_cap *c) {
    if (!c) return 0;
    /* pk_mic_gaps is read on the capture thread at stop or loss; while running, the ring count is what the reader controls */
    return (unsigned)c->overflow + c->gaps0;
}
void pk_cap_free(pk_cap *c) {
    if (!c) return;
    cap_call(c, CAPQ_QUIT);
    WaitForSingleObject(c->th, INFINITE);
    CloseHandle(c->th); CloseHandle(c->wake); CloseHandle(c->ack);
    free(c->ring); free(c->tmp); free(c);
}
#else
struct pk_cap { int dummy; };
pk_cap *pk_cap_new(int s, char *err, int errlen) { (void)s; if (err) snprintf(err, errlen, "mic capture is WASAPI (Windows) only"); return NULL; }
int pk_cap_open(pk_cap *c, char *m, int l) { (void)c; if (m) snprintf(m, l, "mic capture is WASAPI (Windows) only"); return -1; }
int pk_cap_start(pk_cap *c, char *m, int l) { return pk_cap_open(c, m, l); }
void pk_cap_stop(pk_cap *c) { (void)c; }
int pk_cap_read(pk_cap *c, float *d, int n) { (void)c; (void)d; (void)n; return -1; }
unsigned pk_cap_lost_audio(const pk_cap *c) { (void)c; return 0; }
void pk_cap_free(pk_cap *c) { (void)c; }
struct pk_mic { int dummy; };
pk_mic *pk_mic_open(char *err, int errlen) { snprintf(err, errlen, "mic capture is WASAPI (Windows) only"); return NULL; }
int pk_mic_list(void) { printf("mic capture is WASAPI (Windows) only\n"); return -1; }
int pk_mic_start(pk_mic *m) { (void)m; return -1; }
int pk_mic_read(pk_mic *m, float *d, int c) { (void)m; (void)d; (void)c; return 0; }
void pk_mic_stop(pk_mic *m) { (void)m; }
void pk_mic_close(pk_mic *m) { (void)m; }
const char *pk_mic_describe(pk_mic *m) { (void)m; return "none"; }
unsigned pk_mic_gaps(const pk_mic *m) { (void)m; return 0; }
#endif
