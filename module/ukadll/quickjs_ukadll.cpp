/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifdef _WIN32
#include <windows.h>
#define UKA_CALL __cdecl
#else
#include <dlfcn.h>
#include <link.h>
#include <malloc.h>
#define UKA_CALL
#endif

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "quickjs.h"

namespace {

using Load = int (UKA_CALL *)(char *, long);
using Unload = int (UKA_CALL *)();
using Request = char *(UKA_CALL *)(char *, long *);

// The common multi_* API and YAYA's named POSIX SAORI API share a calling
// convention. Only the latter can use zero as a valid instance identifier.
struct Instance {
    using Init = long (UKA_CALL *)(char *, long);
    using Call = char *(UKA_CALL *)(long, char *, long *);
    using Finish = int (UKA_CALL *)(long);

    Init init = nullptr;
    Call call = nullptr;
    Finish finish = nullptr;
    long minimum_id = 1;
    long id = 0;
};

struct JsString {
    JSContext *ctx;
    size_t size = 0;
    const char *data;

    JsString(JSContext *ctx, JSValueConst value) : ctx(ctx), data(JS_ToCStringLen(ctx, &size, value)) {}
    ~JsString() { if (data) JS_FreeCString(ctx, data); }
};

// The callee owns the input, including on a rejected load. Some legacy modules
// also read a terminator, but lengths on the ABI never include that byte.
char *transfer(std::string_view text) {
#ifdef _WIN32
    auto *buffer = static_cast<char *>(GlobalAlloc(GMEM_FIXED, text.size() + 1));
#else
    auto *buffer = static_cast<char *>(std::malloc(text.size() + 1));
#endif
    if (!buffer) return nullptr;
    if (!text.empty()) std::memcpy(buffer, text.data(), text.size());
    buffer[text.size()] = '\0';
    return buffer;
}

JSValue response(JSContext *ctx, char *data, long length) {
    if (!data) return JS_NULL;
#ifdef _WIN32
    const size_t capacity = GlobalSize(data);
#else
    const size_t capacity = malloc_usable_size(data);
#endif
    JSValue result = length < 0 || static_cast<size_t>(length) > capacity
        ? JS_ThrowRangeError(ctx, "Invalid module response length")
        : JS_NewStringLen(ctx, data, static_cast<size_t>(length));
#ifdef _WIN32
    GlobalFree(data);
#else
    std::free(data);
#endif
    return result;
}

#ifdef _WIN32
std::wstring wide_path(std::string_view path) {
    int size = static_cast<int>(path.size());
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), size, nullptr, 0);
    std::wstring wide(count, L'\0');
    if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.data(), size, wide.data(), count);
    return wide;
}

std::string legacy_path(std::string_view path) {
    const auto wide = wide_path(path);
    if (wide.empty()) return {};
    const int size = static_cast<int>(wide.size());
    BOOL substituted = FALSE;
    const int count = WideCharToMultiByte(CP_OEMCP, WC_NO_BEST_FIT_CHARS, wide.data(), size,
                                           nullptr, 0, nullptr, &substituted);
    if (!count || substituted) return {};
    std::string result(count, '\0');
    if (!WideCharToMultiByte(CP_OEMCP, WC_NO_BEST_FIT_CHARS, wide.data(), size,
                             result.data(), count, nullptr, &substituted) || substituted) return {};
    return result;
}
#endif

struct Module {
#ifdef _WIN32
    HMODULE handle = nullptr;
    bool legacy = false;
#else
    void *handle = nullptr;
    link_map *image = nullptr;
    bool retains_request = false;
#endif
    Instance instance;
    Load load = nullptr;
    Request request = nullptr;
    Request execute = nullptr;
    Unload unload = nullptr;
    bool active = false;
    std::string directory;

    ~Module() { close(); }

    template<typename T>
    T symbol(const char *name) const {
#ifdef _WIN32
        return reinterpret_cast<T>(GetProcAddress(handle, name));
#else
        // dlsym also walks DT_NEEDED. Never assemble an ABI (especially its
        // request ownership markers) from the wrapper's dependencies.
        void *address = dlsym(handle, name);
        Dl_info owner{};
        if (!address || !dladdr(address, &owner) || std::strcmp(owner.dli_fname, image->l_name) != 0) {
            return nullptr;
        }
        return reinterpret_cast<T>(address);
#endif
    }

    bool close() {
        if (!handle) return true;
        bool ok = true;
        if (active) {
            active = false;
            if (instance.finish) ok = instance.finish(instance.id) != 0;
            else if (unload) ok = unload() != 0;
        }
#ifdef _WIN32
        if (!FreeLibrary(handle)) ok = false;
#else
        if (dlclose(handle) != 0) ok = false;
#endif
        handle = nullptr;
        return ok;
    }

    bool bind_instance(Instance::Init init, const char *call_name, const char *finish_name, long minimum_id) {
        if (!init) return false;
        auto call = symbol<Instance::Call>(call_name);
        auto finish = symbol<Instance::Finish>(finish_name);
        if (!call || !finish) return false;
        instance = {init, call, finish, minimum_id};
        return true;
    }

    bool bind_standard() {
        execute = symbol<Request>("execute");
        const auto multi_loadu = symbol<Instance::Init>("multi_loadu");
        const auto init = multi_loadu ? multi_loadu : symbol<Instance::Init>("multi_load");
        if (!bind_instance(init, "multi_request", "multi_unload", 1)) {
            request = symbol<Request>("request");
            if (!request && !execute) return false;
            load = symbol<Load>("loadu");
#ifdef _WIN32
            legacy = !load;
#endif
            if (!load) load = symbol<Load>("load");
            unload = symbol<Unload>("unload");
            active = !load; // Request-only SAORI and HEADLINE need no initialization.
        }
#ifdef _WIN32
        else {
            legacy = !multi_loadu;
        }
#else
        // POSIX YAYA 600 copies rather than consumes a successful request.
        retains_request = symbol<void *>("CI_check_failed") && symbol<void *>("multi_CI_check_failed");
#endif
        return true;
    }

#ifdef _WIN32
    bool open(JSContext *ctx, const std::string &path) {
        auto wide = wide_path(path);
        if (wide.empty()) {
            JS_ThrowTypeError(ctx, "Invalid UTF-8 module path");
            return false;
        }
        std::error_code error;
        auto absolute = std::filesystem::absolute(std::filesystem::path(std::move(wide)), error);
        if (!error) {
            absolute.make_preferred();
            const auto parent = absolute.lexically_normal().remove_filename().u8string();
            directory.assign(reinterpret_cast<const char *>(parent.data()), parent.size());
            handle = LoadLibraryExW(absolute.c_str(), nullptr,
                                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        }
        if (!handle) {
            const DWORD code = error ? static_cast<DWORD>(error.value()) : GetLastError();
            JS_ThrowReferenceError(ctx, "Cannot open %s (Windows error %lu)", path.c_str(), code);
            return false;
        }
        if (bind_standard()) return true;
        JS_ThrowTypeError(ctx, "%s does not export request or execute", path.c_str());
        return false;
    }
#else
    bool try_open(const std::string &path, std::string_view filename, bool &invalid) {
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) return false;
        if (dlinfo(handle, RTLD_DI_LINKMAP, &image) != 0) {
            close();
            return false;
        }
        if (bind_standard()) return true;

        std::string prefix(filename.substr(0, filename.rfind('.')));
        prefix += "_saori_";
        auto init = symbol<Instance::Init>((prefix + "load").c_str());
        if (bind_instance(init, (prefix + "request").c_str(), (prefix + "unload").c_str(), 0)) return true;
        invalid = true;
        close();
        return false;
    }

    bool open(JSContext *ctx, std::string &path) {
        std::replace(path.begin(), path.end(), '\\', '/');
        std::error_code error;
        const auto absolute = std::filesystem::absolute(path, error);
        if (error) {
            JS_ThrowReferenceError(ctx, "Cannot resolve module path %s: %s", path.c_str(), error.message().c_str());
            return false;
        }
        directory = absolute.lexically_normal().remove_filename().native();
        const std::string_view filename = std::string_view(path).substr(path.rfind('/') + 1);
        const char *always = std::getenv("SAORI_FALLBACK_ALWAYS");
        bool invalid = false;
        if ((!always || !*always || std::strcmp(always, "0") == 0) && try_open(absolute.native(), filename, invalid)) return true;

        // YAYA searches by basename, retaining the originally requested load directory.
        if (const char *paths = std::getenv("SAORI_FALLBACK_PATH")) {
            std::string_view remaining(paths);
            while (!remaining.empty()) {
                const size_t end = remaining.find(':');
                const auto dir = remaining.substr(0, end);
                if (dir.starts_with('/')) {
                    std::string alternate(dir);
                    if (!dir.ends_with('/')) alternate += '/';
                    alternate += filename;
                    if (try_open(alternate, filename, invalid)) return true;
                }
                if (end == std::string_view::npos) break;
                remaining.remove_prefix(end + 1);
            }
        }
        if (invalid) {
            JS_ThrowTypeError(ctx, "%s lacks request, execute or a complete named SAORI ABI", path.c_str());
        } else {
            const char *reason = dlerror();
            JS_ThrowReferenceError(ctx, "Cannot open %s: %s", path.c_str(), reason ? reason : "no SAORI fallback");
        }
        return false;
    }
#endif
};

void finalize(JSRuntime *, JSValue value) {
    delete static_cast<Module *>(JS_GetOpaque(value, JS_GetClassID(value)));
}

JSValue construct(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv, int magic) try {
    if (!argc || !JS_IsString(argv[0])) return JS_ThrowTypeError(ctx, "Expected a module path");
    JsString name(ctx, argv[0]);
    if (!name.data) return JS_EXCEPTION;
    if (!name.size || std::memchr(name.data, 0, name.size)) return JS_ThrowTypeError(ctx, "Invalid module path");
    if (name.size > LONG_MAX) return JS_ThrowRangeError(ctx, "Module path too long");
    std::string path(name.data, name.size);
    auto module = std::make_unique<Module>();
    if (!module->open(ctx, path)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectClass(ctx, static_cast<uint16_t>(magic));
    if (JS_IsException(obj)) return obj;
    JS_SetOpaque(obj, module.release());
    return obj;
} catch (const std::bad_alloc &) {
    return JS_ThrowOutOfMemory(ctx);
} catch (const std::length_error &) {
    return JS_ThrowRangeError(ctx, "Module path too long");
}

Module *receiver(JSContext *ctx, JSValueConst self, int magic) {
    return static_cast<Module *>(JS_GetOpaque2(ctx, self, static_cast<uint16_t>(magic)));
}

JSValue load(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv, int magic) try {
    auto *module = receiver(ctx, self, magic);
    if (!module) return JS_EXCEPTION;
    if (!module->handle) return JS_ThrowReferenceError(ctx, "Module already unloaded");
    if (module->active) return JS_TRUE;
    const bool provided = argc && !JS_IsUndefined(argv[0]);
    if (provided && !JS_IsString(argv[0])) return JS_ThrowTypeError(ctx, "Expected a directory string");
    char *input;
    size_t length;
    {
        std::string_view directory = module->directory;
        std::optional<JsString> argument;
        if (provided) {
            argument.emplace(ctx, argv[0]);
            if (!argument->data) return JS_EXCEPTION;
            directory = {argument->data, argument->size};
            if (directory.find('\0') != std::string_view::npos) return JS_ThrowTypeError(ctx, "Invalid directory");
        }
        if (directory.size() > LONG_MAX) return JS_ThrowRangeError(ctx, "Directory too long");
#ifdef _WIN32
        std::string encoded;
        if (module->legacy && !directory.empty() && GetOEMCP() != CP_UTF8) {
            encoded = legacy_path(directory);
            if (encoded.empty()) return JS_ThrowRangeError(ctx, "Directory cannot be encoded in the OEM code page");
            directory = encoded;
        }
#endif
        length = directory.size();
        input = transfer(directory);
    }
    if (!input) return JS_ThrowOutOfMemory(ctx);
    auto &instance = module->instance;
    if (instance.init) {
        instance.id = instance.init(input, static_cast<long>(length));
        module->active = instance.id >= instance.minimum_id;
    } else {
        module->active = module->load(input, static_cast<long>(length)) != 0;
    }
    return JS_NewBool(ctx, module->active);
} catch (const std::bad_alloc &) {
    return JS_ThrowOutOfMemory(ctx);
} catch (const std::length_error &) {
    return JS_ThrowRangeError(ctx, "Directory too long");
}

bool is_headline(std::string_view text) {
    const auto line = text.substr(0, text.find_first_of("\r\n"));
    const auto space = line.rfind(' ');
    return space != std::string_view::npos && line.substr(space + 1).starts_with("HEADLINE/");
}

JSValue request(JSContext *ctx, JSValueConst self, int argc, JSValueConst *argv, int magic) {
    auto *module = receiver(ctx, self, magic);
    if (!module) return JS_EXCEPTION;
    if (!module->active) return JS_ThrowReferenceError(ctx, "Module not loaded or already unloaded");
    if (!argc || !JS_IsString(argv[0])) return JS_ThrowTypeError(ctx, "Expected a request string");
    char *input;
    long length;
    {
        JsString text(ctx, argv[0]);
        if (!text.data) return JS_EXCEPTION;
        if (text.size > LONG_MAX) return JS_ThrowRangeError(ctx, "Request too long");
        input = transfer({text.data, text.size});
        length = static_cast<long>(text.size);
    }
    if (!input) return JS_ThrowOutOfMemory(ctx);
    const auto &instance = module->instance;
    const bool execute = module->execute && ((!module->request && !instance.call) ||
        is_headline({input, static_cast<size_t>(length)}));
    char *output;
    if (execute) output = module->execute(input, &length);
    else if (instance.call) output = instance.call(instance.id, input, &length);
    else output = module->request(input, &length);
#ifndef _WIN32
    if (!execute && module->retains_request && output && output != input) std::free(input);
#endif
    return response(ctx, output, length);
}

JSValue unload(JSContext *ctx, JSValueConst self, int, JSValueConst *, int magic) {
    auto *module = receiver(ctx, self, magic);
    if (!module) return JS_EXCEPTION;
    return JS_NewBool(ctx, module->close());
}

int init(JSContext *ctx, JSModuleDef *module) {
    // QuickJS-NG allocates IDs per runtime. Capture each 16-bit ID in the
    // functions of its own prototype instead of caching it in a DLL global.
    JSRuntime *rt = JS_GetRuntime(ctx);
    JSClassID id = JS_INVALID_CLASS_ID;
    JS_NewClassID(rt, &id);
    JSClassDef definition{};
    definition.class_name = "UkaDll";
    definition.finalizer = finalize;
    if (JS_NewClass(rt, id, &definition) < 0) {
        JS_ThrowOutOfMemory(ctx);
        return -1;
    }
    JSValue proto = JS_NewObject(ctx);
    if (JS_IsException(proto)) return -1;
    const auto method = [&](const char *name, JSCFunctionMagic *fn, int arity) {
        JSValue value = JS_NewCFunctionMagic(ctx, fn, name, arity, JS_CFUNC_generic_magic, id);
        return !JS_IsException(value) && JS_DefinePropertyValueStr(ctx, proto, name, value,
            JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) >= 0;
    };
    if (!method("load", load, 1) || !method("request", request, 1) || !method("unload", unload, 0)) {
        JS_FreeValue(ctx, proto);
        return -1;
    }
    JSValue ctor = JS_NewCFunctionMagic(ctx, construct, "UkaDll", 1, JS_CFUNC_constructor_magic, id);
    if (JS_IsException(ctor) || JS_SetConstructor(ctx, ctor, proto) < 0) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return -1;
    }
    JS_SetClassProto(ctx, id, proto);
    return JS_SetModuleExport(ctx, module, "UkaDll", ctor);
}

} // namespace

extern "C" JS_MODULE_EXTERN JSModuleDef *js_init_module(JSContext *ctx, const char *name) {
    JSModuleDef *module = JS_NewCModule(ctx, name, init);
    if (!module || JS_AddModuleExport(ctx, module, "UkaDll") < 0) return nullptr;
    return module;
}
