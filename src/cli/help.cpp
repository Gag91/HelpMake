#include "hm/cli/cli.hpp"

#include <iostream>
#include <string_view>

namespace hm::cli {

    int help() {
        constexpr std::string_view help = R"HELP(Help_Make - Build System
Usage: hm [options]

Commands:
  -h, --help                 Output this help message
  -v, --version              Output the program version
  -b, --build                Build your project
  -t, --test                 Build and run configs marked Test: true
  -c, --clean                Delete build artifacts (build/HelpMake)
  -l, --license              Output the license information
  -f, --file <file>          Specify a custom HelpMake file
  --show                     Show current configuration
  --dump                     Print raw HelpMake.txt contents
  --create                   Generate HelpMake.txt from build arguments
  --update-lock              Resolve Git dependencies and write HelpMake.lock
  --template <tmp> [name]    Create a project from a template. Use 'list' to show templates.
  --gen <name> [--config <name>]
                             Emit a build/config file for another tool
                             --config selects which config to emit for
                             Available: ninja, cmake, json/compile_commands, .clangd
  -ra, --run-after <cmd>     Build the project, then execute <output> <cmd>
  -rb, --run-before <cmd>    Build the project, then execute <cmd> <output>

Flag Grouping & Shortcuts:
  You can combine short boolean flags: -bvd (build, verbose, debug)
  Value flags must be at the end and use UPPERCASE: -bC=clang++ (build with clang++)

  Lowercase booleans:
    -v (verbose), -d (debug), -q (quiet), -r (rebuild), -w (watch), -j (json),
    -t (time), -n (notify), -y (dry-run), -c (create), -x (nofile),
    -a (config-all), -z (frozen)

  Uppercase values:
    -C (compiler), -V (version), -O (output), -K (kind), -M (modules),
    -P (input), -E (pre), -A (post), -H (pch), -X (linker), -J (jobs)

Build Options (use with -b):
  -Gcc                       Use GNU Compiler Collection
  -Clang                     Use LLVM Clang Compiler
  -MSVC                      Use Microsoft Visual C++ Compiler (Windows only)
  -Zig                       Use Zig Compiler (C/C++ support)
  -ZigCC                     Use Zig Compiler (C mode, zig cc)
  -ZigCpp                    Use Zig Compiler (C++ mode, zig c++)
  -Sere                      Use Sere Compiler
  -Go                        Use Go Compiler (go build)
  -C=<compiler>              Use any compiler (e.g., -C=gcc, -C=python)
  -V=<version>               Use any version (e.g., -V=std=c99)
  --kind=<kind>              Set target kind: executable (default), static, shared

Build Flags:
  -I<path>                   Include a specified directory
  -L<path>                   Link a specified library path
  -F<flags>                  Add specified compiler flags
  -O<file>                   Set output filename (or use -o<file>)
  -J<N>                      Compile N files in parallel (default: all cores)
  -r, --run                  Run the output binary after a successful build
  -a, --config-all           Build all configs in HelpMake.txt
  --config <name>            Build a specific config from HelpMake.txt
  --auto=false               Disable automatic compiler, file, and flag detection
  --force-auto               Force root autodetection even when Config or Subset blocks exist
  --nofile                   Build from command line only (no config file)
  --verbose                  Show detailed build output
  --debug                    Show debug information
  --dry-run                  Show build commands without running them
  --rebuild                  Force full rebuild (ignore timestamps)
  --frozen                   Require Git revisions from HelpMake.lock
  --json                     Generate compile_commands.json
  --no-sep                   Disable incremental build (one-shot compile)
  --notify                   Desktop notification when the build finishes
  --quiet                    Suppress warnings
)HELP";

        std::cout << help << "\n";
        return 0;
    }

} // namespace hm::cli