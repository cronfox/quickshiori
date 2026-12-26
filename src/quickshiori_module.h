/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QUICKSHIORI_MODULE_H
#define QUICKSHIORI_MODULE_H

#include "quickjs.h"

// Register the built-in "quickshiori" C module with QuickJS.
// Before evaluating any JS, set JS_SetContextOpaque(ctx, &logger) with the
// session's Logger. It must remain alive until the context is freed.
JSModuleDef* js_init_module_quickshiori(JSContext* ctx, const char* module_name);

#endif // QUICKSHIORI_MODULE_H
