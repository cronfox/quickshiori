/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <iterator>
#include <new>
#include <stdexcept>
#include <string>

#include "quickshiori_log.h"
#include "quickshiori_module.h"
#include "version.h"

namespace {

Logger& logger(JSContext* ctx) {
    return *static_cast<Logger*>(JS_GetContextOpaque(ctx));
}

struct JsText {
    JSContext* ctx;
    const char* data = nullptr;
    size_t size = 0;

    JsText(JSContext* ctx, JSValueConst value) : ctx(ctx) {
        // Convert explicitly: JS_ToCStringLen alone can fall back to an Error's
        // message when its custom toString throws, losing the JS exception.
        JSValue text = JS_ToString(ctx, value);
        if (JS_IsException(text)) return;
        data = JS_ToCStringLen(ctx, &size, text);
        JS_FreeValue(ctx, text);
    }
    ~JsText() {
        if (data) JS_FreeCString(ctx, data);
    }
    JsText(const JsText&) = delete;
    JsText& operator=(const JsText&) = delete;
};

bool read_level(JSContext* ctx, JSValueConst value, LogLevel& level) {
    JsText text(ctx, value);
    if (!text.data) return false;
    level = log_level_from_str({text.data, text.size});
    return true;
}

JSValue write_log(JSContext* ctx, LogLevel level, int argc, JSValueConst* argv, int start) {
    try {
        std::string message;
        for (int i = start; i < argc; ++i) {
            JsText text(ctx, argv[i]);
            if (!text.data) return JS_EXCEPTION;
            if (i != start) message.push_back(' ');
            message.append(text.data, text.size);
        }
        logger(ctx).write(level, message);
        return JS_UNDEFINED;
    } catch (const std::bad_alloc&) {
        return JS_ThrowOutOfMemory(ctx);
    } catch (const std::length_error&) {
        return JS_ThrowRangeError(ctx, "Log entry too long");
    }
}

JSValue js_log(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    LogLevel level = LogLevel::INFO;
    if (argc && !read_level(ctx, argv[0], level)) return JS_EXCEPTION;
    return write_log(ctx, level, argc, argv, 1);
}

template <LogLevel level>
JSValue js_log_at(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return write_log(ctx, level, argc, argv, 0);
}

JSValue js_set_level(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Logger& log = logger(ctx);
    LogLevel next = log.level;
    if (argc && !read_level(ctx, argv[0], next)) return JS_EXCEPTION;
    JSValue previous = JS_NewString(ctx, log_level_str(log.level));
    if (!JS_IsException(previous)) log.level = next;
    return previous;
}

JSValue js_set_file_output(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    Logger& log = logger(ctx);
    bool previous = log.file_output;
    if (argc) {
        int enabled = JS_ToBool(ctx, argv[0]);
        if (enabled < 0) return JS_EXCEPTION;
        log.file_output = enabled != 0;
    }
    return JS_NewBool(ctx, previous);
}

const JSCFunctionListEntry kFunctions[] = {
    JS_CFUNC_DEF("log",           1, js_log),
    JS_CFUNC_DEF("debug",         0, js_log_at<LogLevel::DEBUG>),
    JS_CFUNC_DEF("info",          0, js_log_at<LogLevel::INFO>),
    JS_CFUNC_DEF("warn",          0, js_log_at<LogLevel::WARN>),
    JS_CFUNC_DEF("error",         0, js_log_at<LogLevel::ERR>),
    JS_CFUNC_DEF("setLevel",      1, js_set_level),
    JS_CFUNC_DEF("setFileOutput", 1, js_set_file_output),
};

int define_string(JSContext* ctx, JSValueConst obj, const char* key, const char* value) {
    JSValue text = JS_NewString(ctx, value);
    if (JS_IsException(text)) return -1;
    return JS_DefinePropertyValueStr(ctx, obj, key, text, JS_PROP_C_W_E);
}

int init_exports(JSContext* ctx, JSModuleDef* module) {
    if (JS_SetModuleExportList(ctx, module, kFunctions, std::size(kFunctions)) < 0 ||
        JS_HasException(ctx)) return -1;

    JSValue process = JS_NewObject(ctx);
    if (JS_IsException(process)) return -1;
    JSValue versions = JS_NewObject(ctx);
    if (JS_IsException(versions) ||
        JS_DefinePropertyValueStr(ctx, process, "versions", versions, JS_PROP_C_W_E) < 0 ||
        // process owns versions from here on.
        define_string(ctx, process, "version", QUICKSHIORI_VERSION) < 0 ||
        define_string(ctx, versions, "quickshiori", QUICKSHIORI_VERSION) < 0 ||
        define_string(ctx, versions, "quickjs-ng", JS_GetVersion()) < 0) {
        JS_FreeValue(ctx, process);
        return -1;
    }
    return JS_SetModuleExport(ctx, module, "process", process);
}

} // namespace

JSModuleDef* js_init_module_quickshiori(JSContext* ctx, const char* module_name) {
    JSModuleDef* module = JS_NewCModule(ctx, module_name, init_exports);
    if (!module || JS_AddModuleExportList(ctx, module, kFunctions, std::size(kFunctions)) < 0 ||
        JS_AddModuleExport(ctx, module, "process") < 0) return nullptr;
    return module;
}
