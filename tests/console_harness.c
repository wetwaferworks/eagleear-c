/* Eagle Ear C: regression test for the --mic stop key, with no window.
 * Run it as a hidden console process (CreateNoWindow): it owns a windowless
 * console, puts key events into that console's input buffer, and runs
 *   eagle_ear_c.exe --enter-test SECS [--legacy]
 * with the console (or NUL) as stdin. No microphone and no model are used.
 *   console_harness.exe path\to\eagle_ear_c.exe
 * Cases:
 *  1 stale Enter in the buffer, legacy logic     -> expect STOPPED at ~0 s (the bug)
 *  2 stale Enter in the buffer, fixed logic       -> expect NO-STOP
 *  3 fresh Enter 1.0 s after start, fixed logic   -> expect STOPPED at ~1 s
 *  4 stdin = an already-closed pipe, legacy       -> expect STOPPED at ~0 s (the bug)
 *  5 stdin = an already-closed pipe, fixed        -> expect NO-STOP */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static void put_key(HANDLE in, WORD vk, WCHAR ch, BOOL down) {
    INPUT_RECORD r; DWORD w; memset(&r, 0, sizeof r);
    r.EventType = KEY_EVENT; r.Event.KeyEvent.bKeyDown = down; r.Event.KeyEvent.wRepeatCount = 1;
    r.Event.KeyEvent.wVirtualKeyCode = vk; r.Event.KeyEvent.wVirtualScanCode = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    r.Event.KeyEvent.uChar.UnicodeChar = ch;
    WriteConsoleInputW(in, &r, 1, &w);
}
static void put_enter(HANDLE in) { put_key(in, VK_RETURN, L'\r', TRUE); put_key(in, VK_RETURN, L'\r', FALSE); }

typedef struct { HANDLE in; DWORD delay_ms; } later_t;
static DWORD WINAPI enter_later(LPVOID p) { later_t *l = p; Sleep(l->delay_ms); put_enter(l->in); return 0; }

static int run(const char *exe, const char *args, HANDLE in, char *out, int cap) {
    char cmd[1200]; snprintf(cmd, sizeof cmd, "\"%s\" %s", exe, args);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd, wr; CreatePipe(&rd, &wr, &sa, 0); SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA si; PROCESS_INFORMATION pi; memset(&si, 0, sizeof si); si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = in; si.hStdOutput = wr; si.hStdError = wr;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi)) { CloseHandle(rd); CloseHandle(wr); return -1; }
    CloseHandle(wr);
    DWORD got, n = 0; while (n < (DWORD)cap - 1 && ReadFile(rd, out + n, cap - 1 - n, &got, NULL) && got) n += got;
    out[n] = 0; while (n && (out[n - 1] == '\n' || out[n - 1] == '\r')) out[--n] = 0;
    WaitForSingleObject(pi.hProcess, 15000); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); CloseHandle(rd);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: console_harness eagle_ear_c.exe\n"); return 2; }
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE in = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (in == INVALID_HANDLE_VALUE) { printf("FAIL no console (run with CreateNoWindow, not detached)\n"); return 2; }
    char out[512]; int fails = 0;
    struct { const char *name, *args; int stale, later_ms, use_nul, expect_stop; double lo, hi; } c[] = {
        { "1 stale Enter, legacy", "--enter-test 3 --legacy", 1, 0, 0, 1, 0.0, 0.5 },
        { "2 stale Enter, fixed",  "--enter-test 3",          1, 0, 0, 0, 0.0, 0.0 },
        { "3 fresh Enter at 1 s, fixed", "--enter-test 5",    0, 1000, 0, 1, 0.8, 2.5 },
        { "4 stdin closed pipe, legacy", "--enter-test 3 --legacy", 0, 0, 1, 1, 0.0, 0.5 },
        { "5 stdin closed pipe, fixed",  "--enter-test 3",          0, 0, 1, 0, 0.0, 0.0 },
    };
    for (int i = 0; i < 5; i++) {
        FlushConsoleInputBuffer(in);
        if (c[i].stale) put_enter(in);
        HANDLE th = NULL; later_t l = { in, (DWORD)c[i].later_ms };
        if (c[i].later_ms) th = CreateThread(NULL, 0, enter_later, &l, 0, NULL);
        HANDLE prd = NULL, pwr = NULL;
        if (c[i].use_nul) { CreatePipe(&prd, &pwr, &sa, 0); CloseHandle(pwr); }   /* reader sees end of input at once */
        int rr = run(argv[1], c[i].args, c[i].use_nul ? prd : in, out, sizeof out);
        if (prd) CloseHandle(prd);
        if (rr) { printf("FAIL %s: cannot start\n", c[i].name); fails++; continue; }
        if (th) { WaitForSingleObject(th, INFINITE); CloseHandle(th); }
        double t = -1; int stopped = sscanf(out, "STOPPED after %lfs", &t) == 1;
        int ok = c[i].expect_stop ? (stopped && t >= c[i].lo && t <= c[i].hi) : (!stopped && strstr(out, "NO-STOP") != NULL);
        printf("%s %s: %s\n", ok ? "PASS" : "FAIL", c[i].name, out); if (!ok) fails++;
    }
    printf("%d PASS / %d FAIL\n", 5 - fails, fails);
    return fails ? 1 : 0;
}
