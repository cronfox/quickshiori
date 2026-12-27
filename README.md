# QuickShiori

QuickShiori 用 [QuickJS-NG](https://github.com/quickjs-ng/quickjs) 执行伺か人格的 JavaScript。它提供 SHIORI 动态库接口，也可以用同一套回调处理 SAORI、PLUGIN 和 HEADLINE 报文。协议内容和 SakuraScript 由脚本生成，不依赖 Node.js。

**BETA。只加载可信的人格、脚本和原生模块。** QuickJS 的 `std`、`os` 和动态库使用宿主进程的权限；运行时不是沙箱。

## 安装与最小人格

把相同版本、匹配宿主架构的文件放进 `ghost/master/`，在 `descript.txt` 指定引擎。**按实际加载 SHIORI 的进程选包，不按操作系统位数选包。** 使用 x86 SSP 时，即使系统是 64 位 Windows，也应下载 `windows-i386`。

| 平台 | `descript.txt` | 必需文件 | 可选模块 |
| --- | --- | --- | --- |
| Windows x86（`windows-i386`） | `shiori,quickshiori.dll` | `quickshiori.dll`、`qjs.dll` | `ukadll.dll`、`quickjs_sqlite3.dll`、`ukafmo.dll`、`winrtmc.dll` |
| Windows x64（`windows-amd64`，实验性） | 同上 | 同上 | 同上 |
| Windows ARM64（`windows-aarch64`，实验性） | 同上 | 同上 | 同上 |
| Linux x86_64 | `shiori,libquickshiori.so` | `libquickshiori.so`、`libqjs.so` | `ukadll.so`、`quickjs_sqlite3.so` |

两个 64 位 Windows 包只适用于明确支持对应架构的 Baseware 或 SHIORI Wrapper。不能跨架构混用 DLL：引擎、QuickJS、进程内加载的扩展及 SAORI 都要匹配加载进程。独立 PLUGIN 按加载该插件的进程选包。

Linux 发行包按 `$ORIGIN` 加载相邻的 `libqjs.so`，无需改 `LD_LIBRARY_PATH`，也不需要 Wine。Windows 的 `winrtmc_plugin.dll` 是带有内嵌入口脚本的独立 PLUGIN，仍需同版 `qjs.dll`。Windows FMO 和 WinRT 媒体接口不在 Linux 上模拟。

同目录创建 `index.js`：

```js
import { info } from 'quickshiori';

globalThis.__shiori_load = dir => { info('Loaded', dir); };
globalThis.__shiori_request = raw => {
    if (raw.includes('\r\nID: OnBoot\r\n')) {
        return 'SHIORI/3.0 200 OK\r\nCharset: UTF-8\r\nValue: \\0你好！\\e\r\n\r\n';
    }
    return 'SHIORI/3.0 204 No Content\r\nCharset: UTF-8\r\n\r\n';
};
globalThis.__shiori_unload = () => { info('Unloaded'); };
```

- `index.js` 按 ES 模块执行；回调必须赋给 `globalThis`。`__shiori_dir` 是当前实例的绝对目录，使用正斜杠。`__shiori_request` 必需，另两个回调可省略。
- 三个回调均为同步函数。初始化抛错、返回 `false` 或返回 Promise 会使加载失败；卸载失败仍释放实例。模块顶层可以等待立即完成的微任务，不会等待定时器或外部 I/O。
- 请求和完整响应都是 UTF-8 字符串，按字节长度交接。返回 `null`、`undefined` 或空字符串表示无响应，不等同于协议的 `204`。异常、Promise 或其他非字符串值会产生相应协议的 `500`。每次请求后处理微任务并在队列清空时运行至多一个到期定时器，没有独立的后台事件循环。
- 内置 `quickshiori` 提供日志、日志级别、文件开关和运行时版本。默认写入 `kashiwazaki.log` 以及 Windows 调试器或 Linux stderr。见 [类型声明](quickshiori.d.ts)。

## 模块与原生扩展

支持 `qjs:std`、`qjs:os`，相对导入、绝对路径、`.js`/`.mjs` 和目录 `index`，以及 `node_modules` 中的 `main` 和常见 `exports` 入口。不是完整的 Node.js 解析器，不提供 `require` 或 Node.js API。

动态库内禁用 `std.exit`、`os.Worker`、`os.signal` 和 `os.ttySetRaw`，以免终止宿主或在卸载后遗留线程和回调。独立的 `qjs` 命令行不受影响。

- `import { UkaDll } from 'ukadll'`：加载宿主平台的动态库。`load()` 默认传入该库的目录，`request(raw)` 返回字符串或 `null`，`unload()` 释放句柄。见 [ukadll.d.ts](https://github.com/cronfox/quickshiori/blob/master/module/ukadll/ukadll.d.ts)。
- `import { Saori } from './saori-client.js'`：需要 `saori-client.js`、`saori.js` 和 `ukadll` 原生模块。`new Saori(path)` 会协商版本，`execute(...args)` 返回 `[values, headers]`，主结果是 `headers.Result`，结束后调用 `unload()`。只需解析报文时可从 `saori.js` 单独导入 `KashiwazakiParser`，不依赖原生库。
- `import { sqlite3_db } from 'quickjs_sqlite3'`：SQLite 数据库；显式 `finalize()` 语句并 `close()` 数据库。整数超出 JS 的安全整数范围时以 BigInt 返回；绑定超出有符号 64 位范围的 BigInt 会抛出异常。
- 在 Linux，脚本中显式 `import 'ukadll.dll'`、`import 'quickjs_sqlite3.dll'` 也会查找同名 `.so`。这不是 PE 兼容层。`UkaDll` 对外部 SAORI 支持 YAYA 的 `SAORI_FALLBACK_PATH`（冒号分隔的绝对目录）和 `SAORI_FALLBACK_ALWAYS`（非空且不为 `0` 时跳过原路径）。

## 原生接口

见 [quickshiori.h](https://github.com/cronfox/quickshiori/blob/master/src/quickshiori.h)。保留 `loadu`、`load`、`request`、`unload`，并按 [YAYA 600](https://github.com/YAYA-shiori/yaya-shiori/tree/600) 的方式提供 `multi_loadu`、`multi_load`、`multi_request`、`multi_unload`。正数 ID 对应相互隔离的 JS 运行时，不能用 ID 0 操作默认实例。宿主调用串行执行；不要从回调重入同一个引擎库。

`loadu` 使用 UTF-8，重复调用会卸载并替换默认实例。`load` 在 Windows 使用 OEM 代码页，在 Linux 使用 UTF-8；已有默认实例时不重复初始化。长度使用 C `long`，不含末尾 NUL。所有传入块（包括出错时）由 QuickShiori 释放；响应由调用方释放。Windows 使用 `GlobalAlloc(GMEM_FIXED, ...)` / `GlobalFree`，Linux 使用 `malloc` / `free`。

作为 YAYA 600 的 POSIX SAORI 使用时，将 `quickshiori.dll` 符号链接到 `libquickshiori.so`，由 YAYA 按 `quickshiori_saori_load/request/unload` 调用。入口脚本须处理 SAORI 请求，字典侧选择 UTF-8。

## 构建和测试

需要 CMake ≥ 3.20、Git、Ninja 和 C++20 编译器。Windows 使用 MSVC 和含 C++/WinRT 的 Windows SDK。在目标架构对应的开发者命令提示符（x86、x64 或 ARM64）中运行以下命令，每种架构使用独立构建目录。构建时会运行 `qjsc`，测试时会加载生成的 DLL，因此应在能原生运行目标程序的机器上构建和测试。Linux 使用 GCC 或 Clang。首次配置下载并校验 SQLite 3.55.0 源码；离线可传 `-DFETCHCONTENT_SOURCE_DIR_SQLITE3_EXT=/path/to/unpacked-amalgamation`。QuickJS-NG 固定为 0.19.0。

```sh
git submodule update --init --recursive
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --no-tests=error
cmake --install build --prefix stage --component QuickShiori
```

`build/dist` 是构建目录，分发请使用 `stage`。测试用独立宿主从动态库解析导出，验证生命周期、异常、多实例、UTF-8 路径、原生模块和迁移后的安装目录。在 Linux 可额外配置：

- `-DQUICKSHIORI_SANITIZERS=ON`：使用 ASan 与 UBSan，建议单独创建 Clang Debug 构建目录。
- `-DQUICKSHIORI_YAYA_LIBRARY=/absolute/path/libaya5.so`：用真实的 YAYA 600 双向调用 SHIORI 和 SAORI。
- `-DQUICKSHIORI_YASSP=/absolute/path/yassp`：由 YASSP 加载测试人格，验证启动、后续请求和退出。两个外部互操作测试需要 Python 3。

[CI](https://github.com/cronfox/quickshiori/actions/workflows/ci.yml) 使用 Linux GCC、Linux Clang 检测器及 Windows MSVC x86、x64、ARM64 运行 CTest。推送版本标签后，只有全部测试通过、四个包均通过解包检查且 Windows 二进制架构与包名一致，才会发布安装包。

- `vX.Y.Z`（如 `v0.1.0`）发布为正式 Release，并更新[最新版本](https://github.com/cronfox/quickshiori/releases/latest)。BETA 是开发阶段，不代表预发行。
- 带 `-rc` 后缀的标签（如 `v0.1.1-rc1` 或 `v0.1.1-rc.2`）发布为 Pre-release，不更换 Latest。

两种标签的 `X.Y.Z` 均须与 CMake 项目版本一致。安装包文件名保留完整标签和提交短哈希。要在本地构建对应的候选版，在配置时加上 `-DQUICKSHIORI_RELEASE_TAG=v0.1.1-rc.1`；此时 `process.version` 为 `0.1.1-rc.1`。

许可证见 [LICENSE](LICENSE)。
