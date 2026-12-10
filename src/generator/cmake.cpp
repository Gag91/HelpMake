#include "hm/generator/generator.hpp"

#include "hm/generator/util.hpp"
#include "hm/toolchain/compiler.hpp"
#include "hm/util/bools.hpp"
#include "hm/util/containers.hpp"
#include "hm/util/strings.hpp"
#include "hp/colors/color.hpp"
#include "hp/other/other.hpp"

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace hm::gen {

    class CMake : public Generator {
      private:
        static std::string escapeValue(const std::string &s) {
            std::string out;
            for (char c : s) {
                if (c == '"')
                    out += "\\\"";
                else if (c == '\\')
                    out += "\\\\";
                else
                    out += c;
            }
            return out;
        }

        static std::string extractStandard(const std::string &version) {
            std::string v = version;
            if (!v.empty() && (v.front() == '-' || v.front() == '/'))
                v.erase(v.begin());
            if (v.rfind("std=c++", 0) == 0 || v.rfind("std:c++", 0) == 0)
                return v.substr(7);
            if (v.rfind("std=c", 0) == 0 || v.rfind("std:c", 0) == 0)
                return v.substr(5);
            return "";
        }

        struct SplitResult {
            std::vector<std::string> compileFlags;
            std::vector<std::string> linkDirs;
            std::vector<std::string> linkLibs;
            std::vector<std::string> archives;
        };

        static SplitResult splitFlags(const std::string &flags) {
            SplitResult r;
            std::istringstream iss(flags);
            std::string tok;
            while (iss >> tok) {
                if (tok.starts_with("-std=") || tok.starts_with("/std:") ||
                    tok.starts_with("-I") || tok.starts_with("/I"))
                    continue;
                if (tok.starts_with("-L") || tok.starts_with("/LIBPATH:"))
                    r.linkDirs.push_back(tok);
                else if (tok.starts_with("-l"))
                    r.linkLibs.push_back(tok);
                else if (tok.ends_with(".a") || tok.ends_with(".lib") || tok.ends_with(".so") || tok.ends_with(".dylib"))
                    r.archives.push_back(tok);
                else
                    r.compileFlags.push_back(tok);
            }
            return r;
        }

      public:
        std::string_view name() const override {
            return "cmake";
        }
        std::string_view Filename() const override {
            return "CMakeLists.txt";
        }
        std::string_view description() const override {
            return "CMake build system: generates CMakeLists.txt in build/cmake/";
        }

        bool generate(Config &cfg, const std::filesystem::path &projectRoot) override {
            auto comp = hm::makeCompiler(cfg.compiler);
            if (!comp) {
                hp::printlnCl("[CMake] Unknown compiler '" + cfg.compiler + "'", hp::RED);
                return false;
            }
            if (!comp->supportsSeparate()) {
                hp::printlnCl(std::format("[CMake] '{}' is one-shot only. Use `hm -b`.", cfg.compiler), hp::YELLOW);
                return false;
            }

            if (!cfg.v_Depends.empty())
                cfg.v_Info["[CMake] Warning: Depends not emitted (use FetchContent)."] = hp::YELLOW;

            std::vector<std::string> files = expandInputs(cfg);
            if (files.empty()) {
                hp::printlnCl("[CMake] No files matched InputFiles { }.", hp::RED);
                return false;
            }

            std::vector<std::string> regularFiles, moduleFiles;
            for (const auto &f : files) {
                if (isModule(f) || isDeclaredModule(f, cfg.v_Modules))
                    moduleFiles.push_back(f);
                else
                    regularFiles.push_back(f);
            }

            bool hasC = false;
            bool hasCxx = !moduleFiles.empty();
            for (const auto &f : regularFiles) {
                if (f.ends_with(".c"))
                    hasC = true;
                else
                    hasCxx = true;
            }
            std::string languages = (hasC && hasCxx) ? "C CXX" : (hasC ? "C" : "CXX");

            std::filesystem::path outPath(cfg.output);
            std::string targetName = outPath.stem().string();
            if (targetName.empty())
                targetName = "app";
            for (auto &c : targetName)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                    c = '_';

            std::string projectName = cfg.name.empty() ? targetName : cfg.name;
            for (auto &c : projectName)
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                    c = '_';

            std::string version = cfg.version;
            if (!version.empty() && version.front() != '-')
                version.insert(version.begin(), '-');
            std::string combined = version;
            if (!cfg.flags.empty())
                combined += (combined.empty() ? "" : " ") + cfg.flags;

            SplitResult split = splitFlags(combined);

            std::string std = extractStandard(cfg.version);
            bool isStatic = to_lower(cfg.kind) == "static";

            std::ostringstream n;
            n << "# Generated by HelpMake. Do not edit.\n";
            n << "# Regenerate with: hm --gen cmake" << (cfg.name.empty() ? "" : " --config " + cfg.name) << "\n\n";
            n << "cmake_minimum_required(VERSION 4.0)\n";
            n << "project(" << projectName << " LANGUAGES " << languages << ")\n\n";

            if (!comp->isMSVC()) {
                if (hasCxx)
                    n << "set(CMAKE_CXX_COMPILER \"" << escapeValue(comp->binary()) << "\")\n";
                if (hasC)
                    n << "set(CMAKE_C_COMPILER \"" << escapeValue(comp->binary()) << "\")\n";
                n << "\n";
            }

            if (!std.empty() && hasCxx) {
                n << "set(CMAKE_CXX_STANDARD " << std << ")\n";
                n << "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n\n";
            }

            std::vector<std::pair<std::string, std::string>> fetchIncludes;

            if (!cfg.v_Github.empty()) {
                n << "include(FetchContent)\n\n";

                std::vector<std::string> fetchNames;

                for (const auto &g : cfg.v_Github) {
                    std::string_view gv = g;
                    auto arrow = gv.find("->");
                    if (arrow == std::string_view::npos) {
                        cfg.v_Info["[CMake] Warning: Github entry missing '->': " + g] = hp::YELLOW;
                        continue;
                    }

                    std::string url = trim(std::string(gv.substr(0, arrow)));
                    std::string dest = trim(std::string(gv.substr(arrow + 2)));
                    if (url.empty() || dest.empty()) {
                        cfg.v_Info["[CMake] Warning: Github entry empty url/dest: " + g] = hp::YELLOW;
                        continue;
                    }

                    if (url.back() == '/')
                        url.pop_back();

                    auto slash = url.find_last_of('/');
                    std::string name = (slash == std::string::npos) ? url : url.substr(slash + 1);
                    if (name.size() > 4 && name.substr(name.size() - 4) == ".git")
                        name.erase(name.size() - 4);

                    for (char &c : name)
                        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_')
                            c = '_';

                    if (name.empty() || !std::isalpha(static_cast<unsigned char>(name[0]))) {
                        cfg.v_Info["[CMake] Warning: invalid Fetch name for " + g] = hp::YELLOW;
                        continue;
                    }

                    std::string depRoot = "build/HelpMake/dep/" + name;
                    std::string suffix;
                    if (dest == depRoot) {
                        suffix = "";
                    } else if (dest.starts_with(depRoot + "/")) {
                        suffix = dest.substr(depRoot.length() + 1);
                    } else {
                        suffix = dest;
                    }

                    n << "FetchContent_Declare(\n";
                    n << "    " << name << "\n";
                    n << "    GIT_REPOSITORY " << url << "\n";
                    n << "    GIT_TAG        main\n";
                    n << "    GIT_SHALLOW    TRUE\n";
                    n << ")\n\n";

                    fetchNames.push_back(name);
                    fetchIncludes.emplace_back(name, suffix);
                }

                for (const auto &nm : fetchNames)
                    n << "FetchContent_MakeAvailable(" << nm << ")\n";
                if (!fetchNames.empty())
                    n << "\n";
            }

            if (isStatic)
                n << "add_library(" << targetName << " STATIC\n";
            else
                n << "add_executable(" << targetName << "\n";
            for (const auto &f : regularFiles)
                n << "    " << f << "\n";
            n << ")\n\n";

            if (!moduleFiles.empty()) {
                n << "target_sources(" << targetName << "\n";
                n << "    PUBLIC\n";
                n << "    FILE_SET CXX_MODULES\n";
                n << "    FILES\n";
                for (const auto &m : moduleFiles)
                    n << "        " << m << "\n";
                n << ")\n\n";

                if (std.empty()) {
                    cfg.v_Info["[CMake] Warning: modules need C++20+; set Version: std=c++20."] = hp::YELLOW;
                } else {
                    try {
                        if (std::stoi(std) < 20)
                            cfg.v_Info["[CMake] Warning: modules need C++20+; current standard is " + std + "."] = hp::YELLOW;
                    } catch (...) {
                    }
                }
            }

            for (const auto &[name, suffix] : fetchIncludes) {
                if (suffix.empty())
                    n << "target_include_directories(" << targetName
                      << " PRIVATE ${" << name << "_SOURCE_DIR})\n";
                else
                    n << "target_include_directories(" << targetName
                      << " PRIVATE ${" << name << "_SOURCE_DIR}/" << suffix << ")\n";
            }
            if (!fetchIncludes.empty())
                n << "\n";

            if (!cfg.includeFiles.empty()) {
                n << "target_include_directories(" << targetName << " PRIVATE\n";
                for (const auto &inc : cfg.includeFiles)
                    n << "    " << inc << "\n";
                n << ")\n\n";
            }

            if (!split.compileFlags.empty()) {
                n << "target_compile_options(" << targetName << " PRIVATE\n";
                for (const auto &f : split.compileFlags)
                    n << "    " << f << "\n";
                n << ")\n\n";
            }

            if (!split.linkDirs.empty()) {
                n << "target_link_directories(" << targetName << " PRIVATE\n";
                for (const auto &d : split.linkDirs) {
                    if (d.starts_with("-L"))
                        n << "    \"" << escapeValue(d.substr(2)) << "\"\n";
                    else if (d.starts_with("/LIBPATH:"))
                        n << "    \"" << escapeValue(d.substr(9)) << "\"\n";
                }
                n << ")\n\n";
            }

            if (!split.linkLibs.empty()) {
                n << "target_link_libraries(" << targetName << " PRIVATE\n";
                for (const auto &f : split.linkLibs) {
                    if (f.starts_with("-l"))
                        n << "    " << f.substr(2) << "\n";
                    else
                        n << "    " << f << "\n";
                }
                n << ")\n\n";
            }

            if (!split.archives.empty()) {
                n << "target_link_options(" << targetName << " PRIVATE\n";
                for (const auto &a : split.archives)
                    n << "    \"" << escapeValue(a) << "\"\n";
                n << ")\n\n";
            }

            if (!cfg.pch.empty()) {
                n << "target_precompile_headers(" << targetName << " PRIVATE\n";
                n << "    " << cfg.pch << "\n";
                n << ")\n\n";
            }

            std::string outDir = outPath.parent_path().string();
            if (!outDir.empty()) {
                std::filesystem::path outAbs = std::filesystem::absolute(projectRoot / outDir);
                n << "set_target_properties(" << targetName << " PROPERTIES\n";
                n << "    RUNTIME_OUTPUT_DIRECTORY \"" << escapeValue(outAbs.generic_string()) << "\"\n";
                n << "    ARCHIVE_OUTPUT_DIRECTORY \"" << escapeValue(outAbs.generic_string()) << "\"\n";
                n << ")\n\n";
            }

            if (!cfg.v_Precmd.empty() || !cfg.v_Postcmd.empty()) {
                n << "if(WIN32)\n";
                n << "    set(HM_SHELL cmd /c)\n";
                n << "else()\n";
                n << "    set(HM_SHELL sh -c)\n";
                n << "endif()\n\n";
            }

            if (!cfg.v_Precmd.empty()) {
                n << "add_custom_target(" << targetName << "_prebuild\n";
                for (const auto &cmd : cfg.v_Precmd)
                    n << "    COMMAND ${HM_SHELL} \"" << escapeValue(cmd) << "\"\n";
                n << "    COMMENT \"Pre-build for " << targetName << "\"\n";
                n << "    VERBATIM\n";
                n << ")\n";
                n << "add_dependencies(" << targetName << " " << targetName << "_prebuild)\n\n";
            }

            if (!cfg.v_Copy.empty()) {
                int idx = 0;
                for (const auto &entry : cfg.v_Copy) {
                    idx++;

                    std::size_t arrow = entry.find("->");
                    if (arrow == std::string::npos) {
                        cfg.v_Info["[CMake] Warning: Copy entry missing '->': " + entry] = hp::YELLOW;
                        continue;
                    }

                    std::string src = trim(entry.substr(0, arrow));
                    std::string dest = trim(entry.substr(arrow + 2));
                    if (src.empty() || dest.empty()) {
                        cfg.v_Info["[CMake] Warning: Copy entry empty src or dest: " + entry] = hp::YELLOW;
                        continue;
                    }

                    std::string prefix = "HM_COPY_" + std::to_string(idx);
                    bool hasGlob = src.find('*') != std::string::npos;

                    if (hasGlob) {
                        n << "file(GLOB " << prefix << "_FILES \"" << escapeValue(src) << "\")\n";
                        n << "if(" << prefix << "_FILES)\n";
                        n << "    add_custom_command(TARGET " << targetName << " POST_BUILD\n";
                        n << "        COMMAND ${CMAKE_COMMAND} -E make_directory \"" << escapeValue(dest) << "\"\n";
                        n << "        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${" << prefix << "_FILES} \"" << escapeValue(dest) << "\"\n";
                        n << "        COMMENT \"Copy " << escapeValue(src) << " -> " << escapeValue(dest) << "\"\n";
                        n << "        VERBATIM\n";
                        n << "    )\n";
                        n << "endif()\n\n";
                    } else if (std::filesystem::is_directory(projectRoot / src)) {
                        n << "add_custom_command(TARGET " << targetName << " POST_BUILD\n";
                        n << "    COMMAND ${CMAKE_COMMAND} -E copy_directory \"" << escapeValue(src) << "\" \"" << escapeValue(dest) << "\"\n";
                        n << "    COMMENT \"Copy dir " << escapeValue(src) << " -> " << escapeValue(dest) << "\"\n";
                        n << "    VERBATIM\n";
                        n << ")\n\n";
                    } else {
                        n << "add_custom_command(TARGET " << targetName << " POST_BUILD\n";
                        n << "    COMMAND ${CMAKE_COMMAND} -E make_directory \"" << escapeValue(dest) << "\"\n";
                        n << "    COMMAND ${CMAKE_COMMAND} -E copy_if_different \"" << escapeValue(src) << "\" \"" << escapeValue(dest) << "\"\n";
                        n << "    COMMENT \"Copy " << escapeValue(src) << " -> " << escapeValue(dest) << "\"\n";
                        n << "    VERBATIM\n";
                        n << ")\n\n";
                    }
                }
            }

            if (!cfg.v_Postcmd.empty()) {
                n << "add_custom_command(TARGET " << targetName << " POST_BUILD\n";
                for (const auto &cmd : cfg.v_Postcmd)
                    n << "    COMMAND ${HM_SHELL} \"" << escapeValue(cmd) << "\"\n";
                n << "    COMMENT \"Post-build for " << targetName << "\"\n";
                n << "    VERBATIM\n";
                n << ")\n\n";
            }

            std::filesystem::path OutPath = projectRoot / std::string(Filename());
            return writeIfChanged(OutPath, n.str());
        }
    };

    std::unique_ptr<Generator> makeCMake() {
        return std::make_unique<CMake>();
    }

} // namespace hm::gen