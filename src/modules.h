/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QUICKSHIORI_MODULES_H
#define QUICKSHIORI_MODULES_H

#include <filesystem>
#include <string>
#include <vector>

#include <quickjs.h>

// The runtime holds a pointer to this loader. Native finalizers can run during
// JS_FreeRuntime, so the session must destroy its loader afterwards.
class ModuleLoader {
public:
    explicit ModuleLoader(std::string dir);
    ~ModuleLoader();
    ModuleLoader(const ModuleLoader&) = delete;
    ModuleLoader& operator=(const ModuleLoader&) = delete;

    void install(JSRuntime* rt);
    JSValue eval_entry(JSContext* ctx);

private:
    static char* normalize(JSContext* ctx, const char* base, const char* name, void* opaque);
    static JSModuleDef* load(JSContext* ctx, const char* name, void* opaque, JSValueConst attributes);

    std::filesystem::path dir_;
    std::vector<void*> handles_;
};

#endif
