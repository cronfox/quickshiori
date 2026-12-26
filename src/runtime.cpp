/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "runtime.h"
#include "quickjs-libc.h"
#include "quickshiori_module.h"

namespace {
// Scope each owned QuickJS reference around the C++ code that consumes it,
// including allocations and logging that may throw.
struct Value {
    JSContext* ctx;
    JSValue v;
    Value(JSContext* ctx, JSValue v) : ctx(ctx), v(v) {}
    ~Value() { JS_FreeValue(ctx, v); }
    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;
};

struct Text {
    JSContext* ctx;
    size_t len = 0;
    const char* data;
    Text(JSContext* ctx, JSValueConst v) : ctx(ctx), data(JS_ToCStringLen(ctx, &len, v)) {}
    ~Text() { if (data) JS_FreeCString(ctx, data); }
    Text(const Text&) = delete;
    Text& operator=(const Text&) = delete;
};

JSValue hook(JSContext* ctx, const char* name) {
    Value global(ctx, JS_GetGlobalObject(ctx));
    return JS_GetPropertyStr(ctx, global.v, name);
}

std::string error_frame(std::string_view input, std::string description) {
    const auto line = input.substr(0, input.find_first_of("\r\n"));
    const auto protocol = line.substr(line.rfind(' ') + 1);
    std::string reply = "SHIORI/3.0";
    if (protocol == "SAORI/1.0" || protocol == "PLUGIN/2.0" || protocol == "HEADLINE/2.0" ||
        (protocol.size() == 10 && protocol.starts_with("SHIORI/2.") &&
         protocol.back() >= '0' && protocol.back() <= '9')) {
        reply = protocol;
    }
    // A thrown string or stack trace must not introduce protocol headers.
    for (char& c : description) {
        if (c == '\r' || c == '\n' || c == '\0') c = ' ';
    }
    reply += " 500 Internal Server Error\r\nCharset: UTF-8\r\nSender: QuickShioriRuntime\r\n"
             "ErrorLevel: critical\r\nErrorDescription: ";
    reply += description;
    reply += "\r\n\r\n";
    return reply;
}
} // namespace

Runtime::~Runtime() {
    if (ctx_) JS_FreeContext(ctx_);
    if (rt_) {
        js_std_free_handlers(rt_);
        JS_FreeRuntime(rt_);
    }
}

std::string Runtime::exception() {
    if (!JS_HasException(ctx_)) return "QuickJS operation failed";
    Value error(ctx_, JS_GetException(ctx_));
    std::string message;
    Text detail(ctx_, error.v);
    if (detail.data) message.assign(detail.data, detail.len);
    // Both toString and a user-defined stack getter may themselves throw.
    if (!JS_HasException(ctx_) && JS_IsObject(error.v)) {
        Value stack(ctx_, JS_GetPropertyStr(ctx_, error.v, "stack"));
        if (JS_IsString(stack.v)) {
            Text trace(ctx_, stack.v);
            if (trace.data && trace.len) {
                if (!message.empty()) message += '\n';
                message.append(trace.data, trace.len);
            }
        }
    }
    if (JS_HasException(ctx_)) JS_FreeValue(ctx_, JS_GetException(ctx_));
    if (message.empty()) message = "JavaScript exception";
    return message;
}

bool Runtime::fail(const char* phase) {
    logger_.write(LogLevel::ERR, std::string(phase) + ": " + exception());
    return false;
}

bool Runtime::run_jobs() {
    // Do not enter QuickJS's blocking CLI event loop from a synchronous host.
    // A self-replenishing microtask queue must also yield back to the host.
    constexpr int jobs_per_turn = 1024;
    // Keep the first failure but still finish the current turn. Otherwise
    // queued exceptions from a failed hook can surface in the next request.
    JSValue failure = JS_HasException(ctx_) ? JS_GetException(ctx_) : JS_UNINITIALIZED;
    JSContext* job_ctx = nullptr;
    for (int i = 0; i < jobs_per_turn && JS_IsJobPending(rt_); ++i) {
        if (JS_ExecutePendingJob(rt_, &job_ctx) < 0) {
            JSValue error = JS_GetException(job_ctx);
            if (JS_IsUninitialized(failure)) failure = error;
            else JS_FreeValue(job_ctx, error);
        }
    }
    if (JS_IsUninitialized(failure)) return true;
    JS_Throw(ctx_, failure);
    return false;
}

bool Runtime::settle(JSValue module) {
    Value result(ctx_, module);
    if (JS_IsException(result.v) || !run_jobs()) return false;
    // ES module execution returns a promise even for a synchronous top-level
    // throw. Waiting for I/O here would deadlock a baseware load request.
    switch (JS_PromiseState(ctx_, result.v)) {
        case JS_PROMISE_REJECTED:
            JS_Throw(ctx_, JS_PromiseResult(ctx_, result.v));
            return false;
        case JS_PROMISE_PENDING:
            JS_ThrowTypeError(ctx_, "index.js did not finish synchronously");
            return false;
        default:
            return true;
    }
}

bool Runtime::init_libraries() {
    JSModuleDef* stdlib = js_init_module_std(ctx_, "qjs:std");
    JSModuleDef* os = js_init_module_os(ctx_, "qjs:os");
    if (!stdlib || !os || !js_init_module_quickshiori(ctx_, "quickshiori")) return false;

    // Instantiate before setting exports. Unlike the standalone CLI, an
    // unloadable library cannot own the process or leave detached workers,
    // signal handlers or terminal cleanup callbacks in unloaded code.
    if (!settle(JS_LoadModule(ctx_, "", "qjs:std", JS_UNDEFINED)) ||
        !settle(JS_LoadModule(ctx_, "", "qjs:os", JS_UNDEFINED))) return false;
    return JS_SetModuleExport(ctx_, stdlib, "exit", JS_UNDEFINED) == 0 &&
           JS_SetModuleExport(ctx_, os, "signal", JS_UNDEFINED) == 0 &&
           JS_SetModuleExport(ctx_, os, "ttySetRaw", JS_UNDEFINED) == 0 &&
           JS_SetModuleExport(ctx_, os, "Worker", JS_UNDEFINED) == 0;
}

JSValue Runtime::call(const char* name, std::optional<std::string_view> arg) {
    Value fn(ctx_, hook(ctx_, name));
    if (JS_IsException(fn.v)) return JS_EXCEPTION;
    if (JS_IsUndefined(fn.v) && std::string_view(name) != "__shiori_request") return JS_UNDEFINED;
    if (!JS_IsFunction(ctx_, fn.v)) return JS_ThrowTypeError(ctx_, "%s is not a function", name);
    if (!arg) return JS_Call(ctx_, fn.v, JS_UNDEFINED, 0, nullptr);
    Value argument(ctx_, JS_NewStringLen(ctx_, arg->data(), arg->size()));
    if (JS_IsException(argument.v)) return JS_EXCEPTION;
    return JS_Call(ctx_, fn.v, JS_UNDEFINED, 1, &argument.v);
}

bool Runtime::lifecycle(const char* name, std::optional<std::string_view> arg) {
    Value result(ctx_, call(name, arg));
    if (JS_IsException(result.v)) return fail(name);
    if (JS_IsPromise(result.v)) {
        logger_.write(LogLevel::ERR, std::string(name) + " must be synchronous");
        return false;
    }
    if (JS_IsBool(result.v) && !JS_ToBool(ctx_, result.v)) return false;
    return run_jobs() || fail(name);
}

bool Runtime::start(const std::string& dir) {
    rt_ = JS_NewRuntime();
    if (!rt_) return false;
#ifdef _WIN32
    // Host threads need not have the enlarged stack of the upstream qjs CLI.
    JS_SetMaxStackSize(rt_, 512 * 1024);
#endif
    js_std_init_handlers(rt_);
    ctx_ = JS_NewContext(rt_);
    if (!ctx_) return false;
    JS_SetContextOpaque(ctx_, &logger_);
    js_std_add_helpers(ctx_, 0, nullptr);
    modules_.install(rt_);
    Value global(ctx_, JS_GetGlobalObject(ctx_));
    JSValue path = JS_NewStringLen(ctx_, dir.data(), dir.size());
    if (JS_IsException(path) ||
        JS_DefinePropertyValueStr(ctx_, global.v, "__shiori_dir", path, JS_PROP_ENUMERABLE) < 0 ||
        !init_libraries() || JS_HasException(ctx_)) {
        return fail("initialization");
    }
    if (!settle(eval_entry())) return fail("entry module");
    if (!lifecycle("__shiori_load", dir)) return false;
    Value handler(ctx_, hook(ctx_, "__shiori_request"));
    if (JS_IsException(handler.v)) return fail("__shiori_request");
    if (!JS_IsFunction(ctx_, handler.v)) {
        logger_.write(LogLevel::ERR, "index.js must define globalThis.__shiori_request");
        return false;
    }
    return true;
}

qs_buffer Runtime::handle(std::string_view input, long& length) {
    JS_UpdateStackTop(rt_);
    auto error = [&](std::string message) {
        logger_.write(LogLevel::ERR, message);
        return copy_response(error_frame(input, std::move(message)), length);
    };
    Value result(ctx_, call("__shiori_request", input));
    if (!run_jobs() || JS_IsException(result.v)) return error(exception());
    // With an empty job queue this runs at most one already-due timer, never
    // sleeps, and cannot loop over another chain of self-scheduling promises.
    if (!JS_IsJobPending(rt_)) {
        const int status = js_std_loop_once(ctx_);
        if (!run_jobs() || status == -2) return error(exception());
    }
    if (JS_IsUndefined(result.v) || JS_IsNull(result.v)) return nullptr;
    if (!JS_IsString(result.v)) {
        return error("__shiori_request must synchronously return a string, null or undefined");
    }
    Text response(ctx_, result.v);
    if (!response.data) return error(exception());
    return copy_response({response.data, response.len}, length);
}

bool Runtime::stop() {
    JS_UpdateStackTop(rt_);
    return lifecycle("__shiori_unload", std::nullopt);
}
