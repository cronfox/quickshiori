/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifdef _WIN32
#include <windows.h>
#endif
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <utility>

#include "quickshiori_log.h"

static constexpr std::string_view kLevelNames[] = {"debug", "info", "warn", "error", "none"};

const char* log_level_str(LogLevel level) {
    return kLevelNames[static_cast<size_t>(level)].data();
}

LogLevel log_level_from_str(std::string_view name) {
    for (size_t i = 0; i < std::size(kLevelNames); ++i) {
        const auto level = kLevelNames[i];
        if (name.size() == level.size() &&
            std::equal(name.begin(), name.end(), level.begin(), [](char a, char b) {
                return (a >= 'A' && a <= 'Z' ? a + ('a' - 'A') : a) == b;
            })) {
            return static_cast<LogLevel>(i);
        }
    }
    return LogLevel::INFO;
}

#ifdef _WIN32
static std::wstring to_wide(const std::string& utf8) {
    int count = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (!count) return {};
    std::wstring wide(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), count);
    wide.pop_back();
    return wide;
}
#endif

Logger::Logger(std::string dir) {
#ifdef _WIN32
    path_ = to_wide(dir);
#else
    path_ = std::move(dir);
#endif
    if (!path_.empty()) path_ /= "kashiwazaki.log";
}

static void debug_output(const char* name, const std::string& message) {
#ifdef _WIN32
    std::string line = "[QuickShiori][";
    line.append(name).append("] ").append(message).push_back('\n');
    OutputDebugStringW(to_wide(line).c_str());
#else
    flockfile(stderr);
    std::fprintf(stderr, "[QuickShiori][%s] ", name);
    std::fwrite(message.data(), 1, message.size(), stderr);
    std::fputc('\n', stderr);
    funlockfile(stderr);
#endif
}

void Logger::write(LogLevel severity, const std::string& message) {
    if (severity < level || severity == LogLevel::NONE) return;
    const char* name = log_level_str(severity);
    debug_output(name, message);
    if (!file_output || path_.empty()) return;

    std::ofstream file(path_, std::ios::app | std::ios::binary);
    if (!file) {
        debug_output("error", "Cannot open kashiwazaki.log for append");
        return;
    }

    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char timestamp[32];
    const auto stamp_size = std::strftime(timestamp, sizeof(timestamp), "[%Y-%m-%d %H:%M:%S]", &local);
    file << timestamp << '[' << name << "] ";

    // Keep stack frames aligned under the message, with one CRLF per line.
    const auto indent = stamp_size + std::char_traits<char>::length(name) + 3;
    std::string_view remaining(message);
    while (!remaining.empty()) {
        auto end = remaining.find_first_of("\r\n");
        file << remaining.substr(0, end);
        if (end == std::string_view::npos) break;
        const char separator = remaining[end];
        remaining.remove_prefix(end + 1);
        if (separator == '\n' && !remaining.empty()) {
            file << "\r\n";
            file.width(indent);
            file << ' ';
        }
    }
    file << "\r\n";
}
