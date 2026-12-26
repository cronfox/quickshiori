/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include <windows.h>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "quickjs.h"

namespace {
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
using View = std::unique_ptr<const void, decltype(&UnmapViewOfFile)>;

static std::optional<std::string> acp_to_utf8(const char* bytes, int length) {
    if (!length) return std::string{};
    int count = MultiByteToWideChar(CP_ACP, 0, bytes, length, nullptr, 0);
    if (!count) return std::nullopt;
    std::wstring wide(count, L'\0');
    if (!MultiByteToWideChar(CP_ACP, 0, bytes, length, wide.data(), count)) return std::nullopt;
    int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, nullptr, 0, nullptr, nullptr);
    if (!size) return std::nullopt;
    std::string result(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, wide.data(), count, result.data(), size, nullptr, nullptr)) {
        return std::nullopt;
    }
    return result;
}

static std::optional<std::string> read_mapping(const wchar_t* name, const wchar_t* mutex_name, bool utf8) {
    Handle mutex(OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, mutex_name), CloseHandle);
    // Older basewares can lack a mutex; never bypass one that is busy or inaccessible.
    if (!mutex && GetLastError() != ERROR_FILE_NOT_FOUND) return std::nullopt;
    if (mutex) {
        DWORD result = WaitForSingleObject(mutex.get(), 100);
        if (result != WAIT_OBJECT_0 && result != WAIT_ABANDONED) return std::nullopt;
    }
    std::unique_ptr<void, decltype(&ReleaseMutex)> lock(mutex.get(), ReleaseMutex);
    Handle mapping(OpenFileMappingW(FILE_MAP_READ, FALSE, name), CloseHandle);
    if (!mapping) return std::nullopt;
    View view(MapViewOfFile(mapping.get(), FILE_MAP_READ, 0, 0, 0), UnmapViewOfFile);
    if (!view) return std::nullopt;

    // UKADOC FMO: the first DWORD is total allocated capacity, including the
    // header and terminator. Never treat it as a string length or include padding.
    MEMORY_BASIC_INFORMATION region{};
    uint32_t capacity;
    if (!VirtualQuery(view.get(), &region, sizeof region) || region.State != MEM_COMMIT ||
        region.RegionSize < sizeof capacity) return std::nullopt;
    std::memcpy(&capacity, view.get(), sizeof capacity);
    if (capacity <= sizeof capacity || capacity > region.RegionSize || capacity > 65536) return std::nullopt;
    const char* data = static_cast<const char*>(view.get()) + sizeof capacity;
    const auto* end = static_cast<const char*>(std::memchr(data, '\0', capacity - sizeof capacity));
    if (!end) return std::nullopt;
    if (utf8) return std::string(data, end);
    return acp_to_utf8(data, static_cast<int>(end - data));
}

static std::optional<std::string> read_fmo() {
    auto unicode = read_mapping(L"SakuraUnicode", L"SakuraUnicodeFMO", true);
    if (unicode) return unicode;
    return read_mapping(L"Sakura", L"SakuraFMO", false);
}

static JSValue js_is_running(JSContext* ctx, JSValueConst, int, JSValueConst*) {
    for (auto name : { L"ssp", L"sakura" }) {
        Handle mutex(OpenMutexW(SYNCHRONIZE, FALSE, name), CloseHandle);
        if (mutex) return JS_TRUE;
    }
    return JS_FALSE;
}

using Fields = std::unordered_map<std::string, std::string_view>;
using Entries = std::unordered_map<std::string_view, Fields>;

static Entries parse_entries(std::string_view data) {
    Entries entries;
    while (!data.empty()) {
        auto length = data.find_first_of("\r\n");
        auto line = data.substr(0, length);
        data.remove_prefix(length == data.npos ? data.size() : length + 1);
        auto dot = line.find('.');
        auto delimiter = line.find('\x01');
        if (!dot || dot == line.npos || delimiter == line.npos || delimiter <= dot + 1) continue;
        auto field = line.substr(dot + 1, delimiter - dot - 1);
        if (field == "id") continue; // The identifier belongs to the entry, not the field list.
        entries[line.substr(0, dot)][std::string(field)] = line.substr(delimiter + 1);
    }
    return entries;
}

static bool define_field(JSContext* ctx, JSValueConst obj, const char* key, std::string_view value) {
    JSValue text = JS_NewStringLen(ctx, value.data(), value.size());
    return !JS_IsException(text) && JS_DefinePropertyValueStr(ctx, obj, key, text, JS_PROP_C_W_E) >= 0;
}

static JSValue js_read_fmo(JSContext* ctx, JSValueConst, int, JSValueConst*) try {
    auto raw = read_fmo();
    if (!raw) return JS_NewArray(ctx);
    auto entries = parse_entries(*raw);
    JSValue result = JS_NewArray(ctx);
    if (JS_IsException(result)) return JS_EXCEPTION;
    uint32_t index = 0;
    for (const auto& [id, fields] : entries) {
        JSValue entry = JS_NewObject(ctx);
        bool ok = !JS_IsException(entry) && define_field(ctx, entry, "id", id);
        for (const auto& [key, value] : fields) {
            if (!ok) break;
            ok = define_field(ctx, entry, key.c_str(), value);
        }
        if (!ok || JS_DefinePropertyValueUint32(ctx, result, index++, entry, JS_PROP_C_W_E) < 0) {
            if (!ok) JS_FreeValue(ctx, entry);
            JS_FreeValue(ctx, result);
            return JS_EXCEPTION;
        }
    }
    return result;
} catch (const std::bad_alloc&) {
    return JS_ThrowOutOfMemory(ctx);
}

static JSValue js_read_fmo_raw(JSContext* ctx, JSValueConst, int, JSValueConst*) try {
    auto raw = read_fmo();
    return raw ? JS_NewStringLen(ctx, raw->data(), raw->size()) : JS_NULL;
} catch (const std::bad_alloc&) {
    return JS_ThrowOutOfMemory(ctx);
}

static const JSCFunctionListEntry ukafmo_funcs[] = {
    JS_CFUNC_DEF("isRunning", 0, js_is_running),
    JS_CFUNC_DEF("readFMO", 0, js_read_fmo),
    JS_CFUNC_DEF("readFMORaw", 0, js_read_fmo_raw),
};

static int js_ukafmo_module_init(JSContext* ctx, JSModuleDef* m) {
    return JS_SetModuleExportList(ctx, m, ukafmo_funcs, std::size(ukafmo_funcs));
}
} // namespace

extern "C" __declspec(dllexport) JSModuleDef* js_init_module(JSContext* ctx, const char* module_name) {
    JSModuleDef* m = JS_NewCModule(ctx, module_name, js_ukafmo_module_init);
    if (!m || JS_AddModuleExportList(ctx, m, ukafmo_funcs, std::size(ukafmo_funcs)) < 0) return nullptr;
    return m;
}
