#include "hm/cli/cli.hpp"
#include "hm/generator/generator.hpp"
#include "hm/parser/parser.hpp"
#include "hm/process/process.hpp"
#include "hm/template/template.hpp"
#include "hm/toolchain/compiler.hpp"
#include "hm/util/containers.hpp"

#include "hm/util/strings.hpp"
#include "hp/colors/color.hpp"
#include "hp/containers/containers.hpp"
#include "hp/other/other.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <string_view>

int main(int argc, char *argv[]) {
    hp::enableUTF8();
    std::filesystem::path originalDir = std::filesystem::current_path();

    Config config;
    std::filesystem::path filename = "HelpMake.txt";

    if (argc < 2) {
        hm::cli::help();
        return 0;
    }

    bool verbose = false;
    for (int i = 2; i < argc; i++) {
        std::string_view a = argv[i];
        if (a == "--verbose" || a == "--debug")
            verbose = true;
    }

    std::string_view argument = argv[1];

    if (argument == "--help" || argument == "-h") {
        return hm::cli::help();
    } else if (argument == "--version" || argument == "-v") {
        return hm::cli::version();
    } else if (argument == "-dumpversion" || argument == "-dump-version") {
        return hm::cli::Dumpversion();
    } else if (argument == "--license" || argument == "-l") {
        return hm::cli::license();
    } else if (argument == "--install" || argument == "install") {
        Parser parser(filename, config);
        parser.install();
    } else if (argument == "--dump") {
        if (std::filesystem::exists(filename)) {
            std::ifstream file(filename);
            std::cout << file.rdbuf() << "\n";
        }
    } else if (argument == "--clean") {
        return hm::cli::clean(false, false, verbose);
    } else if (argument == "--clean-gcm") {
        return hm::cli::clean(true, false, verbose);
    } else if (argument == "--clean-all") {
        return hm::cli::clean(true, true, verbose);
    } else if (argument == "--update-lock") {
        config.updateLock = true;
        for (int i = 2; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "-f" || arg == "--file") {
                if (i + 1 >= argc || argv[i + 1][0] == '-') {
                    hp::printlnCl("[HelpMake] Error: filename not specified after '--file'.", hp::RED);
                    return 1;
                }
                filename = argv[++i];
            } else if (arg.rfind("-f=", 0) == 0 && arg.size() > 3) {
                filename = std::string(arg.substr(3));
            } else if (arg.rfind("--file=", 0) == 0 && arg.size() > 7) {
                filename = std::string(arg.substr(7));
            } else {
                hp::printlnCl(std::format("[HelpMake] Error: Invalid argument '{}' for --update-lock.", arg), hp::RED);
                return 1;
            }
        }
        Parser parser(filename, config);
        if (parser.parse() != 0)
            return 1;
        return parser.updateLock();
    } else if (argument == "--init") {
        Parser::Init init;
        init.run();
    } else if (argument == "--show") {
        hm::cli::show(filename, config);
    } else if (argument == "--watch" || argument == "-w") {
        config.watch = true;
        return hm::cli::build(argc, argv, config, filename);
    } else if (argument == "--gen" || argument == "--generate") {
        std::vector<std::string> genNames;
        std::string configName;

        for (int i = 2; i < argc; i++) {
            std::string_view a = argv[i];

            if (a == "--config" && i + 1 < argc) {
                configName = argv[++i];
                continue;
            }
            if (a.rfind("--config=", 0) == 0 && a.size() > 9) {
                configName = std::string(a).substr(9);
                continue;
            }
            if (a.starts_with("-")) {
                hp::printlnCl(std::format("[HelpMake] Warning: ignored '{}' for --gen", a), hp::YELLOW);
                continue;
            }
            genNames.push_back(std::string(a));
        }

        if (genNames.empty()) {
            hp::printlnCl("[HelpMake] Available generators:", hp::CYAN);
            hp::printlnAll(hm::gen::availableGenerators());
            return 0;
        }

        Parser parser(filename, config);
        if (parser.parse() != 0) {
            hp::printlnCl("[HelpMake] Failed to parse HelpMake.txt.", hp::RED);
            return 1;
        }

        Config toGen;
        if (!configName.empty()) {
            auto &all = parser.getConfigs();
            auto it = all.find(configName);
            if (it == all.end()) {
                hp::printlnCl(std::format("[HelpMake] Unknown config '{}'. Available:", configName), hp::RED);
                for (const auto &[n, _] : all)
                    std::cout << "    " << n << "\n";
                return 1;
            }
            toGen = parser.inheritConfig(it->second);
        } else {
            toGen = parser.getConfig();
            if (toGen.v_inputFiles.empty() && !parser.getConfigs().empty()) {
                auto &all = parser.getConfigs();
                auto chosen = all.end();

                auto findBySubstr = [&](std::string_view needle) {
                    for (auto it = all.begin(); it != all.end(); ++it) {
                        if (!it->second.test && to_lower(it->first).find(needle) != std::string::npos)
                            return it;
                    }
                    return all.end();
                };

                if (auto it = findBySubstr("release"); it != all.end()) {
                    chosen = it;
                } else if (auto a_it = findBySubstr("debug"); a_it != all.end()) {
                    chosen = a_it;
                } else if (auto b_it = findBySubstr("dev"); b_it != all.end()) {
                    chosen = b_it;
                } else {
                    for (auto c_it = all.begin(); c_it != all.end(); ++c_it) {
                        if (!c_it->second.test) {
                            chosen = c_it;
                            break;
                        }
                    }
                }

                if (chosen == all.end())
                    chosen = all.begin();

                toGen = parser.inheritConfig(chosen->second);
            }
        }

        toGen.quiet = true;
        if (parser.autoDetectConfig(toGen, "[HelpMake]", true) != 0) {
            hp::printlnCl("[HelpMake] Error: Could not auto-detect project settings for generator.", hp::RED);
            return 1;
        }

        if (parser.resolveDependencies(toGen, "[HelpMake]") != 0)
            return 1;

        for (const auto &genName : genNames) {
            if (genName == "json" || genName == "compile_commands") {
                if (parser.generateCompileCommands(toGen) == 0)
                    hp::printlnCl("[HelpMake] Generated compile_commands.json", hp::GREEN);
                else {
                    hp::printlnCl("[HelpMake] Error: Failed to generate compile_commands.json", hp::RED);
                    return 1;
                }
                continue;
            }

            auto gen = hm::gen::makeGenerators(genName);
            if (!gen) {
                hp::printlnCl(std::format("[HelpMake] Unknown generator '{}'.", genName), hp::RED);
                return 1;
            }

            if (gen->generate(toGen, "."))
                hp::printlnCl(std::format("[HelpMake] Generated {}", gen->Filename()), hp::GREEN);
            else {
                hp::printlnCl(std::format("[HelpMake] Failed to generate {}.", gen->Filename()), hp::RED);
                return 1;
            }
        }

        return 0;
    } else if (argument == "--check") {
        config.check = true;
        for (int i = 2; i < argc; ++i) {
            std::string_view a = argv[i];
            if (a == "--auto") {
                config.autoDetect = true;
            } else if (a.rfind("--auto=", 0) == 0 && a.size() > 7) {
                std::string val = to_lower(std::string(a.substr(7)));
                if (val == "true" || val == "false") {
                    config.autoDetect = (val == "true");
                } else {
                    hp::printlnCl(std::format("[HelpMake] Error: Unknown bool value '{}' for --auto.", val), hp::RED);
                    return 1;
                }
            } else if (a == "--force-auto") {
                config.forceAuto = true;
            } else if (a.rfind("--force-auto=", 0) == 0 && a.size() > 13) {
                std::string val = to_lower(std::string(a.substr(13)));
                if (val == "true" || val == "false") {
                    config.forceAuto = (val == "true");
                } else {
                    hp::printlnCl(std::format("[HelpMake] Error: Unknown bool value '{}' for --force-auto.", val), hp::RED);
                    return 1;
                }
            } else if (a.rfind("-f=", 0) == 0 && a.size() > 3) {
                filename = std::string(a.substr(3));
            } else if (a.rfind("--file=", 0) == 0 && a.size() > 7) {
                filename = std::string(a.substr(7));
            } else if (a == "-f" || a == "--file") {
                hp::printlnCl(std::format("[HelpMake] Error: Use '-f=<file>' or '--file=<file>' instead of '{}'.", a), hp::RED);
                return 1;
            } else {
                hp::printlnCl(std::format("[HelpMake] Error: Invalid argument '{}' for --check.", a), hp::RED);
                return 1;
            }
        }

        Parser parser(filename, config);
        if (parser.parse() != 0)
            return 1;

        const Config &parsed = parser.getConfig();

        std::cout << "Root:\n"
                  << "  Output:   " << parsed.output << '\n'
                  << "  Files:    " << expandInputs(parsed).size() << '\n'
                  << "  Compiler: " << parsed.compiler << '\n';
        if (!parsed.version.empty())
            std::cout << "  Version:  " << parsed.version << '\n';

        if (!parser.getConfigs().empty()) {
            std::cout << "\nConfigs:\n";
            for (const auto &[name, c] : parser.getConfigs()) {
                std::cout << "  " << name << ":\n";
                if (!c.output.empty())
                    std::cout << "    Output:   " << c.output << '\n';
                if (!c.compiler.empty())
                    std::cout << "    Compiler: " << c.compiler << '\n';
                if (!c.version.empty())
                    std::cout << "    Version:  " << c.version << '\n';
                if (c.kind == "static")
                    std::cout << "    Kind:     static\n";
                auto files = expandInputs(c);
                std::cout << "    Files:    " << files.size() << '\n';
                if (!c.v_Depends.empty()) {
                    std::cout << "    Deps:     ";
                    for (size_t i = 0; i < c.v_Depends.size(); i++) {
                        if (i)
                            std::cout << ", ";
                        std::cout << c.v_Depends[i];
                    }
                    std::cout << '\n';
                }
            }
        }

        std::cout << "\nDependencies: ";
        if (parser.dependencies.empty()) {
            std::cout << "(none)\n";
        } else {
            std::cout << '\n';
            for (const auto &[name, dep] : parser.dependencies) {
                std::cout << "  " << name;
                if (!dep.git.empty())
                    std::cout << " [git]";
                if (!dep.url.empty())
                    std::cout << " [url]";
                if (!dep.path.empty())
                    std::cout << " [path]";
                std::cout << '\n';
            }
        }

        hp::printlnCl("[HelpMake] ✓ HelpMake.txt is valid", hp::GREEN);
        return 0;
    } else if (argument == "--test" || argument == "-t") {
        for (int i = 2; i < argc; ++i) {
            std::string_view arg = argv[i];
            if (arg == "--frozen") {
                config.frozen = true;
            } else if (arg == "--quiet") {
                config.quiet = true;
            } else if (arg == "--verbose") {
                config.verbose = true;
            } else if (arg == "-f" || arg == "--file") {
                if (i + 1 >= argc || argv[i + 1][0] == '-') {
                    hp::printlnCl(std::format("[HelpMake] Error: filename not specified after '{}'.", arg), hp::RED);
                    return 1;
                }
                filename = argv[++i];
            } else if (arg.rfind("-f=", 0) == 0 && arg.size() > 3) {
                filename = std::string(arg.substr(3));
            } else if (arg.rfind("--file=", 0) == 0 && arg.size() > 7) {
                filename = std::string(arg.substr(7));
            } else {
                hp::printlnCl(std::format("[HelpMake] Error: Invalid argument '{}' for test.", arg), hp::RED);
                return 1;
            }
        }

        Parser parser(filename, config);
        if (parser.parse() != 0)
            return 1;

        std::vector<std::string> names;
        for (const auto &[name, cfg] : parser.getConfigs())
            if (cfg.test)
                names.push_back(name);

        if (names.empty()) {
            hp::printlnCl("[HelpMake] Test suite: 0 configs\n", hp::CYAN);
            hp::printlnCl("  No configs marked with Test: true.", hp::YELLOW);
            hp::printlnCl("  Add 'Test: true' to a Config block to include it.", hp::BRIGHT_BLACK);
            return 0;
        }

        if (!config.quiet)
            hp::printlnCl(std::format("[HelpMake] Test suite: {} config{}\n", names.size(), names.size() == 1 ? "" : "s"), hp::CYAN);

        int passed = 0;
        int failed = 0;
        int skipped = 0;
        double total = 0;
        std::vector<std::pair<std::string, std::string>> failures;

        for (const auto &name : names) {

            Config local = parser.inheritConfig(parser.getConfigs()[name]);
            std::string tag = std::format("[HelpMake] Config '{}':", name);

            bool allowConfigInputs = local.v_Subsets.empty();
            if (parser.autoDetectConfig(local, tag, allowConfigInputs) != 0)
                return 1;

            auto comp = hm::makeCompiler(local.compiler);
            if (comp && !hm::Process::exists(comp->binary())) {
                hp::printlnCl(std::format("  {:<20} SKIP  compiler '{}' not found", name, local.compiler), hp::YELLOW);
                skipped++;
                continue;
            }

            local.quiet = true;
            parser.getConfig().quiet = true;
            auto t0 = hp::startTimer();
            int rc = parser.resolveDependencies(local, std::format("[HelpMake] Config '{}':", name));
            if (rc == 0)
                rc = parser.executeConfig(local, name);
            double dt = hp::stopTimer(t0);
            total += dt;

            bool ok = (rc == 0);
            if (ok)
                ++passed;
            else
                ++failed;

            if (!config.quiet) {
                std::string timeStr = std::format("{:.2f}s", dt);
                if (ok) {
                    hp::printlnCl(std::format("  {:<20} {}  {}", name, hp::getColorCode(hp::GREEN) + "PASS" + hp::getColorCode(hp::RESET), timeStr), hp::RESET);
                } else {
                    std::string reason = std::format("exit code {}", rc);
                    hp::printlnCl(std::format("  {:<20} {}  {}  {}", name, hp::getColorCode(hp::RED) + "FAIL" + hp::getColorCode(hp::RESET), reason, timeStr), hp::RESET);
                    failures.emplace_back(name, reason);
                }
            } else if (!ok) {
                failures.emplace_back(name, std::format("exit code {}", rc));
            }
        }

        hp::printlnCl("", hp::RESET);
        if (!config.quiet)
            hp::printlnCl("", hp::RESET);

        hp::Color summaryColor = (failed == 0) ? hp::GREEN : hp::RED;
        hp::printCl(std::format("  {} passed", passed), hp::GREEN);
        hp::printCl(std::format("  {} failed", failed), failed > 0 ? hp::RED : hp::GREEN);
        hp::printCl(std::format("  {} skipped", skipped), skipped > 0 ? hp::YELLOW : hp::GREEN);
        hp::printlnCl(std::format("  {:.2f}s total", total), summaryColor);

        if (!failures.empty()) {
            std::size_t i = 0, f_total = failures.size();
            hp::printCl("Failures:\n", hp::RED);
            for (const auto &[name, reason] : failures) {
                bool isLast = (i == f_total - 1);
                std::cout << hp::getColorCode(hp::BRIGHT_BLACK)
                          << "  " << (isLast ? "└─ " : "├─ ")
                          << hp::getColorCode(hp::RED)
                          << std::format("{:<20} {}", name, reason)
                          << hp::getColorCode(hp::RESET) << '\n';
                ++i;
            }
            hp::printlnCl("\n  See logs under build/HelpMake/*/logs/", hp::YELLOW);
        }

        return (failed == 0) ? 0 : 1;
    } else if (argument == "--template") {
        if (argc < 3) {
            hp::printlnCl("Usage: hm --template <template_name> [project_name]", hp::YELLOW);
            hp::printlnCl("       hm --template list", hp::YELLOW);
            return 1;
        }

        std::string tplName = argv[2];
        if (to_lower(tplName) == "list") {
            hp::printlnCl("Available templates:", hp::GREEN);
            hp::printlnCl(R"(  c          - Basic C project
  cpp        - Basic C++ project
  zig        - Basic Zig project
  go         - Basic Go project
  raylib     - Raylib C++ project
  sdl        - SDL2 C++ project
  sfml       - SFML C++ project
)",
                          hp::RESET);

            return 0;
        }

        std::string projName = (argc >= 4) ? argv[3] : "my_project";

        auto tpl = hm::makeTemplate(to_lower(tplName), projName);
        if (!tpl) {
            hp::printlnCl(std::format("Unknown template '{}'. Run 'hm --template list' for available templates.", tplName), hp::RED);
            return 1;
        }

        if (std::filesystem::exists(projName) && !std::filesystem::is_empty(projName)) {
            hp::printlnCl(std::format("Directory '{}' already exists and is not empty.", projName), hp::RED);
            return 1;
        }

        std::filesystem::create_directories(projName);
        std::filesystem::current_path(projName);

        if (!tpl->create_tree() || !tpl->fill_files()) {
            hp::printlnCl("Failed to create template files.", hp::RED);
            return 1;
        }

        hp::printlnCl(std::format("Created {} project in ./{}", tplName, projName), hp::GREEN);
        return 0;
    } else if (argument == "--run-after" || argument == "-ra" || argument == "--run-before" || argument == "-rb") {
        bool isAfter = (argument == "--run-after" || argument == "-ra");
        if (argc < 3) {
            hp::printlnCl(std::format("[HelpMake] Error: Missing command after '{}'.", argument), hp::RED);
            return 1;
        }

        std::string text;
        for (int i = 2; i < argc; ++i) {
            if (!text.empty())
                text += " ";
            text += argv[i];
        }

        if (isAfter)
            config.run_afterCmd = text;
        else
            config.run_beforeCmd = text;

        Parser parse(filename, config);
        if (parse.parse() != 0) {
            hp::printlnCl("[HelpMake] Error: Failed to parse build configuration.", hp::RED);
            return 1;
        }

        Config raw = parse.getConfig();
        return 0;
    } else if (argument == "--build" || argument == "-b" ||
               (argument.size() > 1 && argument[0] == '-' && argument[1] != '-' && argument.find('b') != std::string_view::npos)) {
        return hm::cli::build(argc, argv, config, filename);
    } else {
        hp::printlnCl("[HelpMake] Error: Invalid command. Use \"--help\" for available commands.", hp::RED);
    }

    std::filesystem::current_path(originalDir);
    return 0;
}