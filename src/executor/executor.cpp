#include "hm/parser/parser.hpp"
#include "hm/process/process.hpp"
#include "hm/toolchain/compiler.hpp"
#include "hm/util/pretty.hpp"
#include "hm/util/strings.hpp"

#include "hp/colors/color.hpp"
#include "hp/other/other.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <utility>

struct ModuleScanResult {
    std::string sourceFile;
    std::string providesModule;
    std::vector<std::string> requiresModules;
};

ModuleScanResult parseP1689Json(const std::string &jsonPath, const std::string &srcFile) {
    ModuleScanResult result;
    result.sourceFile = srcFile;

    std::ifstream in(jsonPath);
    if (!in)
        return result;

    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    std::size_t provPos = content.find("\"provides\"");
    if (provPos != std::string::npos) {
        std::size_t namePos = content.find("\"logical-name\"", provPos);

        if (namePos != std::string::npos) {
            std::size_t start = content.find('"', namePos + 15) + 1;
            std::size_t end = content.find('"', start);
            result.providesModule = content.substr(start, end - start);
        }
    }

    std::size_t reqPos = content.find("\"requires\"");
    if (reqPos != std::string::npos) {
        std::size_t current = reqPos;

        while ((current = content.find("\"logical-name\"", current)) != std::string::npos) {
            std::size_t start = content.find('"', current + 15) + 1;
            std::size_t end = content.find('"', start);
            result.requiresModules.push_back(content.substr(start, end - start));
            current = end;
        }
    }

    return result;
}

ModuleScanResult scanModuleSource(const std::string &srcFile) {
    ModuleScanResult result;
    result.sourceFile = srcFile;

    std::ifstream in(srcFile);
    if (!in)
        return result;

    std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string stripped = stripSource(source);
    const std::regex moduleDeclaration(R"(^\s*(?:export\s+)?module\s+([A-Za-z_][A-Za-z0-9_.:]*)\s*;)");
    const std::regex moduleImport(R"(^\s*(?:export\s+)?import\s+([A-Za-z_][A-Za-z0-9_.:]*)\s*;)");

    std::istringstream lines(stripped);
    std::string line;
    while (std::getline(lines, line)) {
        std::smatch match;
        if (std::regex_search(line, match, moduleDeclaration)) {
            std::string moduleName = match[1].str();
            if (!moduleName.starts_with(':'))
                result.providesModule = std::move(moduleName);

            continue;
        }

        if (std::regex_search(line, match, moduleImport)) {
            std::string moduleName = match[1].str();

            if (moduleName.starts_with(':') && !result.providesModule.empty()) {
                std::size_t partition = result.providesModule.find(':');
                moduleName = result.providesModule.substr(0, partition) + moduleName;
            }

            if (std::find(result.requiresModules.begin(), result.requiresModules.end(), moduleName) == result.requiresModules.end())
                result.requiresModules.push_back(std::move(moduleName));
        }
    }

    return result;
}

int Parser::execute() {
    if (cfg.compiler.empty() && cfg.v_inputFiles.empty() && cfg.v_Subsets.empty() && cfg.v_Depends.empty()) {
        for (const auto &[name, config] : configs) {
            if (config.isDefault) {
                cfg.v_Info[std::format("[HelpMake] No root target defined. Using default Config '{}'.", name)] = hp::YELLOW;
                return executeConfigs({name});
            }
        }
        hp::printlnCl("\n[HelpMake] Error: No root target defined in HelpMake.txt.", hp::RED);
        if (!configs.empty()) {
            bool allTests = std::ranges::all_of(configs, [](const auto &kv) { return kv.second.test; });
            if (allTests)
                hp::printlnCl("Run 'hm --test', or specify '--config <name>' / '--config-all'. Available configs:", hp::YELLOW);
            else
                hp::printlnCl("Specify '--config <name>' or '--config-all'. Available configs:", hp::YELLOW);

            for (const auto &[n, _] : configs)
                std::cout << "  - " << n << "\n";
        }
        return 1;
    }

    builtConfigs.clear();
    Config local = cfg;
    if (resolveDependencies(local, "[HelpMake]") != 0)
        return 1;
    return executeConfig(local, "");
}

int Parser::buildCommand() {
    if (cfg.compiler.empty()) {
        hp::printlnCl("Error: No compiler specified.", hp::RED);
        return 1;
    }
    if (cfg.inputFile.empty()) {
        hp::printlnCl("Error: No input files specified.", hp::RED);
        return 1;
    }
    if (cfg.output.empty()) {
        if (!cfg.quiet)
            hp::printlnCl("Warning: No output specified. Using a.exe", hp::YELLOW);
        cfg.output = "a.exe";
    }

    cfg.v_inputFiles = splitArgs(cfg.inputFile);
    cfg.v_Flags = splitArgs(cfg.flags);
    cfg.includeFiles = splitArgs(cfg.includes);
    cfg.v_Modules = splitArgs(cfg.modules);

    if (cfg.verbose) {
        std::cout << std::format("Compiler:    {}{}\n", hp::getColorCode(hp::YELLOW), cfg.compiler)
                  << hp::getColorCode(hp::RESET);
        std::cout << std::format("Version:     {}{}\n", hp::getColorCode(hp::YELLOW), cfg.version)
                  << hp::getColorCode(hp::RESET);
        std::cout << std::format("Input Files: {}{}\n", hp::getColorCode(hp::YELLOW), cfg.inputFile)
                  << hp::getColorCode(hp::RESET);
        std::cout << std::format("Output:      {}{}\n", hp::getColorCode(hp::YELLOW), cfg.output)
                  << hp::getColorCode(hp::RESET);
        std::cout << std::format("Flags:       {}{}\n", hp::getColorCode(hp::YELLOW), cfg.flags)
                  << hp::getColorCode(hp::RESET);
    }
    return execute();
}

int Parser::resolveDependencies(Config &c, const std::string &tag) {

    for (const auto &depName : c.v_Depends) {
        auto it = dependencies.find(depName);
        auto c_it = configs.find(depName);
        auto t_it = tasks.find(depName);

        if (t_it != tasks.end())
            continue;
        if (c_it != configs.end())
            continue;
        if (it == dependencies.end()) {
            hp::printlnCl(std::format("{} Error: Undefined dependency '{}' referenced by 'Depends:'", tag, depName), hp::RED);
            return 1;
        }

        auto comp = hm::makeCompiler(c.compiler);

        auto dep = it->second;
        if (cfg.frozen) {
            auto locked = lockEntries.find("dependency:" + depName);
            if (locked == lockEntries.end() || locked->second.url != dep.git || locked->second.commit.empty()) {
                hp::printlnCl(std::format("{} Error: No valid frozen lock entry for dependency '{}'. Run 'hm --update-lock'.", tag, depName), hp::RED);
                return 1;
            }
            if (dep.git.empty()) {
                hp::printlnCl(std::format("{} Error: Frozen builds currently require Git source for dependency '{}'.", tag, depName), hp::RED);
                return 1;
            }
            dep.commit = locked->second.commit;
        }
        std::string depRoot = "build/HelpMake/dep/" + dep.name;

        if (!c.dryRun && buildDependency(dep) != 0)
            return 1;

        for (const auto &inc : dep.includes) {
            std::string fullPath = depRoot + (inc == "." ? "" : "/" + inc);
            c.includeFiles.push_back(fullPath);
            c.flags += " " + comp->includeFlag(fullPath);
        }

        for (const auto &ld : dep.linkDirs) {
            if (comp->isMSVC())
                c.flags += " /LIBPATH:" + depRoot + "/" + ld;
            else
                c.flags += " -L" + depRoot + "/" + ld;
        }

        auto resolveDepLink = [&](const std::string &raw) -> std::string {
            std::string entry = trim(raw);
            if (entry.empty())
                return "";

            if (entry.starts_with("-") || entry.starts_with("/") || entry.starts_with(depRoot))
                return entry;

            std::filesystem::path p(entry);
            bool hasDir = p.has_parent_path();
            bool hasLibExt = entry.ends_with(".a") || entry.ends_with(".lib") ||
                             entry.ends_with(".so") || entry.ends_with(".dll") ||
                             entry.ends_with(".dylib");

            if (hasDir || hasLibExt)
                return depRoot + "/" + entry;

            std::string archiveName = comp->isMSVC() ? (entry + ".lib") : ("lib" + entry + ".a");
            std::string candidate = depRoot + "/" + archiveName;
            if (std::filesystem::exists(candidate))
                return candidate;

            return comp->isMSVC() ? (entry + ".lib") : ("-l" + entry);
        };

        auto resolveDepLinkFlag = [&](const std::string &raw) -> std::string {
            std::string trimmed = trim(raw);
            if (trimmed.empty())
                return "";

            std::string out;
            for (const auto &tok : splitArgs(trimmed)) {
                if (!out.empty())
                    out += " ";

                if (tok.starts_with("-") || tok.starts_with("/") ||
                    tok.ends_with(".a") || tok.ends_with(".lib") ||
                    tok.ends_with(".so") || tok.ends_with(".dll")) {
                    out += tok;
                } else {
                    out += comp->isMSVC() ? (tok + ".lib") : ("-l" + tok);
                }
            }
            return out;
        };

        std::string depLinkFlags;
        for (const auto &lf : dep.linkFlags) {
            std::string resolved = resolveDepLinkFlag(lf);
            if (!resolved.empty())
                depLinkFlags += " " + resolved;
        }

        for (const auto &ln : dep.links) {
            std::string resolved = resolveDepLink(ln);
            if (!resolved.empty())
                depLinkFlags += " " + resolved;
        }

        c.flags += depLinkFlags;
        c.v_Info[std::format("{} {} dependency '{}' from '{}'", tag, c.dryRun ? "Would link" : "Linked", depName, depRoot)] = hp::GREEN;
    }
    return 0;
}

int Parser::executeConfig(const Config &c, const std::string &name) {
    auto t0 = hp::startTimer();
    for (const auto &depName : c.v_Depends) {
        if (configs.contains(depName)) {
            if (depName == name) {
                hp::printlnCl(std::format("Error: Config '{}' cannot depend on itself.", name), hp::RED);
                return 1;
            }

            if (std::find(builtConfigs.begin(), builtConfigs.end(), depName) != builtConfigs.end())
                continue;

            builtConfigs.push_back(depName);

            if (!cfg.quiet)
                hp::printlnCl(std::format("[HelpMake] Building dependency config '{}' for '{}'...", depName, name), hp::CYAN);

            Config depCfg = inheritConfig(configs[depName]);
            std::string depTag = std::format("[HelpMake] Config '{}':", depName);

            if (autoDetectConfig(depCfg, depTag, depCfg.v_Subsets.empty()) != 0)
                return 1;

            if (!depCfg.autoDetect && !depCfg.forceAuto && depCfg.v_Subsets.empty()) {
                bool missing = false;
                if (depCfg.compiler.empty()) {
                    hp::printlnCl(std::format("{} Error: Compiler not specified (auto-detection disabled).", depTag), hp::RED);
                    missing = true;
                }
                if (depCfg.v_inputFiles.empty()) {
                    hp::printlnCl(std::format("{} Error: InputFiles not specified (auto-detection disabled).", depTag), hp::RED);
                    missing = true;
                }
                if (depCfg.output.empty()) {
                    hp::printlnCl(std::format("{} Error: Output not specified (auto-detection disabled).", depTag), hp::RED);
                    missing = true;
                }
                if (missing)
                    return 1;
            }

            if (executeConfig(depCfg, depName) != 0) {
                hp::printlnCl(std::format("Error: Failed to build dependency config '{}'.", depName), hp::RED);
                return 1;
            }
        } else if (tasks.contains(depName)) {
            const auto &task = tasks[depName];

            std::string timeFile = "build/HelpMake/tasks/" + task.name + ".time";
            std::filesystem::create_directories("build/HelpMake/tasks");

            std::string checkTarget = task.output.empty() ? timeFile : task.output;

            std::string currentSignature = "Output: " + task.output + "\n";
            for (const auto &cmd : task.commands)
                currentSignature += cmd + "\n";

            std::string previousSignature;
            if (std::ifstream in(timeFile); in) {
                previousSignature.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            }

            bool needsRun = !std::filesystem::exists(checkTarget) || (currentSignature != previousSignature);

            if (!needsRun && !task.checks.empty()) {
                auto targetTime = std::filesystem::last_write_time(checkTarget);
                for (const auto &check : task.checks) {
                    if (std::filesystem::exists(check) && std::filesystem::last_write_time(check) > targetTime) {
                        needsRun = true;
                        break;
                    }
                }
            }

            if (needsRun) {
                if (!cfg.quiet)
                    hp::printlnCl(std::format("\n[HelpMake] Running task: {}", task.name), hp::CYAN);

                if (!task.output.empty()) {
                    if (!std::filesystem::path(task.output).parent_path().empty())
                        std::filesystem::create_directories(std::filesystem::path(task.output).parent_path());
                }

                for (const auto &cmd : task.commands) {
                    if (cfg.verbose || cfg.debug)
                        hp::printlnCl(std::format("[Task {}] {}", task.name, cmd), hp::YELLOW);

                    auto res = hm::Process::run(cmd);
                    if (res.exitCode != 0) {
                        hp::printlnCl(std::format("\n[HelpMake] Error: Task '{}' failed.", task.name), hp::RED);
                        if (!res.output.empty())
                            hp::printlnCl(res.output, hp::RED);
                        return 1;
                    }
                    cfg.v_Info[std::format("✔ [HelpMake] Executed Task '{}'.", cmd)] = hp::GREEN;
                }

                if (!cfg.dryRun) {
                    std::ofstream(timeFile) << currentSignature;
                }

            } else {
                if (!cfg.quiet)
                    cfg.v_Info[std::format("[HelpMake] Task '{}' is up to date.", task.name)] = hp::YELLOW;
            }
        }
    }

    v_DepFiles.clear();
    auto comp = hm::makeCompiler(c.compiler);
    if (!comp) {
        hp::printlnCl(std::format("Error: Unknown compiler '{}'.", c.compiler), hp::RED);
        return 1;
    }

    const std::string compilerDir = "build/HelpMake/" + std::filesystem::path(comp->name()).filename().string();

    baseName = std::filesystem::path(c.output).stem().string();
    std::string cacheId = name.empty() ? "root" : name;

    r_logDir = compilerDir + "/logs/raw";
    logDir = compilerDir + "/logs";
    r_logPath = r_logDir + "/" + baseName + ".txt";
    logPath = logDir + "/" + baseName + ".txt";

    bool isClang = comp->isClang();
    bool showOutput = c.verbose || c.debug || c.dryRun;
    bool isConfig = !name.empty();

    std::string tag = isConfig ? std::format("[HelpMake] Config '{}':", name) : "[HelpMake]";
    std::string version = normalizeVersion(c.version, c.compiler);
    std::vector<std::string> expandedFiles = expandInputs(c);

    if (c.json) {
        if (c.dryRun)
            hp::printlnCl("[HelpMake] Dry run: would generate compile_commands.json", hp::CYAN);
        else
            Parser::generateCompileCommands(c);
    }

    if (!c.v_Subsets.empty()) {
        std::string originalDir = std::filesystem::current_path().string();

        for (const auto &sub : c.v_Subsets) {
            if (!c.quiet) {
                std::string label = sub.target.empty() ? sub.path : std::format("{} -> {}", sub.path, sub.target);
                hp::printlnCl(std::format("\n{} Entering subset: {}", tag, label), hp::CYAN);
            }

            bool isTest = (sub.target == "$Test");
            std::string cmd = isTest ? "hm --test" : "hm -b";

            if (c.verbose)
                cmd += " --verbose";
            if (c.debug && !isTest)
                cmd += " --debug";
            if (c.quiet)
                cmd += " --quiet";
            if (c.frozen)
                cmd += " --frozen";

            if (!sub.target.empty() && !isTest) {
                cmd += " --config " + sub.target;
            }

            if (std::filesystem::is_directory(sub.path)) {
                std::filesystem::current_path(sub.path);
            } else {
                std::filesystem::path p(sub.path);
                if (p.has_parent_path()) {
                    std::filesystem::current_path(p.parent_path());
                    cmd += " -f=" + p.filename().string();
                } else {
                    cmd += " -f=" + p.string();
                }
            }

            auto result = hm::Process::run(cmd);
            std::filesystem::current_path(originalDir);

            if (result.exitCode != 0) {
                hp::printlnCl(std::format("{} Error: Subset '{}' failed.", tag, sub.path), hp::RED);
                if (!result.output.empty())
                    hp::printlnCl(result.output, hp::RED);

                return 1;
            }

            if ((showOutput || isTest) && !result.output.empty()) {
                std::cout << result.output;
                if (result.output.back() != '\n')
                    std::cout << '\n';
            }
        }
    }

    if (!c.Precmd.empty()) {
        if (showOutput)
            hp::printlnCl(std::format("{} {} pre-build command: {}", tag, c.dryRun ? "Would run" : "Running", c.Precmd), hp::CYAN);

        if (!c.dryRun) {
            auto pre = hm::Process::run(c.Precmd);

            if (!pre.output.empty()) {
                std::cout << '\n'
                          << pre.output;
                if (pre.output.back() != '\n')
                    std::cout << '\n';
            }

            if (pre.exitCode == -1) {
                hp::printlnCl("Error: Could not launch pre-build command.", hp::RED);
                return 1;
            }
            if (pre.exitCode != 0) {
                hp::printlnCl(std::format("Error: Pre-build command failed (exit code {}).", pre.exitCode), hp::RED);
                return 1;
            }
            if (showOutput)
                hp::printlnCl("\nPre-build command executed successfully.", hp::GREEN);
        }
    }

    if (expandedFiles.empty() && c.v_Modules.empty() && (!c.v_Subsets.empty() || !c.v_Depends.empty())) {
        if (!c.Postcmd.empty() && !c.dryRun) {
            auto post = hm::Process::run(c.Postcmd);
            if (!post.output.empty()) {
                std::cout << '\n'
                          << post.output;
                if (post.output.back() != '\n')
                    std::cout << '\n';
            }
            if (post.exitCode != 0 && !c.quiet)
                hp::printlnCl(std::format("Warning: Post-build command failed (exit code {}).", post.exitCode), hp::YELLOW);
        }

        double elapsed = hp::stopTimer(t0);
        if (!c.quiet && showOutput) {
            std::cout << '\n'
                      << hp::getColorCode(hp::GREEN) << "  └─ "
                      << hp::getColorCode(hp::GREEN) << "Successful "
                      << hp::getColorCode(hp::BRIGHT_BLACK) << "in "
                      << hp::getColorCode(hp::BRIGHT_WHITE) << std::format("{:.2f}s", elapsed)
                      << hp::getColorCode(hp::RESET) << '\n';
        }

        print_info(c, cfg.v_Info);
        addTime(cfg.v_Times, "Execute", t0);
        return 0;
    }

    if (c.verbose && !c.debug) {
        print_section("Build", hp::CYAN);

        std::string kindLabel = c.kind.empty() ? "executable" : c.kind;
        print_branch_line(false, hp::BRIGHT_BLACK, "Compiler:  ", hp::WHITE, c.compiler);
        print_branch_line(false, hp::BRIGHT_BLACK, "Version:   ", hp::WHITE, version);
        print_branch_line(false, hp::BRIGHT_BLACK, "Target:    ", hp::WHITE, kindLabel);
        print_branch_line(false, hp::BRIGHT_BLACK, "Output:    ", hp::WHITE, c.output);
        print_branch_line(true, hp::BRIGHT_BLACK, "Files:     ", hp::WHITE, std::to_string(expandedFiles.size() + c.v_Modules.size()));
        std::cout << '\n';
    }

    if (!c.dryRun) {
        std::filesystem::create_directories(r_logDir);
        std::filesystem::create_directories(logDir);
    }

    std::string CommandFlags;

    if (!version.empty())
        CommandFlags = version;

    if (!c.v_PkgConfig.empty()) {
        if (hm::Process::exists("pkg-config")) {
            for (const auto &pkg : c.v_PkgConfig) {
                auto res = hm::Process::run("pkg-config --cflags --libs " + pkg);
                if (res.exitCode == 0) {
                    if (!CommandFlags.empty())
                        CommandFlags += " ";
                    CommandFlags += trim(res.output);
                } else {
                    cfg.v_Info[std::format("{} Warning: pkg-config failed for '{}'.", tag, pkg)] = hp::YELLOW;
                }
            }
        } else {
            cfg.v_Info[std::format("{} Warning: 'pkg-config' not found. Skipping PkgConfig block.", tag)] = hp::YELLOW;
        }
    }

    if (!c.sanitize.empty()) {
        for (const auto &f : comp->sanitizeFlags(c.sanitize)) {
            if (!CommandFlags.empty())
                CommandFlags += " ";
            CommandFlags += f;
        }
        if (c.run && !c.quiet)
            cfg.v_Info[std::format("{} Warning: Sanitizers enabled: '{}' ", tag, c.sanitize)] = hp::CYAN;
    }

    if (c.msConformance) {
        for (const auto &f : comp->conformanceArgs()) {
            if (!CommandFlags.empty())
                CommandFlags += " ";
            CommandFlags += f;
        }
    }

    if (!c.target.empty()) {
        auto targetFlags = comp->targetArgs(c.target);
        if (targetFlags.empty()) {
            if (comp->isGcc()) {
                cfg.v_Info[std::format("{} Warning: GCC does not support '--target'. Please use a cross-compiler binary (e.g., 'Compiler: aarch64-linux-gnu-g++') instead.", tag)] = hp::YELLOW;
            } else if (comp->isMSVC()) {
                cfg.v_Info[std::format("{} Warning: MSVC does not support '--target'. Please use the appropriate Developer Command Prompt (e.g., vcvarsall.bat amd64_arm64).", tag)] = hp::YELLOW;
            }
        } else {
            for (const auto &f : targetFlags) {
                if (!CommandFlags.empty())
                    CommandFlags += " ";
                CommandFlags += f;
            }
        }
    }

    if (!c.linker.empty()) {
        for (const auto &f : comp->linkerArgs(c.linker)) {
            if (!CommandFlags.empty())
                CommandFlags += " ";
            CommandFlags += f;
        }
    }

    if (!c.v_Modules.empty() && comp->name() == "gxx" &&
        std::find(c.v_Modules.begin(), c.v_Modules.end(), "-fmodules") == std::ranges::end(c.v_Modules)) {
        if (!CommandFlags.empty())
            CommandFlags += ' ';
        CommandFlags += "-fmodules";
    }

    if (!c.flags.empty()) {
        if (!CommandFlags.empty())
            CommandFlags += ' ';
        CommandFlags += c.flags;
    }

    {
        const std::filesystem::path marker = compilerDir + "/." + cacheId + ".buildid";
        std::string current = comp->binary();
        for (auto &s : comp->subcommand())
            current += " " + s;
        if (!CommandFlags.empty())
            current += " " + CommandFlags;
        current += " kind:" + c.kind;

        std::string previous;
        if (std::ifstream in(marker); in)
            std::getline(in, previous);

        if (!c.dryRun && previous != current) {
            if (!c.quiet && !previous.empty()) {
                std::size_t width = static_cast<std::size_t>(hp::platform::console_width());
                std::string separator(width, '-');
                hp::printlnCl(std::format("\n{}\n[HelpMake] Build flags changed, invalidating objects.", separator), hp::YELLOW);
                hp::printlnCl(std::format("[HelpMake] Previous:\n '{}'", previous), hp::YELLOW);
                hp::printlnCl(std::format("\n[HelpMake] Current:\n '{}'", current), hp::YELLOW);
                hp::printlnCl(separator + "\n", hp::YELLOW);
            }
            std::error_code ec;
            std::filesystem::remove_all(compilerDir + "/obj/" + cacheId, ec);
            std::filesystem::remove_all("build/HelpMake/headers/" + comp->name(), ec);
            std::filesystem::create_directories(compilerDir);
            std::ofstream(marker) << current;
        }
    }

    std::string compileFlags, linkFlags;

    for (const auto &tok : splitArgs(CommandFlags)) {
        bool isLinker = tok.rfind("-l", 0) == 0 || tok.rfind("/l", 0) == 0 ||
                        tok.rfind("-L", 0) == 0 || tok.rfind("-Wl,", 0) == 0 ||
                        tok.rfind("-fuse-ld=", 0) == 0 ||
                        tok.ends_with(".a") || tok.ends_with(".lib") ||
                        tok.ends_with(".so") || tok.ends_with(".dylib") ||
                        tok.ends_with(".o") || tok.ends_with(".obj");
        if (isLinker) {
            if (!linkFlags.empty())
                linkFlags += " ";
            linkFlags += tok;
        } else {
            if (!compileFlags.empty())
                compileFlags += " ";
            compileFlags += tok;
        }
    }

    if (isConfig && !c.quiet) {
        hp::printlnCl(std::format("\n{} config: {}", c.dryRun ? "Would build" : "Building", name), hp::CYAN);
        if (showOutput) {
            std::string displayCommand = std::format("{} {} {} -o {}", comp->binary(), CommandFlags, c.inputFile, c.output);
            std::cout << std::format("Config '{}': Command: {}\n", name, displayCommand);
        }
    }

    int exitCode = 0;
    auto timer = hp::startTimer();

    std::string pchBinaryPath;

    if (!c.pch.empty()) {
        std::string pchHeader = c.pch;
        std::string pchBinary = "build/HelpMake/headers/" + comp->name() + "/" + (isConfig ? name + "/" : std::string{}) +
                                std::filesystem::path(pchHeader).filename().string() + comp->pchExtension();
        std::string pchDir = "build/HelpMake/headers/" + comp->name();
        if (!c.dryRun)
            std::filesystem::create_directories(pchDir);
        if (PchneedsRebuild(pchHeader, pchBinary, c.rebuild)) {
            if (!c.dryRun)
                std::filesystem::create_directories(std::filesystem::path(pchBinary).parent_path());

            std::vector<std::string> args = comp->pchCreateArgs(pchHeader, pchBinary);
            std::vector<std::string> full = {comp->binary()};
            for (auto &s : comp->subcommand())
                full.push_back(s);

            for (const auto &f : splitArgs(compileFlags))
                full.push_back(f);

            for (const auto &a : args)
                full.push_back(a);

            if (comp->pchNeedsSourceFile()) {
                std::string pchSrc = pchDir + "/pch.cpp";
                std::string pchObj = pchDir + "/pch.obj";
                if (!c.dryRun)
                    std::ofstream(pchSrc) << comp->pchSourceFileContent(pchHeader);
                full.push_back(pchSrc);
                full.push_back("/Fo:" + pchObj);
            }

            if (showOutput)
                hp::printlnCl(
                    std::format("{} PCH Command: {}", tag, hm::Process::join(full)), hp::YELLOW);

            if (c.dryRun) {
                pchBinaryPath = pchBinary;
            } else {
                auto result = hm::Process::run(hm::Process::join(full));

                if (result.exitCode != 0) {
                    hp::printlnCl(
                        std::format("{} PCH creation failed (exit code {}).", tag, result.exitCode),
                        hp::RED);
                    hp::printlnCl(result.output, hp::RED);
                    return 1;
                }
                pchBinaryPath = pchBinary;
            }
        } else {
            pchBinaryPath = pchBinary;
        }
    }

    if (!pchBinaryPath.empty() && !isClang) {
        std::string pchIncludeDir = std::filesystem::path(pchBinaryPath).parent_path().string();
        compileFlags = comp->includeFlag(pchIncludeDir) + " " + compileFlags;
    }

    if (c.seperate && comp->supportsSeparate()) {

        if (!c.dryRun)
            std::filesystem::create_directories(compilerDir + "/obj");
        if (isClang && !c.dryRun)
            std::filesystem::create_directories(compilerDir + "/modules");

        std::map<std::string, std::string> clangModules;
        if (isClang) {
            for (const auto &m : c.v_Modules) {
                if (!std::filesystem::exists(m))
                    continue;
                std::string moduleName = extractModule(m);
                if (moduleName.empty()) {
                    hp::printlnCl(std::format("{} Error: File '{}' is not a module", tag, m), hp::RED);
                    return 1;
                }
                std::string moduleBase = std::filesystem::path(m).stem().string();
                clangModules[moduleName] = compilerDir + "/modules/" + moduleBase + ".pcm";
            }
        }

        std::map<std::string, std::string> msvcModules;
        if (comp->isMSVC()) {
            for (const auto &m : c.v_Modules) {
                if (!std::filesystem::exists(m))
                    continue;
                std::string moduleName = extractModule(m);
                if (moduleName.empty()) {
                    hp::printlnCl(std::format("{} Error: File '{}' is not a module", tag, m), hp::RED);
                    return 1;
                }
                std::string moduleBase = std::filesystem::path(m).stem().string();
                msvcModules[moduleName] = compilerDir + "/modules/" + moduleBase + ".ifc";
            }
        }

        std::vector<std::string> moduleFiles;
        std::vector<std::string> regularFiles;

        for (const auto &file : expandedFiles) {
            if (isModule(file) || isDeclaredModule(file, c.v_Modules))
                moduleFiles.push_back(file);
            else
                regularFiles.push_back(file);
        }

        if (!moduleFiles.empty()) {
            std::map<std::string, ModuleScanResult> scanResults;
            std::map<std::string, std::string> moduleToSource;

            if (!c.dryRun)
                std::filesystem::create_directories(compilerDir + "/scan");

            std::size_t scanFailures = 0;
            for (const auto &file : moduleFiles) {
                std::string jsonPath = compilerDir + "/scan/" + std::filesystem::path(file).stem().string() + ".json";

                std::vector<std::string> scanArgs = {comp->binary()};
                for (auto &s : comp->subcommand())
                    scanArgs.push_back(s);
                auto dependencyArgs = comp->scanDepsArgs(version, file, jsonPath);
                for (auto &a : dependencyArgs)
                    scanArgs.push_back(a);

                if (dependencyArgs.empty() || c.dryRun) {
                    auto scan = scanModuleSource(file);
                    scanResults[file] = scan;
                    if (!scan.providesModule.empty())
                        moduleToSource[scan.providesModule] = file;
                    if (c.debug && dependencyArgs.empty()) {
                        cfg.v_Info[std::format("[Debug] Using source-level module scan for '{}'.", file)] = hp::BRIGHT_BLACK;
                    }
                    continue;
                }

                if (!c.dryRun) {
                    auto res = hm::Process::run(hm::Process::join(scanArgs));
                    if (res.exitCode == 0) {
                        auto scan = parseP1689Json(jsonPath, file);
                        scanResults[file] = scan;
                        if (!scan.providesModule.empty())
                            moduleToSource[scan.providesModule] = file;
                    } else {
                        scanFailures++;
                        auto scan = scanModuleSource(file);
                        scanResults[file] = scan;
                        if (!scan.providesModule.empty())
                            moduleToSource[scan.providesModule] = file;
                        if (c.debug) {
                            cfg.v_Info[std::format("[Debug] Scan failed for '{}': {}; using source-level scan.", file, trim(res.output))] = hp::BRIGHT_BLACK;
                        }
                    }
                }
            }

            std::map<std::string, std::vector<std::string>> adj;
            std::map<std::string, int> inDegree;

            for (const auto &file : moduleFiles) {
                inDegree[file] = 0;
            }

            for (const auto &[file, result] : scanResults) {
                for (const auto &req : result.requiresModules) {
                    auto it = moduleToSource.find(req);

                    if (it != moduleToSource.end()) {
                        std::string providerFile = it->second;
                        adj[providerFile].push_back(file);
                        inDegree[file]++;
                    }
                }
            }

            std::vector<std::string> sortedModules;
            std::vector<std::string> queue;
            for (const auto &[file, degree] : inDegree) {
                if (degree == 0)
                    queue.push_back(file);
            }

            while (!queue.empty()) {
                std::string current = queue.front();
                queue.erase(queue.begin());
                sortedModules.push_back(current);

                for (const auto &dependent : adj[current]) {
                    inDegree[dependent]--;
                    if (inDegree[dependent] == 0) {
                        queue.push_back(dependent);
                    }
                }
            }

            if (sortedModules.size() != moduleFiles.size()) {
                hp::printlnCl(std::format("{} Error: Circular module dependency detected!", tag), hp::RED);
                for (const auto &file : moduleFiles) {
                    if (std::find(sortedModules.begin(), sortedModules.end(), file) == sortedModules.end()) {
                        hp::printlnCl(std::format("  ├─ Unresolved: {}", file), hp::RED);
                    }
                }
                return 1;
            }

            if (scanFailures > 0 && !c.quiet) {
                cfg.v_Info[std::format("{} Warning: Compiler dependency scanning failed for {} module file(s); source-level scanning was used.", tag, scanFailures)] = hp::YELLOW;
            }

            moduleFiles = sortedModules;
            expandedFiles = moduleFiles;
            expandedFiles.insert(expandedFiles.end(), regularFiles.begin(), regularFiles.end());
        }

        if (c.debug && c.rebuild)
            hp::printlnCl(std::format("{} Rebuilding forced, ignoring timestamps.", tag), hp::YELLOW);

        std::vector<std::string> objects;
        std::vector<std::string> upToDate;
        std::vector<Job> jobs;
        std::vector<std::pair<std::string, std::string>> fileScanDebug;

        for (const auto &file : expandedFiles) {
            std::filesystem::path srcPath(file);
            std::filesystem::path relPath = srcPath.is_absolute() ? srcPath.filename() : srcPath;
            std::string objPath = compilerDir + "/obj/" + cacheId + "/" + relPath.generic_string() + comp->objectExt();
            if (!c.dryRun)
                std::filesystem::create_directories(std::filesystem::path(objPath).parent_path());

            std::vector<std::string> args;
            if (c.ccache) {
                if (hm::Process::exists("ccache")) {
                    args.push_back("ccache");
                } else {
                    cfg.v_Info[std::format("{} Warning: 'ccache' not found. Compiling without cache.", tag)] = hp::YELLOW;
                }
            }
            args.push_back(comp->binary());

            for (auto &s : comp->subcommand())
                args.push_back(s);

            const std::size_t responseArgStart = args.size();

            for (const auto &tok : splitArgs(compileFlags))
                args.push_back(tok);

            bool isModFile = isModule(file) || isDeclaredModule(file, c.v_Modules);
            std::string thisModuleName;
            if (isModFile)
                thisModuleName = extractModule(file);
            if (isModFile) {
                if (isClang) {
                    args.push_back("-xc++-module");
                    std::string moduleBase = std::filesystem::path(file).stem().string();
                    std::string pcmPath = compilerDir + "/modules/" + moduleBase + ".pcm";
                    args.push_back("-fmodule-output=" + pcmPath);
                }

                if (comp->isMSVC()) {
                    args.push_back("/interface");
                    args.push_back("/TP");

                    std::string moduleBase = std::filesystem::path(file).stem().string();
                    std::string ifcPath = compilerDir + "/modules/" + moduleBase + ".ifc";

                    if (ifcPath.find(' ') != std::string::npos) {
                        hp::printlnCl(std::format("{} Error: MSVC module paths cannot contain spaces ('{}'). "
                                                  "Move the project to a path without spaces, or use a different compiler.",
                                                  tag, ifcPath),
                                      hp::RED);
                        return 1;
                    }

                    std::filesystem::create_directories(compilerDir + "/modules");
                    args.push_back("/ifcOutput" + ifcPath);
                }
            }

            for (auto &a : comp->compileArgs(file))
                args.push_back(a);

            for (auto &a : comp->compileFlagsForKind(c.kind))
                args.push_back(a);

            for (auto &a : comp->objectOutputArgs(objPath))
                args.push_back(a);

            for (auto &a : comp->depArgs())
                args.push_back(a);

            if (!pchBinaryPath.empty()) {
                for (auto &a : comp->pchUseArgs(c.pch, pchBinaryPath))
                    args.push_back(a);
            }

            if (isClang && !clangModules.empty()) {
                for (const auto &[modName, modPath] : clangModules) {
                    if (modName == thisModuleName)
                        continue;
                    args.push_back("-fmodule-file=" + modName + "=" + modPath);
                }
            }

            if (comp->isMSVC() && !msvcModules.empty()) {
                for (const auto &[modName, modPath] : msvcModules) {
                    if (modName == thisModuleName)
                        continue;

                    if (modPath.find(' ') != std::string::npos) {
                        hp::printlnCl(std::format("{} Error: MSVC module reference path cannot contain spaces ('{}').", tag, modPath), hp::RED);
                        return 1;
                    }

                    args.push_back("/reference");
                    args.push_back(modName + "=" + modPath);
                }
            }
            std::string objCmd = hm::Process::join(args);

            auto rebuildReason = needsRebuild(file, objPath, c.rebuild);
            bool needsBuild = rebuildReason.has_value();
            if (!needsBuild && isModFile) {
                std::string moduleBase = std::filesystem::path(file).stem().string();
                if (isClang) {
                    std::string pcmPath = compilerDir + "/modules/" + moduleBase + ".pcm";
                    if (!std::filesystem::exists(pcmPath))
                        needsBuild = true;
                } else if (comp->isMSVC()) {
                    std::string ifcPath = compilerDir + "/modules/" + moduleBase + ".ifc";
                    if (!std::filesystem::exists(ifcPath))
                        needsBuild = true;
                }
            }

            if (c.debug) {
                fileScanDebug.push_back({file, rebuildReason.value_or("up to date")});
            }

            if (!needsBuild) {
                if (!c.quiet && c.verbose)
                    upToDate.push_back(file);
                objects.push_back(objPath);
                continue;
            }

            if (c.debug) {
                std::cout << '\n'
                          << hp::getColorCode(hp::YELLOW) << "[Debug] "
                          << hp::getColorCode(hp::BRIGHT_BLACK) << "Object Command:"
                          << hp::getColorCode(hp::RESET) << '\n'
                          << hp::getColorCode(hp::BRIGHT_BLACK) << objCmd
                          << hp::getColorCode(hp::RESET) << '\n';
            }

            std::string safeStem = relPath.generic_string();
            std::replace(safeStem.begin(), safeStem.end(), '/', '_');
            std::replace(safeStem.begin(), safeStem.end(), '\\', '_');
            std::string perFileLog = std::format("{}/{}_{}.raw", r_logDir, baseName, safeStem);
            std::filesystem::path responseFilePath(objPath);
            responseFilePath.replace_extension(".rsp");
            jobs.push_back({file, perFileLog, responseFilePath.string(), responseArgStart, args});
            objects.push_back(objPath);
        }

        if (exitCode == 0) {
            if (c.debug && !fileScanDebug.empty()) {
                std::size_t maxLen = 0;
                for (const auto &[f, _] : fileScanDebug)
                    maxLen = (std::max)(maxLen, f.size());

                hp::printlnCl(std::format("\n[Debug] {} files to check:", fileScanDebug.size()), hp::YELLOW);
                for (std::size_t i = 0; i < fileScanDebug.size(); ++i) {
                    bool isLast = (i == fileScanDebug.size() - 1);
                    const auto &[file, reason] = fileScanDebug[i];
                    std::string padded = std::string(maxLen - file.size(), ' ');
                    print_branch(std::format("{} {} {} {}    {}", hp::getColorCode(hp::YELLOW), file, hp::getColorCode(hp::BRIGHT_BLACK), padded, reason), isLast, hp::BRIGHT_BLACK);
                }
                std::cout << '\n';
            }

            if (!c.quiet && c.verbose && !upToDate.empty()) {
                std::cout << '\n'
                          << hp::getColorCode(hp::YELLOW) << "[HelpMake] "
                          << hp::getColorCode(hp::WHITE) << "Up to date"
                          << hp::getColorCode(hp::BRIGHT_BLACK) << "  (" << upToDate.size() << " files)"
                          << hp::getColorCode(hp::RESET) << '\n';

                for (std::size_t i = 0; i < upToDate.size(); ++i) {
                    bool isLast = (i == upToDate.size() - 1);
                    print_branch_line(isLast, hp::WHITE, upToDate[i]);
                }
                std::cout << '\n';
            }

            std::vector<Job> moduleJobs, regularJobs;
            for (auto &j : jobs) {
                if (isModule(j.file) || isDeclaredModule(j.file, c.v_Modules))
                    moduleJobs.push_back(j);
                else
                    regularJobs.push_back(j);
            }

            int rc = 0;
            if (!c.dryRun) {
                for (auto &j : moduleJobs) {
                    std::vector<Job> single = {j};
                    if (runJobs(single, 1) != 0) {
                        rc = 1;
                        break;
                    }
                }

                if (rc == 0 && !regularJobs.empty())
                    rc = runJobs(regularJobs, static_cast<std::size_t>(c.jobs));
            }

            if (rc != 0)
                exitCode = rc;
        }

        std::vector<std::string> linkObjects;
        if (!pchBinaryPath.empty() && comp->pchNeedsSourceFile()) {
            std::string pchObj = std::filesystem::path(pchBinaryPath).parent_path().string() + "/pch.obj";
            if (std::filesystem::exists(pchObj)) {
                linkObjects.push_back(pchObj);
            }
        }

        if (exitCode == 0) {
            if (expandedFiles.empty() && c.v_Modules.empty()) {
                hp::printlnCl(std::format("\n{} Error: No Input Files found.", tag), hp::RED);
                return 1;
            }
            std::vector<std::string> args;
            std::string binary;
            auto outputParent = std::filesystem::path(c.output).parent_path();
            if (!c.dryRun && !outputParent.empty())
                std::filesystem::create_directories(outputParent);

            if (c.kind == "static") {
                if (!c.dryRun)
                    std::filesystem::remove(c.output);

                binary = comp->archiveBinary();
                args.push_back("rcs");
                args.push_back(c.output);
                for (const auto &obj : objects)
                    args.push_back(obj);
            } else {
                binary = comp->binary();

                for (auto &s : comp->subcommand()) {
                    binary += " ";
                    binary += s;
                }

                for (const auto &tok : splitArgs(compileFlags))
                    args.push_back(tok);

                for (const auto &obj : objects)
                    args.push_back(obj);

                for (auto &a : comp->linkFlagsForKind(c.kind)) {
                    args.push_back(a);
                }

                if (!comp->isMSVC() && !linkFlags.empty()) {
                    std::vector<std::string> groupFlags;
                    for (const auto &tok : splitArgs(linkFlags)) {
                        if (tok.rfind("-fuse-ld=", 0) == 0) {
                            args.push_back(tok);
                        } else {
                            groupFlags.push_back(tok);
                        }
                    }
                    if (!groupFlags.empty()) {
                        args.push_back("-Wl,--start-group");
                        for (const auto &g : groupFlags)
                            args.push_back(g);
                        args.push_back("-Wl,--end-group");
                    }
                } else {
                    for (const auto &ltok : splitArgs(linkFlags))
                        args.push_back(ltok);
                }

                for (auto &a : comp->executableOutputArgs(c.output))
                    args.push_back(a);

                for (const auto &obj : linkObjects)
                    args.push_back(obj);
            }

            std::string linkCmd = binary + " " + hm::Process::join(args);

            if (linkCmd.size() > 8000) {
                std::string rspPath = std::format("{}/{}.rsp", compilerDir, baseName);
                std::string rspArg;
                if (!c.dryRun)
                    rspArg = hm::Process::writeResponseFile(args, rspPath);
                if (!rspArg.empty()) {
                    linkCmd = binary + " " + rspArg;
                    if (showOutput)
                        hp::printlnCl(std::format("\n{} Link command too long ({} chars); using response file: {}", tag, hm::Process::join(args).size(), rspPath), hp::YELLOW);
                }
            }

            if (!c.quiet && c.verbose && !c.debug) {
                std::cout << '\n'
                          << hp::getColorCode(hp::YELLOW) << "[HelpMake] "
                          << hp::getColorCode(hp::CYAN) << "Linking: "
                          << hp::getColorCode(hp::BRIGHT_BLACK) << c.output
                          << hp::getColorCode(hp::RESET) << '\n';
            }

            if (c.debug)
                hp::printlnCl(std::format("\n{} Link Command: {}\n", tag, linkCmd), hp::YELLOW);

            if (!c.dryRun) {
                auto linkResult = hm::Process::run(linkCmd);
                exitCode = linkResult.exitCode;

                {
                    std::ofstream linkLog(r_logPath);
                    linkLog << linkResult.output;
                }
            }

            if (exitCode == 0 && !c.v_Packages.empty() && !c.dryRun) {
                for (const auto &pkg : c.v_Packages) {
                    if (pkg.files.empty() || pkg.output.empty())
                        continue;

                    std::filesystem::path outPath = pkg.output;
                    if (!outPath.parent_path().empty())
                        std::filesystem::create_directories(outPath.parent_path());

                    std::string fileList;
#ifdef _WIN32
                    for (size_t i = 0; i < pkg.files.size(); ++i) {
                        fileList += "\"" + pkg.files[i] + "\"";
                        if (i < pkg.files.size() - 1)
                            fileList += ",";
                    }
#else
                    for (const auto &f : pkg.files)
                        fileList += "\"" + f + "\" ";
#endif

                    std::string cmd;
                    if (pkg.output.ends_with(".zip")) {
#ifdef _WIN32
                        cmd = std::format("powershell -NoProfile -Command \"Compress-Archive -Path {} -DestinationPath '{}' -Force\"", fileList, pkg.output);
#else
                        cmd = std::format("zip -r '{}' {}", pkg.output, fileList);
#endif
                    } else if (pkg.output.ends_with(".tar.gz") || pkg.output.ends_with(".tgz")) {
                        cmd = std::format("tar -czf '{}' {}", pkg.output, fileList);
                    } else {
                        cfg.v_Info[std::format("{} Error: Unknown package format '{}' (use .zip or .tar.gz).", tag, pkg.output)] = hp::RED;
                        exitCode = 1;
                        continue;
                    }

                    if (showOutput)
                        hp::printlnCl(std::format("{} Packaging: {}", tag, pkg.output), hp::CYAN);

                    auto res = hm::Process::run(cmd);
                    if (res.exitCode != 0) {
                        cfg.v_Info[std::format("{} Error: Packaging failed for '{}'.", tag, pkg.output)] = hp::RED;
                        hp::printlnCl(res.output, hp::RED);
                        exitCode = 1;
                    } else {
                        cfg.v_Info[std::format("{} Successfully packaged: {}", tag, pkg.output)] = hp::GREEN;
                    }
                }
            }

            if (exitCode == 0 && c.strip && !c.dryRun) {
                if (comp->isMSVC()) {
                    cfg.v_Info[std::format("{} Warning: 'strip' is not supported on MSVC.", tag)] = hp::YELLOW;
                } else if (!hm::Process::exists("strip")) {
                    cfg.v_Info[std::format("{} Warning: 'strip' has not been found. Install it and add it to PATH.", tag)] = hp::YELLOW;
                } else {
                    if (showOutput) {
                        std::cout << hp::getColorCode(hp::YELLOW) << "[HelpMake] "
                                  << hp::getColorCode(hp::CYAN) << "Stripping: "
                                  << hp::getColorCode(hp::BRIGHT_BLACK) << c.output
                                  << hp::getColorCode(hp::RESET) << '\n';
                    }
                    hm::Process::run("strip \"" + c.output + "\"");
                }
            }

            if (c.dryRun && c.run)
                hp::printlnCl(std::format("{} Would run: {}", tag, c.output), hp::CYAN);

            bool shouldRun = c.run || !c.run_beforeCmd.empty() || !c.run_afterCmd.empty();
            if (shouldRun) {
                std::string runCmd = std::format("\"{}\"", c.output);
                if (!c.run_beforeCmd.empty())
                    runCmd = std::format("{} {}", c.run_beforeCmd, runCmd);
                if (!c.run_afterCmd.empty())
                    runCmd = std::format("{} {}", runCmd, c.run_afterCmd);

                if (showOutput)
                    hp::printlnCl(std::format("{} Running: {}", tag, runCmd), hp::CYAN);

                exitCode = std::system(runCmd.c_str());

                if (exitCode != 0)
                    hp::printlnCl(std::format("{} Exit code: {}", tag, exitCode), hp::YELLOW);
            }
        }
    } else {
        if (c.kind == "static") {
            hp::printlnCl("Error: 'Kind: static' requires separate compilation. Remove --no-sep.", hp::RED);
            return 1;
        }

        std::vector<std::string> args;
        args.push_back(comp->binary());

        for (auto &s : comp->subcommand())
            args.push_back(s);

        if (comp->isZig()) {
            args.push_back("build-exe");
        }

        for (const auto &tok : splitArgs(compileFlags))
            args.push_back(tok);

        for (const auto &tok : splitArgs(linkFlags))
            args.push_back(tok);

        std::vector<std::string> inputs = splitArgs(c.inputFile);
        inputs = expandInputs(c);
        for (auto &a : comp->directBuildArgs(inputs, c.output))
            args.push_back(a);

        std::string command = hm::Process::join(args);

        if (command.size() > 8000) {
            std::string rspPath = std::format("{}/{}.rsp", compilerDir, baseName);
            std::string rspArg;
            if (!c.dryRun)
                rspArg = hm::Process::writeResponseFile(args, rspPath);
            if (!rspArg.empty()) {
                command = comp->binary();
                for (auto &s : comp->subcommand()) {
                    command += " ";
                    command += s;
                }
                command += " " + rspArg;
                if (showOutput)
                    hp::printlnCl(std::format("\n{} Command too long; using response file: {}", tag, rspPath), hp::YELLOW);
            }
        }

        if (showOutput)
            hp::printlnCl(std::format("\n{} Real Command: {}", tag, command), hp::YELLOW);

        if (!c.dryRun) {
            auto buildResult = hm::Process::run(command);
            exitCode = buildResult.exitCode;

            {
                std::ofstream buildLog(r_logPath);
                buildLog << buildResult.output;
            }
        }

        if (c.dryRun && c.run)
            hp::printlnCl(std::format("[HelpMake] Would run: {}", c.output), hp::CYAN);

        bool shouldRun = c.run || !c.run_beforeCmd.empty() || !c.run_afterCmd.empty();
        if (shouldRun) {
            std::string runCmd = std::format("\"{}\"", c.output);
            if (!c.run_beforeCmd.empty())
                runCmd = std::format("{} {}", c.run_beforeCmd, runCmd);
            if (!c.run_afterCmd.empty())
                runCmd = std::format("{} {}", runCmd, c.run_afterCmd);

            if (showOutput)
                hp::printlnCl(std::format("{} Running: {}", tag, runCmd), hp::CYAN);

            auto runResult = hm::Process::run(runCmd);
            exitCode = runResult.exitCode;

            if (!runResult.output.empty()) {
                std::cout << runResult.output;
                if (runResult.output.back() != '\n' && c.verbose)
                    std::cout << '\n';
            }

            if (exitCode != 0)
                hp::printlnCl(std::format("{} Exit code: {}", tag, exitCode), hp::YELLOW);
        }
    }
    double elapsed = hp::stopTimer(timer);

    if (c.dryRun) {
        auto info = c.v_Info;
        for (const auto &copy : c.v_Copy)
            info[std::format("{} Would perform copy: {}", tag, copy)] = hp::CYAN;
        if (!c.Postcmd.empty())
            info[std::format("{} Would run post-build command: {}", tag, c.Postcmd)] = hp::CYAN;
        hp::printlnCl(std::format("{} Dry run complete. No build commands were executed.", tag), hp::GREEN);
        if (c.time)
            info[std::format("{} Build Plan Time: {}s\n", tag, elapsed)] = hp::CYAN;

        print_info(c, info);

        return 0;
    }

    std::string result;
    {
        std::ifstream rawFile(r_logPath);
        if (rawFile.is_open())
            result.assign((std::istreambuf_iterator<char>(rawFile)), std::istreambuf_iterator<char>());
    }

    std::regex ansi_pattern("\x1B\\[[0-9;]*[a-zA-Z]");
    std::string cleanLog = std::regex_replace(result, ansi_pattern, "");
    {
        std::ofstream cleanFile(logPath, std::ios::trunc);
        if (cleanFile.is_open())
            cleanFile << cleanLog;
    }

    print_info(c, cfg.v_Info);

    if (exitCode == 0) {
        if (c.notify)
            Parser::Notify(elapsed);

        if (!c.v_Copy.empty()) {
            for (const auto &copy : c.v_Copy) {
                std::size_t arrow = copy.find("->");

                if (arrow == std::string::npos) {
                    hp::printlnCl(std::format("\n{} Warning invalid copy value. Missing '->'", tag), hp::YELLOW);
                    continue;
                }

                std::string src = trim(copy.substr(0, arrow));
                std::string dest = trim(copy.substr(arrow + 2));
                if (dest.empty()) {
                    hp::printlnCl(std::format("\n{} Warning invalid copy value. Missing value after '->'", tag), hp::YELLOW);
                    continue;
                }

                if (src.empty()) {
                    hp::printlnCl(std::format("\n{} Warning invalid copy value. Missing value before '->'", tag), hp::YELLOW);
                    continue;
                }

                try {
                    if (std::size_t pos = src.find("**"); pos != std::string::npos) {
                        std::string path = src.substr(0, pos);
                        while (!path.empty() && (path.back() == '/' || path.back() == '\\'))
                            path.pop_back();
                        if (path.empty())
                            path = ".";

                        std::string ext = std::filesystem::path(src).extension().string();
                        std::error_code ec;

                        for (std::filesystem::recursive_directory_iterator it(path, std::filesystem::directory_options::skip_permission_denied, ec), end;
                             it != end && !ec;
                             it.increment(ec)) {
                            if (!it->is_regular_file(ec) || ec)
                                continue;
                            if (!ext.empty() && it->path().extension() != ext)
                                continue;

                            std::filesystem::path rel = it->path().lexically_relative(path);
                            std::filesystem::path outFile = std::filesystem::path(dest) / rel;
                            std::filesystem::create_directories(outFile.parent_path(), ec);
                            std::filesystem::copy_file(it->path(), outFile, std::filesystem::copy_options::overwrite_existing, ec);
                        }
                    } else if (src.find('*') != std::string::npos) {
                        std::filesystem::path p(src);
                        std::string dir = p.parent_path().string();
                        if (dir.empty())
                            dir = ".";

                        std::string ext = p.extension().string();
                        std::error_code ec;
                        std::filesystem::create_directories(dest, ec);

                        for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
                            if (!entry.is_regular_file(ec) || ec)
                                continue;
                            if (!ext.empty() && entry.path().extension() != ext)
                                continue;

                            std::filesystem::copy_file(entry.path(), std::filesystem::path(dest) / entry.path().filename(), std::filesystem::copy_options::overwrite_existing, ec);
                        }

                    } else if (std::filesystem::is_directory(src)) {
                        std::filesystem::create_directories(dest);
                        std::filesystem::copy(src, dest, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
                    } else if (std::filesystem::exists(src)) {
                        std::filesystem::create_directories(dest);
                        std::filesystem::copy_file(src, std::filesystem::path(dest) / std::filesystem::path(src).filename(),
                                                   std::filesystem::copy_options::overwrite_existing);
                    } else {
                        hp::printlnCl(std::format("{} Error: Copy source '{}' does not exist", tag, src), hp::RED);
                        hp::printlnCl(std::format("{} Build Failed.", tag), hp::RED);
                        return 1;
                    }
                } catch (const std::filesystem::filesystem_error &e) {
                    hp::printlnCl(std::format("{} Copy failed: {}", tag, e.what()), hp::RED);
                    hp::printlnCl(std::format("{} Build Failed.", tag), hp::RED);
                    return 1;
                }
            }
        }

        if (!c.quiet && showOutput) {
            std::cout << '\n'
                      << hp::getColorCode(hp::GREEN) << "  └─ "
                      << hp::getColorCode(hp::GREEN) << "Successful "
                      << hp::getColorCode(hp::BRIGHT_BLACK) << "in "
                      << hp::getColorCode(hp::BRIGHT_WHITE) << std::format("{:.2f}s", elapsed)
                      << hp::getColorCode(hp::BRIGHT_BLACK) << "  →  "
                      << hp::getColorCode(hp::BRIGHT_CYAN) << c.output
                      << hp::getColorCode(hp::RESET) << '\n';
        }

        if (!result.empty() && showOutput)
            std::cout << result << "\n";

        if (!c.Postcmd.empty()) {
            if (showOutput)
                hp::printlnCl(std::format("{} Running post-build command: {}", tag, c.Postcmd), hp::CYAN);

            auto post = hm::Process::run(c.Postcmd);

            if (!post.output.empty()) {
                std::cout << '\n'
                          << post.output;
                if (post.output.back() != '\n')
                    std::cout << '\n';
            }

            if (post.exitCode == -1 && !c.quiet)
                hp::printlnCl("Warning: Could not launch post-build command.", hp::YELLOW);
            else if (post.exitCode != 0 && !c.quiet)
                hp::printlnCl(std::format("Warning: Post-build command failed (exit code {}).", post.exitCode), hp::YELLOW);
            else if (showOutput)
                hp::printlnCl("\nPost-build command executed successfully.", hp::GREEN);
        }
    } else {
        if (c.notify)
            Parser::Notify(elapsed, false);
#ifdef _WIN32
        std::string whichCmd = std::format("where {} 2>nul", c.compiler == "zig" ? "zig" : comp->binary());
        std::string test = hp::command(whichCmd);
        bool missing = test.find("INFO:") != std::string::npos;
#else
        std::string whichCmd = std::format("which {} 2>/dev/null", c.compiler == "zig" ? "zig" : comp->binary());
        bool missing = hm::Process::run(whichCmd).exitCode != 0;
#endif

        if (missing) {
            hp::printlnCl(std::format("Error: {} compiler not found. Please install it and add it to PATH.", c.compiler), hp::RED);
        } else {
            if (!cleanLog.empty())
                std::cout << result << "\n";
            if (isConfig)
                hp::printlnCl(std::format("Config '{}' compilation failed.", name), hp::RED);
            else
                hp::printlnCl("\nCompilation Failed", hp::RED);
            if (!c.quiet)
                hp::printlnCl(std::format("See Logs: {}", logPath), hp::YELLOW);
        }
        return 1;
    }

    addTime(cfg.v_Times, "Execute", t0);
    return 0;
}

Config Parser::inheritConfig(const Config &child) {
    Config local = child;

    if (local.compiler.empty())
        local.compiler = cfg.compiler;
    if (local.version.empty())
        local.version = cfg.version;
    if (local.output.empty())
        local.output = cfg.output;
    if (local.flags.empty())
        local.flags = cfg.flags;
    if (local.inputFile.empty())
        local.inputFile = cfg.inputFile;
    if (local.v_Flags.empty())
        local.v_Flags = cfg.v_Flags;
    if (local.v_inputFiles.empty())
        local.v_inputFiles = cfg.v_inputFiles;

    if (local.includeFiles.empty())
        local.includeFiles = cfg.includeFiles;
    if (!local.includeFiles.empty()) {
        auto comp = hm::makeCompiler(local.compiler.empty() ? cfg.compiler : local.compiler);
        if (comp) {
            for (const auto &inc : local.includeFiles) {
                std::string flag = comp->includeFlag(inc);
                if (local.flags.find(flag) == std::string::npos) {
                    if (!local.flags.empty())
                        local.flags += " ";
                    local.flags += flag;
                }
            }
        }
    }
    if (local.v_Modules.empty())
        local.v_Modules = cfg.v_Modules;
    if (local.v_Precmd.empty())
        local.v_Precmd = cfg.v_Precmd;
    if (local.v_Postcmd.empty())
        local.v_Postcmd = cfg.v_Postcmd;
    if (local.Precmd.empty())
        local.Precmd = cfg.Precmd;
    if (local.Postcmd.empty())
        local.Postcmd = cfg.Postcmd;
    if (local.kind.empty())
        local.kind = cfg.kind;
    if (local.v_Copy.empty())
        local.v_Copy = cfg.v_Copy;
    if (local.v_Depends.empty())
        local.v_Depends = cfg.v_Depends;
    if (local.v_Tasks.empty())
        local.v_Tasks = cfg.v_Tasks;

    local.msConformance = local.msConformance && cfg.msConformance;
    local.verbose = local.verbose || cfg.verbose;
    local.debug = local.debug || cfg.debug;
    local.dryRun = local.dryRun || cfg.dryRun;
    local.quiet = local.quiet || cfg.quiet;
    local.notify = local.notify || cfg.notify;
    local.rebuild = local.rebuild || cfg.rebuild;
    local.json = local.json || cfg.json;
    local.time = local.time || cfg.time;
    local.forceAuto = local.forceAuto || cfg.forceAuto;
    local.run = local.run || cfg.run;
    local.seperate = local.seperate && cfg.seperate;
    local.autoDetect = local.autoDetect && cfg.autoDetect;

    if (!cli.compiler.empty())
        local.compiler = cli.compiler;
    if (!cli.version.empty())
        local.version = cli.version;
    if (!cli.output.empty())
        local.output = cli.output;
    if (!cli.kind.empty())
        local.kind = cli.kind;
    if (!cli.pch.empty())
        local.pch = cli.pch;
    if (!cli.target.empty())
        local.target = cli.target;
    if (!cli.linker.empty())
        local.linker = cli.linker;
    if (cli.jobs > 0)
        local.jobs = cli.jobs;

    return local;
}

int Parser::executeConfigs(const std::vector<std::string> &names) {
    builtConfigs.clear();
    int rc = 0;
    for (const auto &name : names) {
        auto it = configs.find(name);
        if (it == configs.end()) {
            if (cfg.debug)
                hp::printlnCl(std::format("[Debug] Config name is: '{}'", name), hp::YELLOW);
            hp::printlnCl(std::format("Error: Config '{}' was either not found or is invalid.", name), hp::RED);
            hp::printlnCl("Available configs:", hp::YELLOW);
            for (const auto &[n, _] : configs)
                std::cout << std::format("- {}\n", n);
            continue;
        }

        Config local = inheritConfig(it->second);
        std::string tag = std::format("[HelpMake] Config '{}':", name);

        bool allowConfigInputs = local.v_Subsets.empty();
        if (autoDetectConfig(local, tag, allowConfigInputs) != 0) {
            return 1;
        } else if (!local.autoDetect && !local.forceAuto && local.v_Subsets.empty()) {
            bool missing = false;
            if (local.compiler.empty()) {
                hp::printlnCl(std::format("\n{} Error: Compiler not specified (auto-detection disabled).", tag), hp::RED);
                missing = true;
            }
            if (local.v_inputFiles.empty()) {
                hp::printlnCl(std::format("{} Error: InputFiles not specified (auto-detection disabled).", tag), hp::RED);
                missing = true;
            }
            if (local.output.empty()) {
                hp::printlnCl(std::format("{} Error: Output not specified (auto-detection disabled).", tag), hp::RED);
                missing = true;
            }
            if (missing) {
                rc = 1;
                continue;
            }
        }

        if (resolveDependencies(local, tag) != 0) {
            rc = 1;
            continue;
        }

        if (executeConfig(local, name) != 0)
            rc = 1;
    }
    return rc;
}

void Parser::Notify(const double &time, bool success) {
    std::string timeStr;
    if (success) {
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(2) << time;
        timeStr = " - " + ss.str() + "s";
    }

    std::string status = success ? "successful" : "failed";
    std::string notifyCmd;

#ifdef _WIN32
    notifyCmd = "powershell -NoProfile -Command \""
                "[void][System.Reflection.Assembly]::LoadWithPartialName('System.Windows.Forms'); "
                "$n = New-Object System.Windows.Forms.NotifyIcon; "
                "$n.BalloonTipTitle = 'HelpMake'; "
                "$n.BalloonTipText = 'Build " +
                status + timeStr + "'; "
                                   "$n.Icon = [System.Drawing.SystemIcons]::Information; "
                                   "$n.Visible = $true; "
                                   "$n.ShowBalloonTip(5000)\"";
#else
    notifyCmd = "notify-send 'HelpMake' 'Build " + status + timeStr + "'";
#endif

    hm::Process::run(notifyCmd);
}