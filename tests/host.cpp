/*
 * Copyright (c) 2026 Cronfox
 * All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <bit>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace {
namespace fs = std::filesystem;
using namespace std::string_view_literals;

void require(bool condition, std::string_view reason) {
    if (!condition) throw std::runtime_error(std::string(reason));
}

std::string utf8(const fs::path& path) {
    auto bytes = path.generic_u8string();
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

struct Scratch {
    fs::path dir;

    Scratch() {
        std::random_device random;
        do {
            dir = fs::absolute(fs::temp_directory_path()) / u8"QuickShiori 伺か-";
            dir += std::to_string(random());
        } while (!fs::create_directory(dir));
    }

    ~Scratch() {
        std::error_code ec;
        fs::remove_all(dir, ec);
        if (ec) std::cerr << "Could not remove " << utf8(dir) << ": " << ec.message() << '\n';
    }
};

std::string read_log(const fs::path& dir) {
    std::ifstream file(dir / "kashiwazaki.log", std::ios::binary);
    require(file.is_open(), "missing kashiwazaki.log in " + utf8(dir));
    return {std::istreambuf_iterator<char>(file), {}};
}

// Match the baseware ABI directly, without sharing declarations with the DLL.
#ifdef _WIN32
#define ABI_CALL __cdecl
using Block = HGLOBAL;
using Handle = HMODULE;
using Arg = wchar_t;
#else
#define ABI_CALL
using Block = char*;
using Handle = void*;
using Arg = char;
#endif

Block input(std::string_view bytes) {
#ifdef _WIN32
    Block block = GlobalAlloc(GMEM_FIXED, bytes.size());
#else
    Block block = static_cast<char*>(std::malloc(bytes.size()));
#endif
    if (!block) throw std::bad_alloc();
    std::memcpy(block, bytes.data(), bytes.size());
    return block; // Ownership passes to the runtime, even on failure.
}

void release(Block block) {
#ifdef _WIN32
    GlobalFree(block);
#else
    std::free(block);
#endif
}

struct Library {
    Handle handle;

    explicit Library(const fs::path& path) {
#ifdef _WIN32
        // CMake passes D:/... paths. The Windows loader needs native separators
        // to search the DLL's own directory for dependencies such as qjs.dll.
        auto absolute = fs::absolute(path);
        handle = LoadLibraryExW(absolute.make_preferred().c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!handle) {
            const DWORD error = GetLastError();
            throw std::runtime_error("LoadLibraryExW: " + std::to_string(error) + " " + utf8(absolute));
        }
#else
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) throw std::runtime_error(dlerror());
#endif
    }

    ~Library() {
#ifdef _WIN32
        FreeLibrary(handle);
#else
        dlclose(handle);
#endif
    }

    template<typename T> T symbol(const char* name) const {
#ifdef _WIN32
        auto address = GetProcAddress(handle, name);
#else
        auto address = dlsym(handle, name);
#endif
        if (!address) throw std::runtime_error(std::string("missing export: ") + name);
        // GetProcAddress returns a generic stdcall FARPROC, not the export's ABI.
        return std::bit_cast<T>(address);
    }

    void check_installed_qjs(const fs::path& dir) const {
#ifdef _WIN32
        wchar_t path[32768];
        auto qjs = GetModuleHandleW(L"qjs.dll");
        auto length = qjs ? GetModuleFileNameW(qjs, path, 32768) : 0;
        require(length && length < 32768 && fs::equivalent(path, dir / "qjs.dll"),
            "runtime did not load installed qjs.dll");
#else
        Dl_info info{};
        require(dladdr(symbol<void*>("JS_NewRuntime"), &info) && fs::equivalent(info.dli_fname, dir / "libqjs.so"),
            "runtime did not load installed libqjs.so");
#endif
    }
};

using Load = int(ABI_CALL *)(Block, long);
using Request = Block(ABI_CALL *)(Block, long*);
using Unload = int(ABI_CALL *)();
using MultiLoad = long(ABI_CALL *)(Block, long);
using MultiRequest = Block(ABI_CALL *)(long, Block, long*);
using MultiUnload = int(ABI_CALL *)(long);

template<typename F> auto load_path(F load, const fs::path& dir) {
    auto bytes = utf8(dir) + '/';
    return load(input(bytes), static_cast<long>(bytes.size()));
}

template<typename F, typename... Id> std::string send(F request, std::string_view text, Id... id) {
    long length = static_cast<long>(text.size());
    auto block = request(id..., input(text), &length);
    std::unique_ptr<std::remove_pointer_t<Block>, decltype(&release)> response(block, release);
    if (!block) {
        require(length == 0, "null response did not reset length");
        return {};
    }
    require(length > 0, "empty response must be nullptr with zero length");
    return {reinterpret_cast<const char*>(block), static_cast<size_t>(length)};
}

struct Runtime : Library {
    using Library::Library;
    Load load = symbol<Load>("load");
    Load loadu = symbol<Load>("loadu");
    Request request = symbol<Request>("request");
    Unload unload = symbol<Unload>("unload");

    void start(const fs::path& dir) const {
        require(load_path(loadu, dir), "loadu failed: " + utf8(dir));
    }

    void stop() const { require(unload(), "unload failed"); }
};

void run_script(const Runtime& rt, const fs::path& dir, bool check_log) {
    rt.start(dir);
    auto reply = send(rt.request, "test");
    rt.stop();
    require(reply == "ok", "script expected 'ok', got: " + reply);
    if (check_log) {
        auto log = read_log(dir);
        require(log.find("builtin-visible 伺か 42") != std::string::npos, "expected UTF-8 message missing");
        require(log.find("builtin-hidden") == std::string::npos, "suppressed message reached log file");
    }
}

void check_abi(const Runtime& rt, const fs::path& dir) {
    require(send(rt.request, "before load").empty(), "request before load");
    require(!rt.loadu(nullptr, 2), "null path accepted");
    require(!rt.loadu(input("x"), -1), "negative path length accepted");
    constexpr long oversized = 1L << 20;
    require(!rt.loadu(input("x"), oversized), "path length exceeded transferred allocation");
    auto nul_path = utf8(dir);
    nul_path.append("\0junk", 5);
    require(!rt.loadu(input(nul_path), static_cast<long>(nul_path.size())), "path truncated at NUL");
    rt.start(dir);
    require(send(rt.request, "dir") == utf8(dir), "UTF-8 directory mismatch");
    auto embedded = send(rt.request, "embedded");
    require(embedded == "os.signal=undefined os.Worker=undefined os.ttySetRaw=undefined std.exit=undefined",
        "unexpected embedded std/os capabilities: " + embedded);
    long length = 2;
    require(!rt.request(nullptr, &length) && !length, "null input did not reset length");
    require(!rt.request(input("x"), nullptr), "request accepted null length");
    length = -1;
    require(!rt.request(input("x"), &length) && !length, "negative length not rejected and reset");
    length = oversized;
    require(!rt.request(input("x"), &length) && !length, "oversized request not rejected and reset");
    require(send(rt.request, "伺か\0後半"sv) == "返信:伺か\0後半"sv, "NUL or multibyte frame truncated");
    for (auto text : {"null", "undefined", "empty"}) {
        require(send(rt.request, text).empty(), "expected no response for " + std::string(text));
    }
    rt.stop();
    require(send(rt.request, "after unload").empty(), "request after unload");
    auto cwd = fs::current_path();
    fs::current_path(dir);
    auto loaded = load_path(rt.load, ".");
    fs::current_path(cwd);
    require(loaded && send(rt.request, "test") == "返信:test", "legacy load failed");
    rt.stop();
}

void write_entry(const fs::path& dir, std::string_view script) {
    std::ofstream file;
    file.exceptions(std::ios::badbit | std::ios::failbit);
    file.open(dir / "index.js", std::ios::binary);
    file << script;
    file.close();
}

void check_lifecycle(const Runtime& rt, const fs::path& good) {
    Scratch other;
    require(!load_path(rt.loadu, other.dir), "missing index.js accepted");
    for (auto script : {
        "globalThis.__shiori_request = ;",
        "globalThis.__shiori_request = () => 'broken'; throw new Error('entry');",
        "globalThis.__shiori_request = () => 'broken'; await new Promise(() => {});",
        "globalThis.__shiori_load = () => true;",
        "globalThis.__shiori_request = 123;",
        "globalThis.__shiori_request = () => 'broken'; await Promise.reject(Error('rejected entry'));",
        "globalThis.__shiori_request = () => 'broken'; globalThis.__shiori_load = () => { throw Error('load'); };",
        "globalThis.__shiori_request = () => 'broken'; globalThis.__shiori_load = () => false;",
        "globalThis.__shiori_request = () => 'broken'; globalThis.__shiori_load = async () => true;"
    }) {
        write_entry(other.dir, script);
        require(!load_path(rt.loadu, other.dir), "invalid entry accepted: " + std::string(script));
        require(send(rt.request, "test").empty(), "request reached failed session");
        rt.start(good);
        require(send(rt.request, "count") == "1", "failed load contaminated next load");
        rt.stop();
    }
    for (auto hook : {"() => { throw Error('unload'); }", "async () => true"}) {
        write_entry(other.dir, std::string("globalThis.__shiori_request = () => 'loaded'; globalThis.__shiori_unload = ") + hook);
        rt.start(other.dir);
        require(!rt.unload(), "unload error not reported");
        require(send(rt.request, "test").empty(), "unload error left live session");
    }
    write_entry(other.dir, "const value = await Promise.resolve('ok'); globalThis.__shiori_request = () => value;");
    run_script(rt, other.dir, false);
    fs::remove(good / "kashiwazaki.log");
    rt.start(good);
    require(send(rt.request, "count") == "1", "initial counter");
    require(load_path(rt.load, "."), "legacy load following loadu failed");
    require(send(rt.request, "count") == "2", "legacy load reset active session");
    rt.start(other.dir);
    require(send(rt.request, "test") == "ok", "explicit reload did not replace session");
    require(read_log(good).find("session cleanup") != std::string::npos, "unload hook did not run");
    rt.stop();
    for (int i = 0; i < 16; ++i) {
        rt.start(good);
        for (int j = 1; j <= 32; ++j) {
            require(send(rt.request, "count") == std::to_string(j), "state lost or leaked across repeated calls");
        }
        rt.stop();
    }
}

void check_errors(const Runtime& rt, const fs::path& dir) {
    rt.start(dir);
    for (std::string protocol : {"SHIORI/3.0", "SAORI/1.0", "PLUGIN/2.0", "HEADLINE/2.0"}) {
        const auto method = protocol == "SAORI/1.0" ? "EXECUTE " : "GET ";
        for (auto id : {"Throw", "Object", "Number", "Promise"}) {
            auto frame = method + protocol + "\r\nID: " + id + "\r\n\r\n";
            auto result = send(rt.request, frame);
            require(result.starts_with(protocol + " 500 Internal Server Error\r\n") &&
                    result.find("\r\nCharset: UTF-8\r\n") != std::string::npos &&
                    result.find("\r\nErrorLevel: critical\r\n") != std::string::npos &&
                    result.find("\r\nErrorDescription: ") != std::string::npos &&
                    result.ends_with("\r\n\r\n"), "bad error frame for " + frame + result);
            require(result.find("\nInjected:") == std::string::npos &&
                    result.find("\nSecond:") == std::string::npos &&
                    result.find("\rThird:") == std::string::npos, "exception injected headers: " + result);
        }
    }
    require(send(rt.request, "test") == "返信:test", "failed request poisoned VM");
    for (std::string id : {"JobsThrow", "JobsReturn"}) {
        auto result = send(rt.request, "GET SHIORI/3.0\r\nID: " + id + "\r\n\r\n");
        auto first = id == "JobsThrow" ? "synchronous hook failure" : "first microtask failure";
        require(result.starts_with("SHIORI/3.0 500 ") && result.find(first) != std::string::npos &&
                result.find("second microtask failure") == std::string::npos,
            "first failure lost for " + id + ": " + result);
        auto next = send(rt.request, "jobs");
        require(next == "finished", "job queue not drained after " + id + ": " + next);
    }
    rt.stop();
}

void check_multi(const Runtime& rt, const fs::path& first) {
    auto load = rt.symbol<MultiLoad>("multi_load");
    auto loadu = rt.symbol<MultiLoad>("multi_loadu");
    auto request = rt.symbol<MultiRequest>("multi_request");
    auto unload = rt.symbol<MultiUnload>("multi_unload");
    Scratch second;
    require(load_path(loadu, second.dir) <= 0, "multi_loadu accepted missing entry");
    fs::copy_file(first / "index.js", second.dir / "index.js");
    rt.start(first);
    auto a = load_path(loadu, first);
    require(a > 0, "multi_loadu failed");
    // An ASCII relative path exercises legacy load even under a Unicode Windows account.
    auto cwd = fs::current_path();
    fs::current_path(second.dir);
    auto b = load_path(load, ".");
    fs::current_path(cwd);
    require(b > 0 && b != a, "multi_load did not allocate a distinct positive ID");
    for (long invalid : {0L, -1L}) {
        require(!unload(invalid), "invalid multi_unload succeeded");
        require(send(request, "count", invalid).empty(), "invalid ID reached default session");
    }
    require(send(request, "dir", a) == utf8(first) && send(request, "dir", b) == utf8(second.dir), "wrong VM path");
    require(send(request, "count", a) == "1" && send(request, "count", a) == "2" &&
            send(request, "count", b) == "1" && send(rt.request, "count") == "1", "VM state shared");
    require(send(request, "log:first", a) == "logged", "first log call failed");
    require(send(request, "mute", a) == "info", "unexpected initial log level");
    require(send(request, "log:hidden", a) == "logged", "muted log call failed");
    require(send(request, "log:second", b) == "logged", "second log call failed");
    require(unload(a) && !unload(a), "stale multi ID not rejected");
    require(send(request, "count", a).empty(), "unloaded multi session still live");
    rt.stop();
    require(send(request, "count", b) == "2", "sibling unload disturbed VM");
    require(unload(b), "second unload failed");
    auto left = read_log(first);
    auto right = read_log(second.dir);
    require(left.find("log:first") != std::string::npos && left.find("log:second") == std::string::npos &&
            left.find("log:hidden") == std::string::npos && right.find("log:second") != std::string::npos &&
            right.find("log:first") == std::string::npos, "cross-session logging or level leakage");
}

#ifndef _WIN32
void check_saori(const fs::path& library, const fs::path& dir) {
    // YAYA looks for these names when opening the Linux library as quickshiori.dll.
    auto alias = dir / "quickshiori.dll";
    fs::create_symlink(library, alias);
    Library saori(alias);
    auto load = saori.symbol<MultiLoad>("quickshiori_saori_load");
    auto request = saori.symbol<MultiRequest>("quickshiori_saori_request");
    auto unload = saori.symbol<MultiUnload>("quickshiori_saori_unload");
    auto id = load_path(load, dir);
    require(id > 0, "prefixed SAORI load failed");
    require(send(request, "伺か\0SAORI"sv, id) == "返信:伺か\0SAORI"sv, "prefixed SAORI request failed");
    require(unload(id) && !unload(id), "prefixed SAORI unload failed");
}
#endif

void check_installed(const fs::path& library) {
    auto dir = library.parent_path();
    Runtime rt(library);
    rt.check_installed_qjs(dir);
    write_entry(dir, "import './installed.js';");
    run_script(rt, dir, false);

    // Both VMs share the same native libraries. A process-global class ID may
    // be wrong in the first VM once a second VM imports in the opposite order.
    auto load = rt.symbol<MultiLoad>("multi_loadu");
    auto request = rt.symbol<MultiRequest>("multi_request");
    auto unload = rt.symbol<MultiUnload>("multi_unload");
    auto a = load_path(load, dir);
    require(a > 0, "installed multi_loadu failed");
    write_entry(dir, "import 'quickjs_sqlite3.dll'; import './installed.js';");
    auto b = load_path(load, dir);
    require(b > 0 && b != a, "installed reverse import order failed");
    require(send(request, "test", a) == "ok", "native instances broken after second load");
    require(send(request, "test", b) == "ok", "native instances broken in second VM");
    require(unload(a), "first installed VM failed to unload");
    require(send(request, "test", b) == "ok", "native instances broken after sibling unload");
    require(unload(b), "second installed VM failed to unload");
}

void check_plugin(const Runtime& rt, const fs::path& dir) {
    rt.start(dir);
    for (std::string id : {"UnknownEvent", "__proto__"}) {
        require(send(rt.request, "GET PLUGIN/2.0\r\nID: " + id + "\r\n\r\n").starts_with("PLUGIN/2.0 204 "),
            "unknown plugin event did not return 204: " + id);
    }
    for (std::string method : {"INVALID", "GETX"}) {
        require(send(rt.request, method + " PLUGIN/2.0\r\nID: UnknownEvent\r\n\r\n").starts_with("PLUGIN/2.0 400 "),
            "invalid plugin method did not return 400: " + method);
    }
    for (std::string id : {"OnMenuExec", "OnSecondChange"}) {
        auto reply = send(rt.request, "GET PLUGIN/2.0\r\nID: " + id + "\r\n\r\n");
        require(reply.starts_with("PLUGIN/2.0 204 ") ||
                (reply.starts_with("PLUGIN/2.0 200 ") && reply.find("\r\nEvent: WinRTMC.MusicChanged\r\n") != std::string::npos),
            "invalid media event response for " + id + ": " + reply);
    }
    rt.stop();
}

void run(int argc, Arg** argv) {
    require(argc >= 3, "usage: host_tests --script <entry.js> <runtime> [extras...]");
    auto mode = utf8(argv[1]);
    if (mode == "--installed") {
        check_installed(argv[2]);
        return;
    }
    Scratch scratch;
    if (mode == "--plugin") {
        check_plugin(Runtime(argv[2]), scratch.dir);
        return;
    }
    require(argc >= 4, "expected entry script and runtime");
    fs::path entry = argv[2];
    fs::copy(entry.parent_path(), scratch.dir, fs::copy_options::recursive);
    if (entry.filename() != "index.js") {
        fs::copy_file(entry, scratch.dir / "index.js", fs::copy_options::overwrite_existing);
    }
    for (int i = 4; i < argc; ++i) {
        fs::path extra = argv[i];
        fs::copy_file(extra, scratch.dir / extra.filename(), fs::copy_options::overwrite_existing);
    }
#ifndef _WIN32
    if (mode == "--saori") {
        check_saori(argv[3], scratch.dir);
        return;
    }
#endif
    Runtime rt(argv[3]);
    if (mode == "--script" || mode == "--script-log") run_script(rt, scratch.dir, mode == "--script-log");
    else if (mode == "--abi") check_abi(rt, scratch.dir);
    else if (mode == "--lifecycle") check_lifecycle(rt, scratch.dir);
    else if (mode == "--errors") check_errors(rt, scratch.dir);
    else if (mode == "--multi") check_multi(rt, scratch.dir);
    else if (mode == "--timers") {
        rt.start(scratch.dir);
        require(send(rt.request, "due") == "scheduled", "zero-delay timer request failed");
        auto phase = send(rt.request, "timerPhase");
        require(phase == "microtask", "due timer's microtask missed its turn: " + phase);
        require(send(rt.request, "timer") == "scheduled", "timer request failed");
        require(send(rt.request, "count") == "1", "timer fired before deadline");
        rt.stop();
    } else throw std::runtime_error("unknown mode: " + mode);
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        run(argc, argv);
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
