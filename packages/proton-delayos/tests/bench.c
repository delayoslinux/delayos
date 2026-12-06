/* Proton CPU-side benchmark (Wine work that does not touch the GPU), for -O2/-O3 A/B runs.
 *   bench.exe spawn N   CreateProcess of this program N times, one after the other (process start + exit)
 *   bench.exe file N    N rounds of: write 64 KiB, flush, read it back, in one temporary file
 *   bench.exe sync N    two threads hand a token back and forth N times through two auto-reset events
 *                       (with ntsync: kernel sync objects); then N uncontended mutex lock/unlock pairs
 *   bench.exe pingpong N  the first half of "sync" alone (cross-thread wakeups)
 *   bench.exe mutex N   the second half of "sync" alone (uncontended mutex)
 *   bench.exe event N   N waits on a set event + reset/set + a zero-timeout poll of an unset event
 *   bench.exe wfmo N    N WaitForMultipleObjects (wait-all and wait-any) on 4 set events
 *   bench.exe contend N 4 threads take one mutex N times in all, with a little work inside
 *   bench.exe heap N   N rounds of 256 HeapAlloc + 128 HeapReAlloc + 256 HeapFree of mixed sizes (ntdll heap)
 *   bench.exe reg N     N rounds of RegSetValueEx + RegQueryValueEx + RegEnumValue in HKCU (wineserver)
 *   bench.exe str N     N rounds of UTF-8 <-> UTF-16 conversion, CharUpperW, CompareStringW and lstrlenW
 *   bench.exe crt N     N rounds of qsort (4096 ints), 64 x snprintf + strtod, memcpy 64 KiB (Wine's msvcrt)
 *   bench.exe gdi N     N rounds of 64 brushes + rectangles + text into a memory DC (Wine's GDI, no window)
 *   bench.exe child     what "spawn" starts: returns at once
 * Prints "<mode> <N> <milliseconds>". */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }

static double now_ms(void)
{
    static LARGE_INTEGER f; LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return c.QuadPart * 1000.0 / f.QuadPart;
}

static HANDLE ev_a, ev_b; static int rounds;
static DWORD WINAPI pong(LPVOID p)
{
    (void)p;
    for (int i = 0; i < rounds; i++) { WaitForSingleObject(ev_a, INFINITE); SetEvent(ev_b); }
    return 0;
}

static HANDLE contend_mutex; static volatile long contend_counter;
static DWORD WINAPI contend_worker(LPVOID p)
{
    (void)p;
    for (int i = 0; i < rounds; i++) {
        WaitForSingleObject(contend_mutex, INFINITE);
        long c = contend_counter; for (volatile int k = 0; k < 50; k++) {} contend_counter = c + 1;
        ReleaseMutex(contend_mutex);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "child")) return 0;
    if (argc < 3) { fprintf(stderr, "usage: bench spawn|file|sync N\n"); return 2; }
    int n = atoi(argv[2]); double t0 = now_ms();

    if (!strcmp(argv[1], "spawn")) {
        char self[MAX_PATH], cmd[MAX_PATH + 16];
        GetModuleFileNameA(NULL, self, sizeof self);
        snprintf(cmd, sizeof cmd, "\"%s\" child", self);
        for (int i = 0; i < n; i++) {
            STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi;
            if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { printf("FAIL spawn %lu\n", GetLastError()); return 1; }
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            if (code) { printf("FAIL child exit %lu\n", code); return 1; }
        }
    } else if (!strcmp(argv[1], "file")) {
        char tmp[MAX_PATH], path[MAX_PATH]; static char wbuf[65536], rbuf[65536];
        for (int i = 0; i < (int)sizeof wbuf; i++) wbuf[i] = (char)(i * 7);
        GetTempPathA(sizeof tmp, tmp); GetTempFileNameA(tmp, "dlb", 0, path);
        HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (f == INVALID_HANDLE_VALUE) { printf("FAIL open\n"); return 1; }
        for (int i = 0; i < n; i++) {
            DWORD k;
            SetFilePointer(f, 0, NULL, FILE_BEGIN);
            if (!WriteFile(f, wbuf, sizeof wbuf, &k, NULL) || k != sizeof wbuf) { printf("FAIL write\n"); return 1; }
            FlushFileBuffers(f);
            SetFilePointer(f, 0, NULL, FILE_BEGIN);
            if (!ReadFile(f, rbuf, sizeof rbuf, &k, NULL) || k != sizeof rbuf || memcmp(wbuf, rbuf, sizeof rbuf)) { printf("FAIL read\n"); return 1; }
        }
        CloseHandle(f);
    } else if (!strcmp(argv[1], "sync")) {
        rounds = n;
        ev_a = CreateEventA(NULL, FALSE, FALSE, NULL); ev_b = CreateEventA(NULL, FALSE, FALSE, NULL);
        HANDLE t = CreateThread(NULL, 0, pong, NULL, 0, NULL);
        for (int i = 0; i < n; i++) { SetEvent(ev_a); WaitForSingleObject(ev_b, INFINITE); }
        WaitForSingleObject(t, INFINITE);
        HANDLE m = CreateMutexA(NULL, FALSE, NULL);
        for (int i = 0; i < n; i++) { WaitForSingleObject(m, INFINITE); ReleaseMutex(m); }
    } else if (!strcmp(argv[1], "pingpong")) {
        rounds = n;
        ev_a = CreateEventA(NULL, FALSE, FALSE, NULL); ev_b = CreateEventA(NULL, FALSE, FALSE, NULL);
        HANDLE t = CreateThread(NULL, 0, pong, NULL, 0, NULL);
        for (int i = 0; i < n; i++) { SetEvent(ev_a); WaitForSingleObject(ev_b, INFINITE); }
        WaitForSingleObject(t, INFINITE);
    } else if (!strcmp(argv[1], "mutex")) {
        HANDLE m = CreateMutexA(NULL, FALSE, NULL);
        for (int i = 0; i < n; i++) { WaitForSingleObject(m, INFINITE); ReleaseMutex(m); }
    } else if (!strcmp(argv[1], "event")) {
        /* the common game pattern: wait on an event that is already set, set/reset it, poll an unset one */
        HANDLE e = CreateEventA(NULL, TRUE, TRUE, NULL), u = CreateEventA(NULL, TRUE, FALSE, NULL);
        for (int i = 0; i < n; i++) {
            if (WaitForSingleObject(e, INFINITE) != WAIT_OBJECT_0 || WaitForSingleObject(u, 0) != WAIT_TIMEOUT) { printf("FAIL event\n"); return 1; }
            ResetEvent(e); SetEvent(e);
        }
    } else if (!strcmp(argv[1], "wfmo")) {
        HANDLE h[4]; for (int k = 0; k < 4; k++) h[k] = CreateEventA(NULL, TRUE, TRUE, NULL);
        for (int i = 0; i < n; i++) {
            if (WaitForMultipleObjects(4, h, TRUE, INFINITE) > WAIT_OBJECT_0 + 3) { printf("FAIL wfmo\n"); return 1; }
            WaitForMultipleObjects(4, h, FALSE, INFINITE);
        }
    } else if (!strcmp(argv[1], "contend")) {
        /* 4 worker threads take turns on one mutex (the main thread waits): contended wakeups */
        contend_mutex = CreateMutexA(NULL, FALSE, NULL); rounds = n / 4;
        HANDLE t[4]; for (int k = 0; k < 4; k++) t[k] = CreateThread(NULL, 0, contend_worker, NULL, 0, NULL);
        WaitForMultipleObjects(4, t, TRUE, INFINITE);
        if (contend_counter != (long)rounds * 4) { printf("FAIL contend %ld\n", contend_counter); return 1; }
    } else if (!strcmp(argv[1], "heap")) {
        HANDLE h = GetProcessHeap(); void *p[256]; unsigned seed = 1;
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < 256; k++) { seed = seed * 1103515245u + 12345u; p[k] = HeapAlloc(h, 0, 16 + (seed >> 16) % 4096); }
            for (int k = 0; k < 256; k += 2) p[k] = HeapReAlloc(h, 0, p[k], 64 + k * 8);
            for (int k = 0; k < 256; k++) { if (!p[k]) { printf("FAIL heap\n"); return 1; } HeapFree(h, 0, p[k]); }
        }
    } else if (!strcmp(argv[1], "reg")) {
        HKEY k; char name[32], data[64]; DWORD type, len, nlen;
        if (RegCreateKeyExA(HKEY_CURRENT_USER, "Software\\DelayOSBench", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL)) { printf("FAIL reg\n"); return 1; }
        for (int i = 0; i < n; i++) {
            snprintf(name, sizeof name, "v%d", i % 32); snprintf(data, sizeof data, "value %d", i);
            RegSetValueExA(k, name, 0, REG_SZ, (const BYTE *)data, (DWORD)strlen(data) + 1);
            len = sizeof data;
            if (RegQueryValueExA(k, name, NULL, &type, (BYTE *)data, &len)) { printf("FAIL regquery\n"); return 1; }
            nlen = sizeof name; len = sizeof data; RegEnumValueA(k, i % 8, name, &nlen, NULL, &type, (BYTE *)data, &len);
        }
        RegCloseKey(k); RegDeleteKeyA(HKEY_CURRENT_USER, "Software\\DelayOSBench");
    } else if (!strcmp(argv[1], "str")) {
        /* Latin, Korean, accented and Chinese text */
        static const char *src = "DelayOS \xed\x85\x8c\xec\x8a\xa4\xed\x8a\xb8 benchmark \xc3\xa9\xc3\xa0 \xe4\xb8\xad\xe6\x96\x87 string with some length 0123456789";
        WCHAR w[256], w2[256]; char back[512]; unsigned acc = 0;
        for (int i = 0; i < n; i++) {
            int l = MultiByteToWideChar(CP_UTF8, 0, src, -1, w, 256);
            memcpy(w2, w, l * sizeof(WCHAR)); CharUpperW(w2);
            acc += CompareStringW(LOCALE_USER_DEFAULT, NORM_IGNORECASE, w, -1, w2, -1);
            acc += WideCharToMultiByte(CP_UTF8, 0, w2, -1, back, sizeof back, NULL, NULL) + lstrlenW(w);
        }
        if (!acc) { printf("FAIL str\n"); return 1; }
    } else if (!strcmp(argv[1], "crt")) {
        static int arr[4096]; static char buf[65536], buf2[65536]; char line[128]; double acc = 0;
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < 4096; k++) arr[k] = (int)((k * 2654435761u + i) & 0xffffff);
            qsort(arr, 4096, sizeof arr[0], cmp_int);
            for (int k = 0; k < 64; k++) { snprintf(line, sizeof line, "%d %.6f x", arr[k], arr[k] / 3.0); acc += strtod(strchr(line, ' ') + 1, NULL); }
            memcpy(buf2, buf, sizeof buf); buf[i & 0xffff] = (char)buf2[(i * 7) & 0xffff] + 1;
        }
        if (acc < 0) { printf("FAIL crt\n"); return 1; }
    } else if (!strcmp(argv[1], "gdi")) {
        HDC dc = CreateCompatibleDC(NULL); BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), 512, -512, 1, 32, BI_RGB } }; void *bits;
        HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
        if (!bm) { printf("FAIL gdi\n"); return 1; }
        SelectObject(dc, bm);
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 64; k++) {
                HBRUSH b = CreateSolidBrush(RGB(k * 4, i & 255, 128)); RECT r = { k * 7, k * 5, k * 7 + 100, k * 5 + 60 };
                FillRect(dc, &r, b); DeleteObject(b);
                TextOutA(dc, k * 7, k * 5, "DelayOS", 7);
            }
        DeleteObject(bm); DeleteDC(dc);
    } else { fprintf(stderr, "unknown mode %s\n", argv[1]); return 2; }

    printf("%s %d %.1f\n", argv[1], n, now_ms() - t0);
    return 0;
}
