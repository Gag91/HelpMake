# Getting started

This guide walks you through building your first project with HelpMake in under five minutes. You can start with **no config file at all** - HelpMake will detect everything.

## 1. Install HelpMake

Follow the [installation guide](../README.md#installation) in the main README. Once `hm` is on your PATH, verify it:

```bash
hm --version
```

You should see:

```text
Help_Make - Build System
Version: 12.5.2
...
```

## 2. Try it with zero config

`cd` into any existing C/C++ project (or create an empty directory with a `main.cpp`) and run:

```bash
hm -b
```

HelpMake detects:

- **Compiler** - honors `CXX` / `CC` / `CROSS_COMPILE` env vars first, then probes `gcc`, `clang`, `g++`, `clang++`, `cl`, etc. based on your source extensions
- **Version** - runs `<compiler> -dumpversion` and picks the newest standard it supports
- **Input files** - walks `src/` (or `.`), excluding `.git/`, `build/`, `node_modules/`, `test/`, etc.
- **Includes** - finds `include/`, `inc/`, `headers/`, `api/`, `public/`
- **Link flags** - reads `#include <thread>` → `-pthread`, `<cmath>` → `-lm`, `<SDL2/SDL.h>` → `-lSDL2`, etc. (20 system headers, comments and quoted includes ignored)
- **Kind** - scans for `main(` / `WinMain` / `wmain` / `_tmain`, ignoring comments and string literals, and picks `executable` or `static`
- **Output** - reads `Cargo.toml`, `go.mod`, `package.json`, `CMakeLists.txt`, `main.*`, or the directory name (skipping `build/`, `out/`, `dist/`, `bin/`, `tmp/`, `temp/`, `src/`)

Every detected value appears under `Info:` so you know exactly what was inferred. If you don't like what it picked, add a `HelpMake.txt` and pin the field.

## 3. Optional: write a minimal `HelpMake.txt`

If you want control, one file describes your whole build:

```txt
Compiler: g++
Version: std=c++20
Output: build/app.exe

InputFiles {
    src/*.cpp
}

Includes {
    include
}

Flags {
    -Wall
    -O2
}
```

This tells HelpMake to:

- Use g++ with `-std=c++20`
- Compile every `.cpp` directly under `src/` (use `**` for subfolders)
- Add `include/` to the include path
- Write the final executable to `build/app.exe`
- Pass `-Wall` and `-O2` to every compile and link step

Anything you set is used exactly as written - auto-detection is skipped for that field.

## 4. Create a source file

```cpp
#include <iostream>

int main() {
    std::cout << "Hello, HelpMake!\n";
    return 0;
}
```

## 5. Build

```bash
hm -b --verbose
```

The first build compiles every source file and links the result. It ends with a line like:

```text
  └─ Successful in 1.24s  →  build/app.exe
```

Without `--verbose`, a successful build does not print this line.

## 6. Rebuild

Run `hm -b --verbose` again:

```text
[HelpMake] Up to date  (1 files)
  └─ src/main.cpp
```

Nothing is recompiled. The link step still runs. If you edit `src/main.cpp`, it is recompiled before linking.

## 7. Watch mode

```bash
hm -b --watch
hm -b --watch --run
```

HelpMake builds once, then checks the root input files, the include directories and the build file for changes about every 300ms. Press Ctrl+C to exit.

Watch mode rebuilds the root configuration. It does not reload settings from `HelpMake.txt`: restart it after editing that file.

## 8. Auto-detection

Every field is **optional**. When you omit one, HelpMake infers it at build time - a project with no `HelpMake.txt` at all still builds. See [Auto-detection](11-auto-detection.md) for the detection order per field.

A user-specified value always wins over auto-detection. To pin a value, just write it.

The fields with auto-detection are:

| Field | When omitted |
|---|---|
| `Compiler:` | `CXX`/`CC`/`CROSS_COMPILE` env vars, then detected from source extensions and `PATH` |
| `Version:` | detected from `<compiler> -dumpversion` |
| `InputFiles { }` | walks `src/` (or `.`), follows includes for companion sources |
| `Kind:` | detected from presence of `main(` |
| `Includes { }` | finds `include/`, `inc/`, `headers/`, `api/`, `public/` |
| *(link flags)* | read from `#include <...>` lines |
| `Output:` | read from manifests, `main.*`, or directory name |

Every auto-detected value warns in the `Info:` block so you can see exactly what was inferred.

| Field | Type | Auto-detected / default | Description |
|---|---|---|---|
| `Compiler:` | string | probed from extensions | Any compiler name or path. See [Toolchains](04-toolchains.md). |
| `Version:` | string | `<compiler> -dumpversion` | Standard flag passed as `-<value>`. Example: `std=c++20` becomes `-std=c++20`. |
| `Output:` | string | manifest / `main.*` / dir name / `a.out` | Path to the final binary or archive. |
| `Kind:` | `executable` or `static` | `main(` presence | See [Static libraries](08-static-libs.md). |
| `Run:` | bool | `false` | If true, run the binary after a successful build. |
| `PCH:` | string | *(empty)* | Path to a precompiled header. See [PCH](06-pch.md). |
| `Jobs:` | integer | `0` (all cores) | Number of parallel compile jobs. |
| `Depends:` | list | *(empty)* | Comma-separated dependency names. |

## 9. What just happened

HelpMake created a build cache folder:

```text
build/HelpMake/gxx/
├── .root.buildid
├── obj/
│   └── root/
│       └── src/
│           ├── main.cpp.o
│           └── main.cpp.d
└── logs/
    ├── app.txt
    └── raw/
```

- **`main.cpp.o`** is the compiled object file.
- **`main.cpp.d`** lists the headers used to decide when to recompile.
- **`logs/`** holds the build logs.

The directory depends on the toolchain, such as `gxx/`, `clangxx/`, `gcc/`, `clang/`, `msvc/` or `zig-c++/`.

## Next steps

- Full auto-detection rules - [see Auto-detection](11-auto-detection.md)
- Add more files - [see glob rules](02-helpmake-reference.md#inputfiles)
- Compile a second target - [see Config blocks](02-helpmake-reference.md#config-blocks)
- Speed up with precompiled headers - [see PCH guide](06-pch.md)
- Try a different toolchain - [see Toolchains](04-toolchains.md)
- Full flag list - [see CLI reference](03-cli-reference.md)
- Pull in a third-party library - [see Dependency blocks](02-helpmake-reference.md#dependency-blocks)
