// SPDX-License-Identifier: GPL-3.0-only
// A Windows-side one-shot launcher. No game process access or background service.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wintrust.h>
#include <softpub.h>
#include <string>
#include "status.h"

namespace {
constexpr wchar_t options[] = L"--launch-product=valorant --launch-patchline=live";

bool signed_by_riot(const wchar_t *path, HANDLE file) {
    WINTRUST_FILE_INFO info{};
    info.cbStruct = sizeof info;
    info.pcwszFilePath = path;
    info.hFile = file;
    WINTRUST_DATA data{};
    data.cbStruct = sizeof data;
    data.dwUIChoice = WTD_UI_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &info;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    data.dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID policy = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    bool valid = false;
    if (WinVerifyTrust(nullptr, &policy, &data) == ERROR_SUCCESS) {
        auto provider = WTHelperProvDataFromStateData(data.hWVTStateData);
        auto signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
        auto cert = signer ? WTHelperGetProvCertFromChain(signer, 0) : nullptr;
        wchar_t name[256]{};
        if (cert && cert->pCert && CertGetNameStringW(cert->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE,
                                                     0, nullptr, name, 256) > 1)
            valid = wcscmp(name, L"Riot Games, Inc.") == 0;
    }
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr, &policy, &data);
    return valid;
}

bool expected(const std::wstring &target, const wchar_t *args) {
    if (target.size() < 4 || target[1] != L':' || target[2] != L'\\' ||
        target.find_first_of(L"\"/:", 2) != std::wstring::npos ||
        target.find(L"\\..\\") != std::wstring::npos ||
        wcscmp(args, options) != 0) return false;
    auto name = target.substr(target.find_last_of(L'\\') + 1);
    return !_wcsicmp(name.c_str(), L"RiotClientServices.exe") &&
           GetDriveTypeW(target.substr(0, 3).c_str()) == DRIVE_FIXED;
}

int read_shortcut(std::wstring &target) {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_CommonPrograms, 0, nullptr, &folder)))
        return NO_LINK;
    std::wstring path = std::wstring(folder) + L"\\Riot Games\\VALORANT.lnk";
    CoTaskMemFree(folder);
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return NO_LINK;
    IShellLinkW *link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&link)))) return BAD_LINK;
    IPersistFile *file = nullptr;
    wchar_t exe[MAX_PATH]{}, args[1024]{};
    bool ok = SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file))) &&
              SUCCEEDED(file->Load(path.c_str(), STGM_READ)) &&
              link->GetPath(exe, MAX_PATH, nullptr, SLGP_RAWPATH) == S_OK &&
              SUCCEEDED(link->GetArguments(args, 1024));
    if (file) file->Release();
    link->Release();
    if (!ok || !expected(exe, args)) return BAD_LINK;
    target = exe;
    return READY;
}

// The test build injects a recorder instead of starting any Windows program.
using OpenClient = bool (*)(const wchar_t *, const wchar_t *, const wchar_t *);
int request(const wchar_t *action, OpenClient open_client) {
    bool play = wcscmp(action, L"--play") == 0;
    if (!play && wcscmp(action, L"--check") != 0) return USAGE_ERROR;
    std::wstring target;
    int result = read_shortcut(target);
    if (result != READY) return result;
    // Hold a read-only handle, denying writes/deletes until dispatch completes.
    HANDLE file = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return NO_CLIENT;
    if (!signed_by_riot(target.c_str(), file)) result = BAD_SIGNATURE;
    else if (play && !open_client(target.c_str(), options,
                                  target.substr(0, target.find_last_of(L'\\')).c_str()))
        result = START_FAILED;
    CloseHandle(file);
    return result;
}
}

#ifndef DELAYOS_TEST
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR action, int) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return BAD_LINK;
    int result = request(action, [](const wchar_t *file, const wchar_t *args, const wchar_t *dir) {
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", file, args, dir,
                                                       SW_SHOWNORMAL)) > 32;
    });
    CoUninitialize();
    return result;
}
#endif
