/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "runtime.h"
#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <vector>
#ifndef _WIN32
#include <malloc.h>
#endif

namespace {
namespace fs = std::filesystem;

// The host transfers ownership even on a failed load, invalid id or null reply.
struct Input {
    qs_buffer data;
    ~Input() {
#ifdef _WIN32
        if (data) GlobalFree(data);
#else
        std::free(data);
#endif
    }
    bool valid(long size) const {
        if (!data || size < 0) return false;
#ifdef _WIN32
        return static_cast<size_t>(size) <= GlobalSize(data);
#else
        return static_cast<size_t>(size) <= malloc_usable_size(data);
#endif
    }
};

std::string directory(std::string_view bytes, bool utf8) {
    if (bytes.empty() || bytes.find('\0') != std::string_view::npos) return {};
#ifdef _WIN32
    const UINT codepage = utf8 ? CP_UTF8 : CP_OEMCP;
    const int len = static_cast<int>(bytes.size());
    const int count = MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, bytes.data(), len, nullptr, 0);
    if (!count) return {};
    std::wstring wide(count, L'\0');
    if (!MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, bytes.data(), len, wide.data(), count)) return {};
    fs::path path(std::move(wide));
#else
    (void)utf8; // Both YAYA POSIX entry points receive UTF-8.
    std::string native(bytes);
    std::replace(native.begin(), native.end(), '\\', '/');
    fs::path path(std::move(native));
#endif
    std::error_code error;
    path = fs::absolute(path, error).lexically_normal();
    if (error) return {};
    if (!path.has_filename() && path.has_relative_path()) path = path.parent_path();
    const auto result = path.generic_u8string();
    return {reinterpret_cast<const char*>(result.data()), result.size()};
}

// A shared library can be called by different host threads. Serialize entry,
// but reject reentry from JS/native callbacks instead of destroying a live VM.
std::mutex gate;
thread_local bool inside = false;
std::vector<std::unique_ptr<Runtime>> instances(1);

template<class F>
auto invoke(F operation) noexcept -> decltype(operation()) {
    if (inside) return {};
    try {
        std::lock_guard lock(gate);
        struct Scope {
            Scope() { inside = true; }
            ~Scope() { inside = false; }
        } scope;
        return operation();
    } catch (const std::exception& error) {
        // C++ filesystem/allocation failures must not unwind through a C host.
        std::fprintf(stderr, "QuickShiori: %s\n", error.what());
        return {};
    }
}

long open_instance(qs_buffer buffer, long len, bool utf8, bool multi) {
    const Input input{buffer};
    if (len <= 0 || !input.valid(len)) return 0;
    return invoke([&]() -> long {
        if (!multi && !utf8 && instances[0]) return 1; // legacy load following loadu
        const auto dir = directory({static_cast<const char*>(buffer), static_cast<size_t>(len)}, utf8);
        if (dir.empty()) return 0;
        size_t id = 0;
        if (multi) {
            id = 1;
            while (id < instances.size() && instances[id]) ++id;
            if (id > LONG_MAX) return 0;
            if (id == instances.size()) instances.emplace_back();
        } else if (instances[0]) {
            // As in YAYA, an explicit loadu starts a fresh default instance.
            auto previous = std::move(instances[0]);
            if (!previous->stop()) return 0;
        }
        auto vm = std::make_unique<Runtime>(dir);
        if (!vm->start(dir)) return 0;
        instances[id] = std::move(vm);
        return multi ? static_cast<long>(id) : 1;
    });
}

qs_buffer dispatch(long id, qs_buffer buffer, long* len) {
    const Input input{buffer};
    if (!len) return nullptr;
    const long size = *len;
    *len = 0;
    if (id < 0 || !input.valid(size)) return nullptr;
    return invoke([&]() -> qs_buffer {
        const size_t index = static_cast<size_t>(id);
        if (index >= instances.size() || !instances[index]) return nullptr;
        return instances[index]->handle({static_cast<const char*>(buffer), static_cast<size_t>(size)}, *len);
    });
}

int close_instance(long id) {
    return invoke([&]() -> int {
        const size_t index = static_cast<size_t>(id);
        if (index >= instances.size() || !instances[index]) return id == 0;
        auto vm = std::move(instances[index]);
        return vm->stop();
    });
}
} // namespace

qs_buffer copy_response(std::string_view bytes, long& length) {
    if (bytes.empty() || bytes.size() > LONG_MAX) return nullptr;
#ifdef _WIN32
    auto output = GlobalAlloc(GMEM_FIXED, bytes.size() + 1);
#else
    auto output = static_cast<char*>(std::malloc(bytes.size() + 1));
#endif
    if (!output) return nullptr;
    std::memcpy(output, bytes.data(), bytes.size());
    static_cast<char*>(output)[bytes.size()] = '\0';
    length = static_cast<long>(bytes.size());
    return output;
}

extern "C" {
int QS_CALL loadu(qs_buffer dir, long len) { return static_cast<int>(open_instance(dir, len, true, false)); }
int QS_CALL load(qs_buffer dir, long len) { return static_cast<int>(open_instance(dir, len, false, false)); }
qs_buffer QS_CALL request(qs_buffer input, long* len) { return dispatch(0, input, len); }
int QS_CALL unload() { return close_instance(0); }

long QS_CALL multi_loadu(qs_buffer dir, long len) { return open_instance(dir, len, true, true); }
long QS_CALL multi_load(qs_buffer dir, long len) { return open_instance(dir, len, false, true); }
qs_buffer QS_CALL multi_request(long id, qs_buffer input, long* len) {
    return dispatch(id > 0 ? id : -1, input, len);
}
int QS_CALL multi_unload(long id) { return id > 0 && close_instance(id); }

#ifndef _WIN32
long quickshiori_saori_load(qs_buffer dir, long len) { return open_instance(dir, len, true, true); }
qs_buffer quickshiori_saori_request(long id, qs_buffer input, long* len) {
    return dispatch(id > 0 ? id : -1, input, len);
}
int quickshiori_saori_unload(long id) { return id > 0 && close_instance(id); }
#endif
}
