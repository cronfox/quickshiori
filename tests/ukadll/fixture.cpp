/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifdef _WIN32
#include <windows.h>
#define EXPORT extern "C" __declspec(dllexport)
#define CALL __cdecl
#else
#define EXPORT extern "C" __attribute__((visibility("default")))
#define CALL
#endif

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

namespace {
std::string consume(char *data, long length) {
    std::string value(data, static_cast<size_t>(length));
#ifdef _WIN32
    GlobalFree(data);
#else
    std::free(data);
#endif
    return value;
}

char *reply(std::string_view value, long *length) {
    // Only the length is authoritative: do not append a terminator.
    const size_t bytes = value.empty() ? 1 : value.size();
#ifdef _WIN32
    auto *buffer = static_cast<char *>(GlobalAlloc(GMEM_FIXED, bytes));
#else
    auto *buffer = static_cast<char *>(std::malloc(bytes));
#endif
    if (!buffer) std::abort();
    if (!value.empty()) std::memcpy(buffer, value.data(), value.size());
    *length = static_cast<long>(value.size());
    return buffer;
}

#if defined(ECHO) || defined(LEGACY) || defined(NAMED)
std::string directory;
#endif
} // namespace

#if defined(ECHO) || defined(LEGACY)
static int active;
static bool fail_unload;

#ifdef ECHO
EXPORT int CALL load(char *data, long length) {
    consume(data, length);
    return 0; // loadu takes precedence
}
EXPORT int CALL loadu(char *data, long length) {
#else
// A partial multi-instance ABI must not override the usable standard one.
EXPORT long CALL multi_loadu(char *data, long length) {
    consume(data, length);
    return -1;
}
EXPORT int CALL load(char *data, long length) {
#endif
    directory = consume(data, length);
    if (directory == "reject") return 0;
    ++active;
    return 1;
}

#ifdef ECHO
EXPORT char *CALL execute(char *data, long *length) {
    const auto text = consume(data, *length);
    return reply(text.starts_with("GET Version HEADLINE/") ? "execute version" : "execute headline", length);
}
#endif

EXPORT int CALL unload() {
    --active;
    const int ok = !fail_unload;
    fail_unload = false;
    return ok;
}

EXPORT char *CALL request(char *data, long *length) {
    const auto input = consume(data, *length);
    if (input == "active") return reply(std::to_string(active), length);
    if (input == "cwd") {
        const auto cwd = (std::filesystem::current_path() / "").u8string();
        return reply({reinterpret_cast<const char *>(cwd.data()), cwd.size()}, length);
    }
    if (input == "dir") return reply(directory, length);
    if (input == "fail-unload") {
        fail_unload = true;
        return reply("armed", length);
    }
    if (input == "negative" || input == "oversize") {
        auto *result = reply("x", length);
        *length = input == "negative" ? -1 : 2048;
        return result;
    }
    if (input == "null" || input.find("\r\nArgument0: null\r\n") != std::string::npos) return nullptr;
    if (input.starts_with("GET Version SAORI/1.0\r\n")) {
        if (directory == "version-204") return reply("SAORI/1.0 204 No Content\r\n\r\n", length);
        return reply(directory == "wrong-version" ? "SAORI/2.0 200 OK\r\n\r\n" : "SAORI/1.0 200 OK\r\n\r\n", length);
    }
    if (input.starts_with("EXECUTE SAORI/1.0\r\n")) {
        if (input.find("\r\nCharset: UTF-8\r\n") == std::string::npos ||
            input.find("\r\nSecurityLevel: Local\r\n") == std::string::npos ||
            !input.ends_with("\r\nArgument0: a: b\r\nArgument1: 三\r\n\r\n")) {
            return reply("SAORI/1.0 400 Bad Request\r\n\r\n", length);
        }
        return reply("SAORI/1.0 200 OK\r\nResult: https://example.org:123/a: b\r\nValue0: 三\r\nValue2: two: three\r\n\r\n", length);
    }
    return reply(input, length);
}
#elif defined(HEADLINE)
EXPORT char *CALL execute(char *data, long *length) {
    if (consume(data, *length) != "GET Headline HEADLINE/2.0\r\n\r\n") return nullptr;
    return reply("HEADLINE/2.0 200 OK\r\nCharset: UTF-8\r\nHeadline: one: two\r\nHeadline: 三\r\n\r\n", length);
}
#elif defined(NAMED)
static constexpr long kId = 0x123456789L;
EXPORT long uka_named_saori_load(char *data, long length) {
    directory = consume(data, length);
    return kId;
}
EXPORT char *uka_named_saori_request(long id, char *data, long *length) {
    const auto input = consume(data, *length);
    if (id != kId) return nullptr;
    return reply(input == "dir" ? directory : input, length);
}
EXPORT int uka_named_saori_unload(long id) {
    return id == kId;
}
#elif defined(UKA_MULTI) || defined(UKA_MULTI_LEGACY)
static std::string directories[2];

EXPORT char *CALL request(char *data, long *length) {
    consume(data, *length);
    return reply("wrong: selected single-instance ABI", length);
}

#ifdef UKA_MULTI
EXPORT int CALL CI_check_failed() { return 0; }
EXPORT int CALL multi_CI_check_failed(long) { return 0; }
EXPORT long CALL multi_load(char *data, long length) {
    consume(data, length);
    return -1; // multi_loadu must win when both exist.
}
EXPORT long CALL multi_loadu(char *data, long length) {
#else
EXPORT long CALL multi_load(char *data, long length) {
#endif
    const auto path = consume(data, length);
    if (path == "reject") return 0;
    for (long i = 0; i < 2; ++i) {
        if (directories[i].empty()) {
            directories[i] = path;
            return i + 1;
        }
    }
    return -1;
}

EXPORT char *CALL multi_request(long id, char *data, long *length) {
#if defined(_WIN32) || !defined(UKA_MULTI)
    consume(data, *length);
#else
    // As in YAYA, the caller releases the input on a successful POSIX request.
    (void)data;
#endif
    if (id < 1 || id > 2 || directories[id - 1].empty()) return nullptr;
    return reply(directories[id - 1], length);
}

EXPORT int CALL multi_unload(long id) {
    if (id < 1 || id > 2 || directories[id - 1].empty()) return 0;
    directories[id - 1].clear();
    return 1;
}
#elif defined(UKA_ADAPTER)
extern "C" int CI_check_failed();
EXPORT char *request(char *data, long *length) {
    // Force a real DT_NEEDED edge. Allocate the response before consuming the
    // request so a reused address cannot hide an erroneous second free.
    auto *result = reply(CI_check_failed() ? "error" : "adapter", length);
    std::free(data);
    return result;
}
#elif defined(RETAINED_REQUEST)
EXPORT int CI_check_failed() { return 0; }
EXPORT int multi_CI_check_failed(long) { return 0; }
EXPORT char *request(char *data, long *length) {
    const std::string_view input(data, static_cast<size_t>(*length));
    if (input == "null") {
        std::free(data);
        return nullptr;
    }
    if (input == "alias") return data;
    return reply(input, length);
}
#elif defined(INVALID_MODULE)
EXPORT int CALL load(char *data, long length) {
    consume(data, length);
    return 1;
}
#else
EXPORT char *CALL request(char *data, long *length) {
    return reply(consume(data, *length), length);
}
#endif
