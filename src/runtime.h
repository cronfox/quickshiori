/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QUICKSHIORI_RUNTIME_H
#define QUICKSHIORI_RUNTIME_H

#include "modules.h"
#include "quickshiori.h"
#include "quickshiori_log.h"
#include <optional>
#include <string_view>

// No QuickJS objects may outlive the VM. The loader (including native module
// code) and the logger must both remain alive while finalizers are running.
class Runtime {
public:
    explicit Runtime(const std::string& dir) : logger_(dir), modules_(dir) {}
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    bool start(const std::string& dir);
    qs_buffer handle(std::string_view input, long& length);
    bool stop();

private:
    JSValue eval_entry(); // linked separately for index.js and the embedded plugin
    bool settle(JSValue result);
    bool init_libraries();
    JSValue call(const char* name, std::optional<std::string_view> arg);
    bool lifecycle(const char* name, std::optional<std::string_view> arg);
    bool run_jobs();
    std::string exception();
    bool fail(const char* phase);

    Logger logger_;
    ModuleLoader modules_;
    JSRuntime* rt_ = nullptr;
    JSContext* ctx_ = nullptr;
};

qs_buffer copy_response(std::string_view bytes, long& length);

#endif // QUICKSHIORI_RUNTIME_H
