/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QUICKSHIORI_LOG_H
#define QUICKSHIORI_LOG_H

#include <filesystem>
#include <string>
#include <string_view>

// ---------------------------------------------------------------------------
// Log levels (ascending severity)
// ---------------------------------------------------------------------------
// NONE disables all output.
enum class LogLevel {
    DEBUG = 0,
    INFO  = 1,
    WARN  = 2,
    ERR   = 3,
    NONE  = 4
};

const char* log_level_str(LogLevel level);
LogLevel log_level_from_str(std::string_view name);

struct Logger {
    explicit Logger(std::string dir);
    void write(LogLevel level, const std::string& message);

    LogLevel level = LogLevel::INFO;
    bool file_output = true;

private:
    std::filesystem::path path_;
};

#endif // QUICKSHIORI_LOG_H
