---
layout: home

hero:
  name: HelpMake
  text: A C/C++ build system that needs no config file
  tagline: Point hm -b at any project. It figures out the rest.
  image:
    src: /logo.png
    alt: HelpMake Logo
  actions:
    - theme: brand
      text: Getting started
      link: /01-getting-started
    - theme: brand
      text: Install
      link: /install
    - theme: alt
      text: Docs
      link: /README
    - theme: alt
      text: View on GitHub
      link: https://github.com/Gag91/Help_Make

features:
  - title: Zero config
    details: Detects compiler, sources, includes, link flags, and output name automatically.
  - title: Cross-platform
    details: One file, Windows / Linux / macOS. Built-in platform conditionals.
  - title: Tiny
    details: ~50KB binary. No runtime, no dependencies, no generator step.
---

<div style="text-align: center; margin-top: 50px; margin-bottom: 60px;">
  <h3 style="margin-bottom: 24px; font-size: 20px; font-weight: 600; color: var(--vp-c-text-1);">Download HelpMake for your OS</h3>
  <div style="display: flex; flex-wrap: wrap; gap: 16px; justify-content: center;">
    <a href="https://github.com/Gag91/Help_Make/releases/latest/download/hm-windows-x86_64.zip" style="display: inline-block; padding: 14px 32px; border-radius: 28px; font-size: 16px; font-weight: 600; text-decoration: none; background-color: var(--vp-button-brand-bg); color: var(--vp-button-brand-text);">Download for Windows</a>
    <a href="https://github.com/Gag91/Help_Make/releases/latest/download/hm-linux-x86_64.tar.gz" style="display: inline-block; padding: 14px 32px; border-radius: 28px; font-size: 16px; font-weight: 600; text-decoration: none; background-color: var(--vp-button-brand-bg); color: var(--vp-button-brand-text);">Download for Linux</a>
    <a href="https://github.com/Gag91/Help_Make/releases/latest/download/hm-macos-x86_64.tar.gz" style="display: inline-block; padding: 14px 32px; border-radius: 28px; font-size: 16px; font-weight: 600; text-decoration: none; background-color: var(--vp-button-brand-bg); color: var(--vp-button-brand-text);">Download for macOS</a>
  </div>
</div>


> **Editor Support:** Get syntax highlighting for `HelpMake.txt` in VS Code. [Install the HelpMake extension](https://marketplace.visualstudio.com/items?itemName=Xavi99.helpmake)

![HelpMake Demo](/HelpMake.gif)

# HelpMake

**Point `hm -b` at any C/C++ project. No CMakeLists. No Makefile. One command.**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://isocpp.org/)
[![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-blue.svg)]()
[![Version](https://img.shields.io/badge/version-12.6.0-green.svg)](https://github.com/Gag91/Help_Make/releases)
[![GitHub Stars](https://img.shields.io/github/stars/Gag91/Help_Make?style=social)](https://github.com/Gag91/Help_Make/stargazers)

HelpMake is a build system for people who think CMake is too much and Make is too little.

**No config file ?** No problem, use `hm -b` and HelpMake auto-detects everything you need, source files, include dirs, compiler, standard, kind, link flags, output name and more... Then it builds and here you are, your project has been build whitout the need of any config file !

```bash
cd your-existing-project
hm -b                # detects everything, builds
```
If you need more control, feel free to make a config file named "HelpMake.txt".
Your are **not** forced to use the specific file name, you can use `hm -b -f=filename.txt` to use a custom config file name.

```txt
Compiler: g++
Version: std=c++20
Output: build/app.exe
InputFiles {
  src/**/*.cpp # built-in recusrive glob
}

Includes {
  include 
}

Flags {
  -Wall
  -O2
  linux: -pthread
  win: /W4 
}
```

```bash
hm -b           # build
hm -b --watch   # rebuild on save
hm -b --dry-run # preview build commands without executing them
hm --test       # run every config marked Test: true
hm -b --debug   # debug mode
hm -b --verbose # verbose mode
hm -b --time    # shows how much time it took to do each step
```
## Comparaison
| | HelpMake | CMake | Make |
|---|---|---|---|
| Zero-config builds | ✅ `hm -b` just works | ❌ requires `CMakeLists.txt` | ❌ requires `Makefile` |
| Learning curve | one file, ~10 keywords | CMakeLists + CMakeLang + generators | Makefile syntax + tab-vs-space archaeology |
| Cross-platform | ✅ built-in platform conditionals | ✅ | ❌ shell-dependent |
| Parallel builds | ✅ `-j N` by default | ✅ | needs `-j` + careful deps |
| C++20 modules | ✅ GCC + Clang, verified | ✅ (3.28+) | manual `--precompile` wiring |
| Precompiled headers | ✅ all toolchains | ✅ | manual |
| Watch mode | ✅ built-in | needs wrapper | needs wrapper |
| Test runner | ✅ built-in | CTest | manual |
| Dependency fetching | ✅ `Dependency: { }` | FetchContent | manual |
| File size of config | ~15 lines | ~50 lines | ~30 lines |

HelpMake is **not** a Cmake replacment, HelpMake was maded to **just works** on any scale-project whit the right config, a config that you can see whitout scrolling.

If you just want `hm -b` to build your project on any platform from a config file - **or from no file at all** - HelpMake is for you.

## Install

**Requirements:** `git` and a C++20 compiler.

### Linux / macOS:
```bash
curl -fsSL https://raw.githubusercontent.com/Gag91/Help_Make/main/install.sh | bash
```

### Windows:
```cmd
curl -fsSL -o install.bat https://raw.githubusercontent.com/Gag91/Help_Make/main/install.bat && install.bat
```

### Manual build:
```bash
git clone https://github.com/Gag91/HelpMake
cd HelpMake
g++ -std=c++20 src/cli/*.cpp src/executor/*.cpp src/fs/*.cpp \
src/generator/*.cpp src/getters/*.cpp src/init/*.cpp \
src/parser/*.cpp src/process/*.cpp src/toolchain/*.cpp \
src/main.cpp src/templates/*.cpp -o hm -Iinclude
```
Then put `hm` on your `PATH` manually.

## What's new
- Improved build output UI.
- Updated the demo GIF and documentation.
- `--template` for creating new projects.
- `shared` target kind.
- `--target` flag and `Target:` field.
- Response file support for object compile commands.

[Full changelogs](docs/Change_Logs.md)

## Features

### Zero-config builds

Run `hm -b` in a directory with no config file and HelpMake:

- Detecs `gcc`, `clang`, `cl`, `g++`, `clang++`, `zig c++`, `zig cc`, `zig`, `go`, `rustc`, `python3` (based on source extensions) and picks the first one on `PATH`
- Runs `<compiler> -dumpversion` and selects the newest standard it supports
- Walks trough `src/`, `source/`, `code/`, `app/` (or `.` if none exist), skipping `.git/`, `build/`, `node_modules/`, `vendor/`, `test/`, etc.
- Follows `#include "x.hpp"` to find `x.cpp` companions anywhere in the tree
- Scans for `main(` and picks `Kind: executable` or `Kind: static`
- Finds `include/`, `inc/`, `headers/`, `api/`, or `public/` directories
- Reads `#include <...>` for `-pthread`, `-lm`, `-ldl`, `-lz`, `-lcurl`, `-lssl -lcrypto`
- Looks for `Output:` by scanning potential config files that may contain a project main. if nothing was found, HelpMake uses the parent path as output name. if HelpMake goes through any problems, it will use  `a.exe/out` as output name. 
- Reports every detected value under `Info:` so you can see exactly what was inferred

### Language-agnostic

Compiles C, C++, Zig, Go, Assembly or anything with a CLI compiler. Built-in toolchains for the common cases; `-C=<command>` for everything else.

### Toolchains

| | GCC | Clang | MSVC | Zig C++ | Zig CC | Zig | Go |
|---|---|---|---|---|---|---|---|
| Compile | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ |
| Static libraries | ✅ | ✅ | ✅ | ✅ | ✅ | - | - |
| Precompiled headers | ✅ | ✅ | ✅ | ✅ | ✅ | - | - |
| C++20 modules | ✅ | ✅ | ✅ | - | - | - | - |
| Response files | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | - |

### Build features
- **`Config: name { }`** - Configs. `hm -b --config debug`, `--config release`, `--config-all`.
- **`Dependency: name { }`** - fetch, link flags, use case example: `Depends: sdl`. Cache at `build/HelpMake/dep/`.
- ** Git dependencies** - `hm --update-lock` saves exact Git hash in `HelpMake.lock`, `hm -b --frozen` to use them.
- **`Set { }` variables** - `[[name]]` variables, `--var NAME=VALUE` to override an existing variable.
- **Lists and `For` loops** - repeat any HelpMake block or fields from explicit values or file globs.
- **Conditionals** - `win:`, `linux:`, `mac:`, `?foo.txt:`, `clang:`, `gcc:`, `!tag:` on any line.
- **Precompiled headers** - `PCH:` field. Works on GCC, Clang, MSVC, Zig C++.
- **C++20 modules** - `Modules { }` block. Precompiles modules and link them.
- **Static and shared libraries** - `Kind: static` or `Kind: shared`.
- **Incremental builds** - header tracking via `.d` files, flags chnage invalidation through `.buildid`, per-compiler isolation.
- **Parallel compilation** - `-j N`, defaults to `std::thread::hardware_concurrency()`.
- **Response files** - automatic for commands over 8K chars. Windows-safe.
- **`PreBuild { }` / `PostBuild { }` / `Copy { }`** - explicitly runs commands after/before the build.
- **`Fetch { }`** - clones a repo and include it.
- **Target triples** - `Target:` or `--target=<triple>`.

### IDE and CI
- `hm -b --json` - emits `compile_commands.json`.
- `hm --gen --json` - emits `compile_commands.json`.
- `hm --gen ninja` - emits `build.ninja`.
- `hm --gen cmake` - emits `CMakeLists.txt`.
- `hm --gen .clangd` - emits `.clangd`.
- **Exit codes** - 0 on success, 1 on any failure. CI-ready.

### Quality of life
- Typo detection - `Compilr:` → "Did you mean `Compiler`?"
- No boilerpate.
- 
## Quick Start

### Zero-config (no file)

```bash
cd your-existing-project
hm -b
```

### Minimal config

```txt
Compiler: g++
Version: std=c++20
Output: build/app.exe

InputFiles {
    src/**/*.cpp
}

Includes {
    include
}

Flags {
    -Wall -O2
    win: /W4
    linux: -pthread
    mac: -pthread
}
```

```bash
hm -b            # build
hm -b -w -r      # rebuild + rerun on save
hm --clean       # delete build cache
```

## Common Workflows

### Multi-config builds

```txt
Compiler: g++
InputFiles { src/*.cpp }

Config: debug {
    Flags: -Wall -g -O0 -DDEBUG
    Output: build/app-debug
}

Config: release {
    Flags: -Wall -O3 -DNDEBUG
    Output: build/app-release
}
```

```bash
hm -b --config debug
hm -b --config release
```

### Using an external library

```txt
Dependency: raylib {
    Git: https://github.com/raysan5/raylib
    Tag: 5.5
    Build: cmake -B build -DBUILD_EXAMPLES=OFF
    Build: cmake --build build
    Include: src
    Link: build/raylib/libraylib.a
}

Config: app {
    Depends: raylib
    InputFiles { src/main.c }
}
```

### Tests in CI

```txt
Config: test-core {
    Test: true
    Output: build/test-core
    InputFiles { tests/core.cpp }
}

Config: test-api {
    Test: true
    Output: build/test-api
    InputFiles { tests/api.cpp }
}
```

```bash
hm --test       # builds + runs both, exits 1 on any failure
```

### Generating compile_commands.json for clangd

```bash
hm -b --json
```

## Configuration Reference

Full documentation lives in [`docs/`](docs/).

### Scalar fields

Most fields are **optional** - HelpMake auto-detects it when omitted. See [Auto-detection](docs/11-auto-detection.md).

```txt
Compiler: g++           # auto-detected from source extensions
Version: std=c++20      # auto-detected from compiler -dumpversion
Output: build/app       # auto-detected from manifests, main.*, or dir name
Kind: static            # auto-detected from presence of main(
Run: true               # never auto-detected
PCH: include/pch.hpp    # never auto-detected
Jobs: 8                 # default: all cores
Test: true              # mark as a test target (hm --test)
Depends: raylib, lua    # depends multiple dependencies.
```

### Blocks

```txt
Strip: true
Ccache: true
InputFiles {
    src/**/*.cpp
}

Includes {
    include
    external/glfw/include
}

Flags {
    -Wall
    -O2
}

Modules {
    math.cppm
    graphics.ixx
}

Fetch {
    https://github.com/user/repo.git -> include/repo
}

Copy {
    assets -> build/assets
}

PreBuild {
    python3 tools/gen_version.py
}

```

### Conditionals

Prefix any line with `win:`, `linux:`, `mac:`, `?program:`, `?file.txt:`, `gcc:`, or `!<tag>:`:

```txt
Flags {
    -Wall
    win: /W4 /permissive-
    linux: -Wextra -fPIC
    mac: -Wextra
    clang: -Weverything
    ?file.txt: ?file.cpp: -Wextra # chained conditionals
}
```

### Full CLI

Run `hm --help` for the full list, or see [`docs/03-cli-reference.md`](docs/03-cli-reference.md).

## Supported Toolchains

| Toolchain | Binary | PCH | Modules | Static libs | Response files |
|---|---|---|---|---|---|
| GCC | `g++` / `gcc` | ✅ | ✅ | ✅ | ✅ |
| Clang | `clang++` / `clang` | ✅ | ✅ | ✅ | ✅ |
| MSVC | `cl.exe` | ✅ | ✅ | ✅ | ✅ |
| Zig C++ | `zig c++` | ✅ | - | ✅ | ✅ |
| Zig CC | `zig cc` | ✅ | - | ✅ | ✅ |
| Zig | `zig` | - | - | - | ✅ |
| Go | `go` | - | - | - | - |
| Generic | any | - | - | ✅ | ✅ |

Full toolchain notes: [`docs/04-toolchains.md`](docs/04-toolchains.md).

## Documentation
The [Docs](https://gag91.github.io/HelpMake/)
- [Getting started](docs/01-getting-started.md)
- [HelpMake.txt reference](docs/02-helpmake-reference.md)
- [CLI reference](docs/03-cli-reference.md)
- [Supported toolchains](docs/04-toolchains.md)
- [Variables](docs/05-variables.md)
- [Precompiled headers](docs/06-pch.md)
- [C++20 modules](docs/07-modules.md)
- [Static libraries](docs/08-static-libs.md)
- [Build directory layout](docs/09-build-directory.md)
- [FAQ](docs/10-faq.md)
- [Auto-detection](docs/11-auto-detection.md)
- [Changelog](docs/Change_Logs.md)


## Contributing

Bugs, feature requests, and doc improvements are welcome.

- [Open an issue](https://github.com/Gag91/HelpMake/issues)
- [Submit a PR](https://github.com/Gag91/HelpMake/pulls)
- [Discord](https://discord.gg/tccpp) - fastest way to reach me

If HelpMake saves you time, star the repo - it helps other developers find it.

## License

MIT - see [LICENSE](LICENSE).
