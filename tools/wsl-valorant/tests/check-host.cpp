// SPDX-License-Identifier: GPL-3.0-only
// No ShellExecute call is compiled into this executable.
#define DELAYOS_TEST
#include "../riot-host.cpp"
#include <cassert>
#include <cstdio>

namespace {
int calls;
bool record(const wchar_t *target, const wchar_t *args, const wchar_t *dir) {
    assert(expected(target, args));
    assert(std::wstring(dir) + L"\\RiotClientServices.exe" == target);
    calls++;
    return true;
}

void mark_request(const wchar_t *event) {
    wchar_t filename[MAX_PATH]{};
    auto count = GetModuleFileNameW(nullptr, filename, MAX_PATH);
    assert(count && count < MAX_PATH);
    std::wstring path(filename);
    path += L".events";
    FILE *file = _wfopen(path.c_str(), L"a");
    assert(file);
    fprintf(file, "%ls\n", event);
    fclose(file);
}
}

int wmain(int argc, wchar_t **argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    if (argc == 2) {
        int rc = request(argv[1], record);
        if (rc == READY) mark_request(calls == 1 ? L"play" : L"check");
        CoUninitialize();
        return rc;
    }
    std::wstring target;
    assert(read_shortcut(target) == READY);
    assert(expected(target, options));
    assert(!expected(target, L"--launch-product=other"));
    assert(!expected(target, L"--launch-product=valorant --launch-patchline=live --extra"));
    assert(!expected(L"\\\\host\\share\\RiotClientServices.exe", options));
    assert(!expected(L"C:\\SomeOtherApp.exe", options));
    assert(!expected(L"C:\\Client\\..\\RiotClientServices.exe", options));
    assert(!expected(L"C:\\Client\\data:RiotClientServices.exe", options));
    assert(!signed_by_riot(L"C:\\Windows\\System32\\cmd.exe", nullptr));
    assert(!signed_by_riot(L"C:\\missing-file-for-delayos-test.exe", nullptr));
    assert(request(L"", record) == USAGE_ERROR);
    assert(request(L"--play --anything", record) == USAGE_ERROR);
    assert(request(L"--check", record) == READY && calls == 0);
    assert(request(L"--play", record) == READY && calls == 1);
    assert(request(L"--play", [](auto, auto, auto) { return false; }) == START_FAILED);
    CoUninitialize();
    puts("Host checks passed. Game launches replaced with an in-process recorder.");
    return 0;
}
