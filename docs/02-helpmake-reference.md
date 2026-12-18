# HelpMake.txt reference

The complete specification of the `HelpMake.txt` file format.

- **`#`** starts a comment, except inside double quotes. Use `##` to produce a literal `#`.
- Keys are case-sensitive
- Both inline and block forms are accepted for list fields

## File structure

A `HelpMake.txt` file contains, in any order:

1. **Scalar fields** - `Compiler:`, `Version:`, `Output:`, etc.
2. **Blocks** - `InputFiles { }`, `Flags { }`, etc.
3. **Config blocks** - named subtargets that inherit from the root
4. **`Set { }`, `List: name { }` and `For: item in list { }` blocks** - variables and repeated syntax
5. **Dependency blocks** - external libraries to fetch and build (root-only)

Anything outside a block is parsed as a root-level field. Anything inside a `Config: name { }` block overrides the root for that config only.

## Scalar fields

| Field | Type | Default | Description |
|---|---|---|---|
| `Compiler:` | string | auto-detected | Compiler name or path |
| `Version:` | string | auto-detected | Standard flag, such as `std=c++20` |
| `Output:` | string | auto-detected | Path to the output file |
| `Kind:` | `executable`, `static`, `shared` | auto-detected | Type of output |
| `Target:` | string | empty | Target triple. Clang and Zig C/C++ support it; GCC and MSVC show a warning |
| `Run:` | flag | off | Any `Run:` line enables it, including `Run: false`. Remove the line to disable it |
| `PCH:` | string | empty | Precompiled header path |
| `Jobs:` | integer | `0` | Parallel compile jobs; `0` is automatic |
| `Depends:` | list | empty | Dependencies, configs or tasks |
| `Sanitize:` | string | empty | Use one comma-separated value, such as `address,undefined` |
| `Strip:` | bool | `false` | Run `strip` on the output. Ignored on MSVC |
| `Ccache:` | bool | `false` | Use `ccache` if available |
| `Linker:` | string | empty | Alternative linker, such as `mold` or `lld` (GCC/Clang) |
| `Gen:` | string | empty | `ninja`, `cmake`, `.clangd`, `json` or `compile_commands` |

`Target:` and `Linker:` in the file currently override their command-line flags.

If the output has no extension, HelpMake normalizes it:

| Kind | GCC-style toolchains | MSVC |
|---|---|---|
| `executable` | `.exe` added on Windows | unchanged |
| `static` | `lib` prefix and `.a` | `.lib` |
| `shared` | `lib` prefix and `.so` (`.dylib` on macOS) | `.dll` |

On Windows with MinGW, specify `.dll` explicitly for shared libraries.

### Inline vs block

For list fields, the two forms are equivalent:

```txt
# Inline
Flags: -Wall -O2
Includes: include external/glfw/include

# Block (one item per line)
Flags {
    -Wall
    -O2
}
Includes {
    include
    external/glfw/include
}
```
Use the block form when you have more than two items, or when you want to add a comment next to each item.

### Conditionals

Prefix a line with a condition. If it does not match, the line is skipped.

```txt
Flags {
    -Wall
    linux: -fPIC
    !win: -DNOT_WINDOWS
    gcc: -Wextra
}

!win: ?mold: Linker: mold
```

| Tag | Matches |
|---|---|
| `win`, `windows` | Windows |
| `linux` | Linux |
| `mac`, `darwin`, `macos`, `osx` | macOS |
| `unix` | Any non-Windows platform |
| `x64`, `x86_64`, `amd64` | 64-bit x86 |
| `arm64`, `aarch64` | ARM64 |
| `x86`, `i386`, `i686` | 32-bit x86 |
| `gcc` | GCC (`gcc` or `g++`) |
| `g++` | `g++` |
| `clang` | Clang (`clang` or `clang++`) |
| `clang++` | `clang++` |
| `msvc`, `cl` | MSVC |
| `?program` | The program exists in `PATH` |
| `?file.ext` | The file exists |
| `!<tag>` | Negation |

Conditions can be chained. Platform tags check the machine running `hm`, not the target set by `Target:`.

`Task: name { }`

A named group of shell commands. A task runs only when its name is listed in `Depends:`.

```txt
Task: build_web {
    Check: web/src/index.js
    Generate: web/dist/bundle.js
    npm run build
}

Depends: build_web
```

- `Check:` lists input files.
- `Generate:` names the output file.
- A task runs when its output is missing, its commands or output setting change, or a checked file is newer.
- Without `Generate:`, a `.time` file in `build/HelpMake/tasks/` is used.
- Each command runs separately, so `cd` does not carry to the next line.
- Commands cannot contain `}` because it closes the block.

`PkgConfig { }`

Adds the output of `pkg-config --cflags --libs` for each package. HelpMake warns if `pkg-config` is missing or fails.

```txt
PkgConfig {
    gtk+-3.0
    openssl
}
```

`Gen { }`

Generates files for other tools during parsing.

```txt
Gen {
    ninja
    cmake
    compile_commands
}
```

### Blocks
`InputFiles { }`
List of source files or glob patterns to compile.

```txt
InputFiles {
    src/*.cpp
    src/**/*.cc
    lib/vendor/*.c
}
```
## Glob rules

### Pattern	Matches
- src/*.cpp	Every .cpp directly under src/
- src/**/*.cpp	Every .cpp recursively under src/
- *.cpp	Every .cpp in the current directory
- src/main.cpp	That exact file
- ** is HelpMake's own recursive marker - it does not rely on shell globbing, so it works on Windows cmd, PowerShell, and bash identically.

Files are deduplicated automatically.
The file extensions are not restricted - anything matched by the glob is passed to the compiler as-is.

`Includes { }`
Directories added to the include search path.

```txt
Includes {
    include
    external/glfw/include
    .
}
```
Each entry is translated to `-I<path>` (or `/I<path>` on MSVC) in every compile command. The . entry adds the current directory.

`Flags { }`
Additional flags passed to both compile and link commands.

```txt
Flags {
    -Wall
    -Wextra
    -O2
    -DNDEBUG
}
```
Flags starting with -l or /l are separated out and only passed to the link step, so link order is always correct.

`Modules { }`
C++20 module interface units. See Modules for full details.

```txt
Modules {
    src/math.cppm
    src/graphics.ixx
}
```
Supported extensions: .cppm, .ixx, .mpp, .cxxm, .c++m, .ccm, and any file listed under Modules { } (HelpMake adds the right -xc++-module / -xc++ flag automatically).

`Fetch { }`
Clone a git repository at build time.

```txt
Fetch {
    https://github.com/user/repo.git -> include/repo
    https://github.com/glfw/glfw.git -> external/glfw/include
}
```
Left side: the clone URL
Right side: the subdirectory inside the cloned repo that should be added to the include path
Repos clone into `build/HelpMake/dep/<repo-name>/`
HelpMake adds `-I<cloned-path>/<subdir>` to the compile flags automatically
Requires git on PATH. Failing to find git is a fatal error.
**For dependencies that need to be built or linked, use [`Dependency: name { }`](#dependency-blocks) instead.**

Use `hm --update-lock` to record the resolved Git revision in `HelpMake.lock`, and `hm -b --frozen` to build using those exact revisions.

`PreBuild { }` / `PostBuild { }`
Commands run before / after the build.

```txt
PreBuild {
    python3 tools/gen_version.py
    mkdir -p build/assets
}

PostBuild {
    strip build/app
    cp build/app ../dist/
}
```
Multiple entries are joined with && and run as a single shell command
A failing PreBuild aborts the build
A failing PostBuild is a warning - the binary is still reported as built

`Copy { }`
Copy files or directories into the output area after a successful build.

```txt
Copy {
    assets -> build/assets
    config/*.json -> build/config
    README.md -> build/
}
```
Syntax: source -> destination. Supports:
- Single file: `src -> dir` copies the file into `dir/`.
- Directory: `src/ -> dest/` copies recursively.
- Glob: `config/*.json -> dest/` copies matching files. `dest/` must already exist.
Missing sources are a fatal error.

`Package { }`
Create a `.zip` or `.tar.gz` release archive after a successful build, without external tools or a `PostBuild` script.

```txt
Config: release {
    Output: build/app
    Strip: true
    Package {
        Output: build/release.zip
        build/app
        README.md
        LICENSE
    }
}
```
`Output:` is the archive path; its extension picks the format (`.zip`, `.tar.gz` or `.tgz`). Every other line is a file or directory to include.
On Windows `.zip` archives use PowerShell's `Compress-Archive`; on Linux/macOS HelpMake uses the system `zip` (for `.zip`) or `tar` (for `.tar.gz`), so those must be installed.
Any other extension is an error. Packaging is skipped for `--dry-run` and only runs if the build itself succeeded.

`Set { }`
Variable definitions. See [Variables](05-variables.md).

```txt
Set {
    CXX: g++
    CXX_STD: c++20
}
```

### Lists and `For` loops

`List: name {}` defines a list, with one value per line. A list value containing a glob is expanded using the same rules as `InputFiles {}`. Glob matches are sorted; a glob that matches no files is an error.

`For: variable in list { }` repeats its body once for each list value. Use `${variable}` anywhere in the body to insert the current value. The body is expanded as ordinary HelpMake text, so it can contain any syntax that is valid at that location, the generated text is then parsed normally.

```txt
List: tests11 {
    any
    atomic
    flat_map
}

For: test in tests11 {
    Config: test-${test}-11 {
        Test: true
        Run: true
        Version: -std=c++11
        InputFiles {
            test/doctest_main.cpp
            test/t-${test}-11.cpp
        }
    }
}
```

List globs produce file paths that can be used as the loop value:

```txt
List: sources {
    src/*.cpp
}
```

Declare lists at the root level before using them. `For` loops can appear wherever their body is valid HelpMake syntax. Nested loops are not supported(yet). Use `$$` to emit a literal `$` in a loop body.

`Arguments { }`
Per-config boolean flags (only valid inside a Config: block):

```txt
Config: dev {
    Arguments {
        verbose
        run
    }
}
```
Available: verbose, debug, run, time, json, rebuild, notify, quiet.

## Config blocks
Define multiple targets in one file:

```txt
Compiler: g++
Version: std=c++20
Output: build/app.exe
InputFiles {
    src/*.cpp
}

Config: debug {
    Flags: -g -O0 -DDEBUG
    Output: build/debug.exe
}

Config: release {
    Compiler: clang++
    Flags: -O3 -DNDEBUG -flto
    Output: build/release.exe
}
```
A config inherits these settings when it does not set its own: `Compiler`, `Version`, `Output`, `Flags`, `InputFiles`, `Includes`, `Modules`, `Kind`, `PreBuild`, `PostBuild`, `Copy`, `Depends` and tasks.

It also inherits these enabled options: verbose, debug, dry-run, quiet, notify, rebuild, json and time. Disabling separate compilation is inherited too.

`PCH`, `Jobs`, `Run`, `Target`, `Linker`, `Sanitize`, `Strip`, `Ccache`, `PkgConfig`, `Package` and `Subset` are not inherited. Set them inside each config that needs them. This currently also applies to command-line options such as `--run` and `--strip`.

Build them:

```bash
hm -b --config debug
hm -b --config release
hm -b --config debug --config release
hm -b --config-all
```
Config names may not contain spaces. Duplicate config names are a parse error.

### Typo detection
HelpMake recognizes common misspellings and rejects them at parse time:

```txt
Compilr: g++       # Error: Found 'Compilr'. Did you mean Compiler ?
InputFile {        # Error: Found 'InputFile {'. Did you mean InputFiles ?
Kind: exectuable   # Error: Invalid Kind 'exectuable'. Did you mean executable ?
```
The check runs at line granularity - one bad line never masks another.

### Dependency Linker Ordering

When linking against multiple external libraries, traditional C/C++ linkers (like GNU `ld` and `lld`) read libraries from left to right and discard them if they don't resolve a symbol immediately. This means `libpng` must come *before* `zlib` if `libpng` depends on `zlib`.

HelpMake handles this automatically. When you use `Depends: libpng, zlib`, HelpMake wraps the generated link flags in `-Wl,--start-group` and `-Wl,--end-group` (for GCC/Clang). This tells the linker to repeatedly scan the libraries until all symbols are resolved, making the order you write them in completely irrelevant.

*(Note: MSVC on Windows does not require this, so HelpMake skips the grouping there).*


#### `Subset { }`
Build other projects inside a workspace (monorepo) from a root `HelpMake.txt`.

```txt
Subset {
    libs/math
    tools/cli
    build/custom_config.txt
}
```
You can also use the inline field: `Subset: libs/math`.
Subsets require `hm` in `PATH` and run before `PreBuild`.
A failing subset aborts the root build.

### Common gotchas
- src/\*.cpp is not recursive. Use src/**/*.cpp for recursive.
- Empty blocks are fine. Flags { } on one line or empty on two lines does nothing.
- Comments inside blocks work. # not this file inside InputFiles { } skips that line.
- [[name]] is expanded in every field and block entry. See [Variables](05-variables.md).
- **`Dependency:` blocks are root-only.** They cannot appear inside `Config: { }`. Use `Depends:` on the config.
- **`Git:` and `Url:` are not interchangeable.** `git clone` fails on tarballs - use `Url:` for `.tar.gz` / `.zip`.
- **Put `Dependency:` blocks before any `Config:` block.** The splitter doesn't recognize `Dependency:` after a config section.
