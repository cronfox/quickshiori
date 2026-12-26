/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <bit>
#include <cstdint>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>

#include <quickjs-libc.h>

#include "modules.h"

namespace {
namespace fs = std::filesystem;

fs::path from_utf8(std::string_view name) {
#ifdef _WIN32
    return fs::path(std::u8string(name.begin(), name.end()));
#else
    return fs::path(name);
#endif
}

#ifdef _WIN32
std::string utf8(const fs::path& path) {
    auto bytes = path.generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
#else
const std::string& utf8(const fs::path& path) {
    return path.native();
}
#endif

// Never let filesystem or allocation errors escape through QuickJS's C callbacks.
template<class T, class F>
T checked(JSContext* ctx, T failure, F run) {
    try {
        return run();
    } catch (const std::bad_alloc&) {
        JS_ThrowOutOfMemory(ctx);
    } catch (const std::exception& error) {
        JS_ThrowPlainError(ctx, "%s", error.what());
    }
    return failure;
}

// js_module_load takes ownership of this buffer, including for byte imports.
uint8_t* read_file(JSContext* ctx, size_t* length, const char* name) {
    return checked<uint8_t*>(ctx, nullptr, [&]() -> uint8_t* {
        std::ifstream file(from_utf8(name), std::ios::binary | std::ios::ate);
        const std::streamoff size = file.tellg();
        if (size < 0 || static_cast<uintmax_t>(size) >= SIZE_MAX || !file.seekg(0)) {
            JS_ThrowReferenceError(ctx, "cannot open module '%s'", name);
            return nullptr;
        }
        auto* bytes = static_cast<uint8_t*>(js_malloc(ctx, static_cast<size_t>(size) + 1));
        if (!bytes) return nullptr;
        if (!file.read(reinterpret_cast<char*>(bytes), size)) {
            js_free(ctx, bytes);
            JS_ThrowReferenceError(ctx, "cannot read module '%s'", name);
            return nullptr;
        }
        bytes[size] = 0;
        *length = static_cast<size_t>(size);
        return bytes;
    });
}

bool native(const fs::path& path) {
#ifdef _WIN32
    return path.extension() == ".dll";
#else
    return path.extension() == ".so";
#endif
}

fs::path find_file(fs::path path) {
    path = path.lexically_normal();
#ifndef _WIN32
    if (path.extension() == ".dll") path.replace_extension(".so");
#endif
    if (fs::is_regular_file(path)) return path;
    if (native(path)) return {};
    for (const char* ext : {".js", ".mjs"}) {
        auto file = path;
        file += ext;
        if (fs::is_regular_file(file)) return file;
    }
    if (fs::is_directory(path)) {
        for (const char* index : {"index.js", "index.mjs"}) {
            auto file = path / index;
            if (fs::is_regular_file(file)) return file;
        }
    }
    return {};
}

// Read only fields from the JSON itself, not a script's Object.prototype.
JSValue field(JSContext* ctx, JSValueConst object, const char* key) {
    if (!JS_IsObject(object)) return JS_UNDEFINED;
    JSAtom atom = JS_NewAtom(ctx, key);
    if (atom == JS_ATOM_NULL) return JS_EXCEPTION;
    JSPropertyDescriptor desc;
    int found = JS_GetOwnProperty(ctx, &desc, object, atom);
    JS_FreeAtom(ctx, atom);
    if (found < 0) return JS_EXCEPTION;
    if (!found) return JS_UNDEFINED;
    JS_FreeValue(ctx, desc.getter);
    JS_FreeValue(ctx, desc.setter);
    return desc.value;
}

JSValue package_entry(JSContext* ctx, JSValueConst manifest) {
    JSValue entry = field(ctx, manifest, "exports");
    if (JS_IsObject(entry)) {
        JSValue dot = field(ctx, entry, ".");
        if (!JS_IsUndefined(dot)) {
            JS_FreeValue(ctx, entry);
            entry = dot;
        }
    }
    if (JS_IsObject(entry)) {
        JSValue condition = field(ctx, entry, "import");
        if (JS_IsUndefined(condition)) condition = field(ctx, entry, "default");
        JS_FreeValue(ctx, entry);
        entry = condition;
    }
    if (JS_IsString(entry) || JS_IsException(entry)) return entry;
    JS_FreeValue(ctx, entry);
    return field(ctx, manifest, "main");
}

fs::path package_target(JSContext* ctx, const fs::path& manifest) {
    const auto& name = utf8(manifest);
    size_t length;
    auto* bytes = read_file(ctx, &length, name.c_str());
    if (!bytes) return {};
    JSValue json = JS_ParseJSON(ctx, reinterpret_cast<char*>(bytes), length, name.c_str());
    js_free(ctx, bytes);
    if (JS_IsException(json)) return {};
    JSValue entry = package_entry(ctx, json);
    JS_FreeValue(ctx, json);
    if (!JS_IsString(entry)) {
        JS_FreeValue(ctx, entry);
        return {};
    }
    const char* str = JS_ToCStringLen(ctx, &length, entry);
    JS_FreeValue(ctx, entry);
    if (!str) return {};
    auto release = [ctx](const char* s) { JS_FreeCString(ctx, s); };
    std::unique_ptr<const char, decltype(release)> owner(str, release);
    std::string_view value(str, length);
    if (value.find('\0') != value.npos) {
        JS_ThrowTypeError(ctx, "invalid entry in '%s'", name.c_str());
        return {};
    }
    auto target = from_utf8(value);
    if (target.empty() || target.has_root_path()) return {};
    return find_file(manifest.parent_path() / target);
}

fs::path resolve(JSContext* ctx, const fs::path& root, const char* base, std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    auto path = from_utf8(name);
    if (path.empty() || (path.has_root_name() && !path.is_absolute())) return {};
    auto importer = from_utf8(base ? base : "");
    auto dir = importer.is_absolute() ? importer.parent_path() : root;
    if (path.has_root_directory() || *path.begin() == "." || *path.begin() == "..")
        return find_file(dir / path);

    if (name == "ukadll" || name == "quickjs_sqlite3" || name == "ukafmo")
        return find_file(root / (name + ".dll"));
    // Explicit filenames refer to the ghost directory even in nested modules.
    if (!path.has_parent_path() && path.has_extension()) {
        auto file = find_file(root / path);
        if (!file.empty()) return file;
    }

    for (;;) {
        if (dir.filename() != "node_modules") {
            auto candidate = dir / "node_modules" / path;
            auto manifest = candidate / "package.json";
            if (fs::is_regular_file(manifest)) {
                auto file = package_target(ctx, manifest);
                if (!file.empty() || JS_HasException(ctx)) return file;
            }
            auto file = find_file(candidate);
            if (!file.empty()) return file;
        }
        if (dir == dir.root_path()) break;
        dir = dir.parent_path();
    }
    if (path.has_parent_path()) return find_file(root / path);
    return {};
}

using ModuleInit = JSModuleDef* (*)(JSContext*, const char*);

void close_library(void* handle) {
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(handle));
#else
    dlclose(handle);
#endif
}

JSModuleDef* load_native(JSContext* ctx, const fs::path& path, const char* name,
                         std::vector<void*>& handles) {
#ifdef _WIN32
    HMODULE handle = LoadLibraryExW(path.c_str(), nullptr,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!handle) {
        JS_ThrowReferenceError(ctx, "cannot load '%s' (Windows error %lu)", name, GetLastError());
        return nullptr;
    }
    auto init = std::bit_cast<ModuleInit>(GetProcAddress(handle, "js_init_module"));
#else
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        JS_ThrowReferenceError(ctx, "cannot load '%s': %s", name, dlerror());
        return nullptr;
    }
    auto init = reinterpret_cast<ModuleInit>(dlsym(handle, "js_init_module"));
#endif
    std::unique_ptr<void, decltype(&close_library)> library(handle, close_library);
    if (!init) {
        JS_ThrowReferenceError(ctx, "missing js_init_module in '%s'", name);
        return nullptr;
    }
    // Even a failed initializer may have registered classes with native finalizers.
    handles.push_back(handle);
    library.release();
    auto* module = init(ctx, name);
    if (!module && !JS_HasException(ctx))
        JS_ThrowReferenceError(ctx, "cannot initialize module '%s'", name);
    return module;
}
} // namespace

ModuleLoader::ModuleLoader(std::string dir) : dir_(from_utf8(dir).lexically_normal()) {
    if (!dir_.is_absolute()) throw std::invalid_argument("expected an absolute ghost path");
}

ModuleLoader::~ModuleLoader() {
    for (auto it = handles_.rbegin(); it != handles_.rend(); ++it) close_library(*it);
}

void ModuleLoader::install(JSRuntime* rt) {
    JS_SetModuleLoaderFunc2(rt, normalize, load, js_module_check_attributes, this);
}

char* ModuleLoader::normalize(JSContext* ctx, const char* base, const char* name, void* opaque) {
    std::string_view specifier(name);
    if (specifier == "std") return js_strdup(ctx, "qjs:std");
    if (specifier == "os") return js_strdup(ctx, "qjs:os");
    if (specifier == "quickshiori" || specifier == "qjs:std" || specifier == "qjs:os" ||
        specifier == "winrtmc") return js_strdup(ctx, name);
    return checked<char*>(ctx, nullptr, [&]() -> char* {
        auto path = resolve(ctx, static_cast<ModuleLoader*>(opaque)->dir_, base, name);
        if (!path.empty()) return js_strdup(ctx, utf8(path).c_str());
        if (!JS_HasException(ctx)) JS_ThrowReferenceError(ctx, "cannot resolve module '%s'", name);
        return nullptr;
    });
}

JSModuleDef* ModuleLoader::load(JSContext* ctx, const char* name, void* opaque, JSValueConst attributes) {
    return checked<JSModuleDef*>(ctx, nullptr, [&]() -> JSModuleDef* {
        auto path = from_utf8(name);
        // A bare name reaching this callback was not registered in this VM.
        if (!path.is_absolute()) {
            JS_ThrowReferenceError(ctx, "unavailable builtin '%s'", name);
            return nullptr;
        }
        if (native(path)) {
            auto& handles = static_cast<ModuleLoader*>(opaque)->handles_;
            return load_native(ctx, path.make_preferred(), name, handles);
        }
        return js_module_load(ctx, name, opaque, attributes, read_file);
    });
}

JSValue ModuleLoader::eval_entry(JSContext* ctx) {
    return checked(ctx, JS_EXCEPTION, [&]() {
        auto path = dir_ / "index.js";
        const auto& name = utf8(path);
        size_t length;
        auto* bytes = read_file(ctx, &length, name.c_str());
        if (!bytes) return JS_EXCEPTION;
        JSValue entry = JS_Eval(ctx, reinterpret_cast<char*>(bytes), length, name.c_str(),
                                JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        js_free(ctx, bytes);
        if (JS_IsException(entry)) return JS_EXCEPTION;
        if (js_module_set_import_meta(ctx, entry, false, true) < 0) {
            JS_FreeValue(ctx, entry);
            return JS_EXCEPTION;
        }
        return JS_EvalFunction(ctx, entry);
    });
}
