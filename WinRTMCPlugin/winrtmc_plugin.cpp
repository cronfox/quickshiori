/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "runtime.h"
#include "quickjs-libc.h"
#include "quickjs_winrtmc.h"

extern "C" {
    extern const uint32_t qjsc_entry_size;
    extern const uint8_t qjsc_entry[];
}

JSValue Runtime::eval_entry() {
    if (!js_init_module_winrtmc(ctx_)) return JS_EXCEPTION;
    JSValue module = JS_ReadObject(ctx_, qjsc_entry, qjsc_entry_size, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(module)) return module;
    if (JS_ResolveModule(ctx_, module) < 0 || js_module_set_import_meta(ctx_, module, false, true) < 0) {
        JS_FreeValue(ctx_, module);
        return JS_EXCEPTION;
    }
    return JS_EvalFunction(ctx_, module);
}
