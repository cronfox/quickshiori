/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef QUICKSHIORI_H
#define QUICKSHIORI_H

#ifdef _WIN32
#include <windows.h>
typedef HGLOBAL qs_buffer;
#define QS_CALL __cdecl
#ifdef QUICKSHIORI_BUILD
#define QS_API __declspec(dllexport)
#else
#define QS_API __declspec(dllimport)
#endif
#else
typedef char* qs_buffer;
#define QS_CALL
#define QS_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

// The receiver owns each buffer, including on failure. Lengths are byte counts
// (not including a trailing NUL). Use fixed GlobalAlloc on Windows, malloc on POSIX.
QS_API int QS_CALL loadu(qs_buffer dir, long len);
QS_API int QS_CALL load(qs_buffer dir, long len);
QS_API qs_buffer QS_CALL request(qs_buffer input, long* len);
QS_API int QS_CALL unload(void);

// YAYA-compatible instance IDs are positive. Slot zero is reserved for the API above.
QS_API long QS_CALL multi_loadu(qs_buffer dir, long len);
QS_API long QS_CALL multi_load(qs_buffer dir, long len);
QS_API qs_buffer QS_CALL multi_request(long id, qs_buffer input, long* len);
QS_API int QS_CALL multi_unload(long id);

#ifndef _WIN32
// YAYA resolves these for a POSIX SAORI named quickshiori.dll.
QS_API long quickshiori_saori_load(qs_buffer dir, long len);
QS_API qs_buffer quickshiori_saori_request(long id, qs_buffer input, long* len);
QS_API int quickshiori_saori_unload(long id);
#endif

#ifdef __cplusplus
}
#endif

#endif // QUICKSHIORI_H
