/* Proton CPU-side benchmark (Wine work that does not touch the GPU), for -O2/-O3 A/B runs.
 *   bench.exe spawn N   CreateProcess of this program N times, one after the other (process start + exit)
 *   bench.exe file N    N rounds of: write 64 KiB, flush, read it back, in one temporary file
 *   bench.exe sync N    two threads hand a token back and forth N times through two auto-reset events
 *                       (with ntsync: kernel sync objects); then N uncontended mutex lock/unlock pairs
 *   bench.exe child     what "spawn" starts: returns at once
 * Prints "<mode> <N> <milliseconds>". */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    } else { fprintf(stderr, "unknown mode %s\n", argv[1]); return 2; }

    printf("%s %d %.1f\n", argv[1], n, now_ms() - t0);
    return 0;
}
