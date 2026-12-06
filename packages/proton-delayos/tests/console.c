/* Proton smoke test: a console program (built 64- and 32-bit with mingw-w64).
 * Checks the basics a game launcher touches: arguments, environment, files, threads, time, a computed
 * result that must not depend on the compiler target. Prints "OK <bits> <checksum>" and exits 0. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static DWORD WINAPI worker(LPVOID p)
{
    volatile unsigned *v = p;
    for (unsigned i = 0; i < 1000000; i++) *v = *v * 1103515245u + 12345u;
    return 0;
}

int main(int argc, char **argv)
{
    unsigned sum = 0;
    char path[MAX_PATH], tmp[MAX_PATH], buf[64];
    /* integer + floating point work: the result is fixed */
    for (unsigned i = 1; i <= 100000; i++) sum = sum * 31u + i;
    double d = 0;
    for (int i = 1; i <= 1000; i++) d += 1.0 / ((double)i * i);
    if (d < 1.643 || d > 1.645) { printf("FAIL float %f\n", d); return 1; }

    /* a file round trip in %TEMP% */
    if (!GetTempPathA(sizeof(tmp), tmp) || !GetTempFileNameA(tmp, "dly", 0, path)) { printf("FAIL tempfile\n"); return 1; }
    HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (f == INVALID_HANDLE_VALUE) { printf("FAIL createfile %lu\n", GetLastError()); return 1; }
    DWORD n; const char msg[] = "delayos proton smoke";
    if (!WriteFile(f, msg, sizeof msg, &n, NULL) || n != sizeof msg) { printf("FAIL write\n"); return 1; }
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    memset(buf, 0, sizeof buf);
    if (!ReadFile(f, buf, sizeof msg, &n, NULL) || n != sizeof msg || strcmp(buf, msg)) { printf("FAIL read\n"); return 1; }
    CloseHandle(f);

    /* two threads */
    unsigned a = 1, b = 2; HANDLE t[2];
    t[0] = CreateThread(NULL, 0, worker, (LPVOID)&a, 0, NULL);
    t[1] = CreateThread(NULL, 0, worker, (LPVOID)&b, 0, NULL);
    if (WaitForMultipleObjects(2, t, TRUE, 30000) != WAIT_OBJECT_0) { printf("FAIL threads\n"); return 1; }

    /* environment and time */
    if (!GetEnvironmentVariableA("WINEPREFIX", buf, sizeof buf) && !GetEnvironmentVariableA("SystemRoot", buf, sizeof buf)) {
        printf("FAIL env\n"); return 1;
    }
    LARGE_INTEGER q1, q2, fq; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&q1); Sleep(20); QueryPerformanceCounter(&q2);
    double ms = (q2.QuadPart - q1.QuadPart) * 1000.0 / fq.QuadPart;
    if (ms < 15 || ms > 2000) { printf("FAIL timer %.1f ms\n", ms); return 1; }

    printf("OK %d %08x %08x %d\n", (int)(sizeof(void *) * 8), sum, a ^ b, argc > 1 ? atoi(argv[1]) : 0);
    return 0;
}
