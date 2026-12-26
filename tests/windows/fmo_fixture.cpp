/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <windows.h>
#include <process.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>

using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
using View = std::unique_ptr<void, decltype(&UnmapViewOfFile)>;

static constexpr DWORD kCapacity = 65536;
static constexpr int kOccupied = 77;

static void fill(void* view, uint32_t size, const char* text) {
    std::memset(view, 'x', kCapacity);
    std::memcpy(view, &size, sizeof size);
    std::memcpy(static_cast<char*>(view) + sizeof size, text, std::strlen(text) + 1);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return 1;
    Handle base(CreateMutexW(nullptr, FALSE, L"ssp"), CloseHandle);
    if (!base) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return kOccupied;
    Handle mutex(CreateMutexW(nullptr, TRUE, L"SakuraUnicodeFMO"), CloseHandle);
    if (!mutex) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return kOccupied;
    Handle unicode(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kCapacity, L"SakuraUnicode"), CloseHandle);
    if (!unicode) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return kOccupied;
    // Older basewares provide only the mapping, without a matching mutex.
    Handle legacy(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kCapacity, L"Sakura"), CloseHandle);
    if (!legacy) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return kOccupied;
    View utf8(MapViewOfFile(unicode.get(), FILE_MAP_WRITE, 0, 0, 0), UnmapViewOfFile);
    View ansi(MapViewOfFile(legacy.get(), FILE_MAP_WRITE, 0, 0, 0), UnmapViewOfFile);
    if (!utf8 || !ansi) return 1;

    // _wspawnv joins arguments with spaces. The forwarded arguments are file
    // paths and --script, so none can contain a quote or end in a backslash.
    std::vector<std::wstring> quoted;
    quoted.reserve(argc - 1);
    std::vector<const wchar_t*> command(argc, nullptr);
    for (int i = 1; i < argc; ++i) {
        quoted.emplace_back(std::wstring(L"\"") + argv[i] + L"\"");
        command[i - 1] = quoted.back().c_str();
    }
    auto run = [&](const wchar_t* scenario) {
        std::fwprintf(stderr, L"FMO case: %ls\n", scenario);
        return _wputenv_s(L"QS_FMO_CASE", scenario) == 0 && _wspawnv(_P_WAIT, argv[1], command.data()) == 0;
    };
    fill(ansi.get(), kCapacity, "ssp_fmo_header_00004468_000f0dea.name\001Legacy\r\n");
    // The header is the allocation size, not the text length. Leave garbage after NUL.
    fill(utf8.get(), 512,
        "ssp_fmo_header_00004468_000f0dea.name\001テスト\r\n"
        "ssp_fmo_header_00004468_000f0dea.sakura.surface\0014\r\n"
        "ssp_fmo_header_00004468_000f0dea.__proto__\001literal\r\n"
        "ssp_fmo_header_00004468_000f0dea.id\001ignored\r\nmalformed\r\n");
    if (!run(L"busy") || !ReleaseMutex(mutex.get()) || !run(L"unicode")) return 1;
    if (WaitForSingleObject(mutex.get(), 0) != WAIT_OBJECT_0) return 1;
    fill(utf8.get(), UINT32_MAX, "bad");
    if (!ReleaseMutex(mutex.get()) || !run(L"overflow")) return 1;
    if (WaitForSingleObject(mutex.get(), 0) != WAIT_OBJECT_0) return 1;
    fill(utf8.get(), 7, "bad"); // NUL would be one byte beyond the declared region.
    if (!ReleaseMutex(mutex.get()) || !run(L"truncated")) return 1;
    ansi.reset();
    legacy.reset();
    return run(L"invalid") ? 0 : 1;
}
