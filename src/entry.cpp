/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "runtime.h"

JSValue Runtime::eval_entry() {
    return modules_.eval_entry(ctx_);
}
