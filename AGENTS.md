# AGENTS.md — QuickShiori Development Guide

## Project Overview

QuickShiori embeds QuickJS-NG to provide a JavaScript runtime for the [Ukagaka](https://ssp.shillest.net/ukadoc/manual/spec_dll.html) platform. It builds Windows x86 DLLs and Linux native shared objects. Ghost authors write `index.js`; the runtime bridges JS and the baseware using SHIORI/SAORI/PLUGIN/HEADLINE messages.

## Build Commands

### Prerequisites
- Windows with MSVC x86 and Windows SDK for C++/WinRT, or Linux with GCC/Clang
- CMake 3.20+, Ninja
- `git submodule update --init --recursive` after clone

### Configure & Build
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --no-tests=error
cmake --install build --component QuickShiori --prefix build/stage

# Build a single target (ukafmo, winrtmc and winrtmc_plugin are Windows-only)
cmake --build build --target quickshiori
cmake --build build --target ukadll
```

### Clean Rebuild
```bash
rm -rf build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
```

### Build Types
`RelWithDebInfo` (recommended) · `Release` · `Debug`

## Testing

CTest drives the actual libraries via `tests/host.cpp`, including negative cases and a relocated installation. Use `ctest --test-dir build -R '^runtime_' --output-on-failure` for the core ABI. Linux supports `QUICKSHIORI_SANITIZERS=ON` and optional `QUICKSHIORI_YAYA_LIBRARY` / `QUICKSHIORI_YASSP` integration paths. Windows native tests include FMO and the media plugin.

## Project Structure

```
src/                    Shared C++ SHIORI runtime
  quickshiori.cpp       ABI, default instance and multi_* registry
  runtime.cpp           Per-instance QuickJS lifecycle and hooks
  modules.cpp           ES module resolver and native loader
  quickshiori_module.*  Built-in "quickshiori" QuickJS C module
  quickshiori_log.h     Logging subsystem
module/                 Native QuickJS modules (DLLs)
  ukadll/               Ukagaka DLL wrapper (load foreign SHIORI/SAORI)
  ukafmo/               FMO (shared memory) reader
  winrtmc/              WinRT MediaSession control
WinRTMCPlugin/          Embedded PLUGIN bytecode; links shared qjs
3rd/                    Pinned sources and build-tree SQLite binding patch
tests/                  Portable ABI host, scripts and integration tests
build/dist/             Build outputs; distribute the QuickShiori install component
```

## Code Style — C++

### Naming
| Element | Style | Example |
|---|---|---|
| Functions | `snake_case` | `cp_oemcp_to_utf8`, `collect_exception` |
| Local variables | `snake_case` | `wlen`, `base_path` |
| Global variables | `g_` prefix + `snake_case` | `g_rt`, `g_ctx`, `g_initialized` |
| Structs / enum class | `PascalCase` | `FmoEntry`, `LogLevel` |
| Constants | `UPPER_CASE` or `kCamelCase` | `CP_OEMCP` |

### Formatting
- 4 spaces, no tabs
- K&R brace style (opening brace on same line)
- LF line endings, UTF-8 with BOM via MSVC `/utf-8` flag

### Headers & Includes
- Include guard: `#ifndef FILE_NAME_H` / `#define FILE_NAME_H`
- Order: `<windows.h>` → C++ stdlib → 3rd party → local `""`
- Every `.cpp`/`.h` must start with the BSD 3-clause license header (see existing files for the exact text)

### Standards
- C++20 for runtime, native modules, tests and WinRTMCPlugin
- MSVC flags: `/utf-8 /EHsc /W3`
- `WIN32_LEAN_AND_MEAN`, `QUICKJS_NG_BUILD` compile definitions

### Error Handling
- Return `std::pair<bool, std::string>` for fallible operations
- Log via `log_error()` before returning; never silently swallow errors
- RAII / manual cleanup on every error path (QuickJS values must be freed)

## Code Style — JavaScript / TypeScript

### Naming
| Element | Style |
|---|---|
| Variables, functions | `camelCase` |
| Classes | `PascalCase` |
| Constants | `UPPER_CASE` |

### Modules
- ES module syntax (`import`/`export`)
- Module DLLs are imported by their DLL name: `import { UkaDll } from "ukadll.dll"`
- Built-in modules: `import { info, warn } from "quickshiori"`

### TypeScript Declarations (`.d.ts`)
- One `.d.ts` per module in its directory (e.g. `module/ukafmo/ukafmo.d.ts`)
- Declare module with both plain name and `.dll` suffix:
  ```ts
  declare module 'ukafmo' { /* ... */ }
  declare module 'ukafmo.dll' { export * from 'ukafmo'; }
  ```
- Use JSDoc with `@param`, `@returns`, `@example` for all public APIs

### Global Hooks
Every ghost's `index.js` must define the request hook. Load and unload are optional:
```js
globalThis.__shiori_load = function (dir) { /* init */ };
globalThis.__shiori_request = function (rawRequest) { /* → response string */ };
globalThis.__shiori_unload = function () { /* cleanup */ };
```

## CMake Guidelines

- C++20 and PIC set at the project root
- Output to `${CMAKE_BINARY_DIR}/dist`; use platform suffixes. Linux SHIORI is `libquickshiori.so`; JS extensions have no `lib` prefix.
- Module DLLs link only `qjs` (not `qjs-libc`); main `quickshiori` links both
- All MSVC targets need `target_compile_options(... PRIVATE /utf-8)`

## CI/CD

`.github/workflows/ci.yml` runs native Linux GCC, Clang ASan/UBSan, and Windows MSVC x86 builds and tests. Only matching version tags may publish the tested archives after the entire matrix passes.

## Key Constraints

1. **Match the host ABI** — Windows SSP uses x86 DLLs. Linux uses native ELF and the YAYA-compatible `char*` / `long` interface.
2. **UTF-8 everywhere** — Chinese/Japanese text; MSVC `/utf-8` required
3. **No Node.js** — QuickJS is the runtime; no npm, no Node APIs
4. **Synchronous SHIORI** — `__shiori_request` must return a string, not a Promise
5. **Submodules required** — `3rd/` contains vendored dependencies
