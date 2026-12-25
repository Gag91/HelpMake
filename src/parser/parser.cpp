#include "hm/parser/parser.hpp"
#include "hm/config.hpp"
#include "hm/generator/generator.hpp"
#include "hm/process/process.hpp"
#include "hm/util/bools.hpp"
#include "hm/util/containers.hpp"
#include "hm/util/strings.hpp"
#include "hm/util/system.hpp"
#include "hp/colors/color.hpp"
#include "hp/other/other.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

struct ParsedBlock {
    std::vector<std::size_t> bodyLines;
    std::size_t endLine = 0;
    bool closed = false;
};

std::string stripConfigComment(std::string_view line) {
    std::string processed;
    processed.reserve(line.size());
    bool inQuotes = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            inQuotes = !inQuotes;
            processed += c;
        } else if (c == '#' && !inQuotes) {
            if (i + 1 < line.size() && line[i + 1] == '#') {
                processed += '#';
                ++i;
            } else {
                break;
            }
        } else {
            processed += c;
        }
    }

    return processed;
}

int configBraceDelta(std::string_view line) {
    bool inQuotes = false;
    int delta = 0;

    for (char c : line) {
        if (c == '"') {
            inQuotes = !inQuotes;
        } else if (!inQuotes && c == '{') {
            ++delta;
        } else if (!inQuotes && c == '}') {
            --delta;
        }
    }

    return delta;
}

ParsedBlock collectBlock(const std::vector<std::string> &lines, std::size_t startLine) {
    ParsedBlock block;
    int depth = configBraceDelta(stripConfigComment(lines[startLine]));

    if (depth != 1)
        return block;

    for (std::size_t lineNo = startLine + 1; lineNo < lines.size(); ++lineNo) {
        const std::string visibleLine = stripConfigComment(lines[lineNo]);
        depth += configBraceDelta(visibleLine);
        if (depth <= 0) {
            block.endLine = lineNo;
            block.closed = depth == 0;
            return block;
        }

        block.bodyLines.push_back(lineNo);
    }

    return block;
}

bool validIdentifier(std::string_view value) {
    if (value.empty() || !(std::isalpha(static_cast<unsigned char>(value.front())) || value.front() == '_'))
        return false;

    return std::ranges::all_of(value, [](unsigned char c) -> bool {
        return std::isalnum(c) || c == '_';
    });
}

std::vector<std::string> Parser::splitArgs(const std::string &args) {
    std::vector<std::string> result;
    std::string current;
    bool inQuotes = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        const char c = args[i];
        if (c == '"' && (i == 0 || args[i - 1] != '\\')) {
            inQuotes = !inQuotes;
            current += c;
        } else if (std::isspace(static_cast<unsigned char>(c)) && !inQuotes) {
            if (!current.empty()) {
                result.push_back(std::move(current));
                current.clear();
            }
        } else {
            current += c;
        }
    }

    if (!current.empty())
        result.push_back(std::move(current));

    return result;
}

int Parser::parse() {
    auto t0 = hp::startTimer();
    if (cfg.frozen) {
        std::filesystem::path lockPath = "build/HelpMake/dep/lock/HelpMake.lock";
        std::ifstream lockFile(lockPath);
        if (!lockFile) {
            hp::printlnCl(std::format("[HelpMake] Error: Frozen build requires lockfile '{}'. Run 'hm --update-lock'.", lockPath.string()), hp::RED);
            return 1;
        }

        std::string line;
        std::size_t lineNumber = 0;
        while (std::getline(lockFile, line)) {
            ++lineNumber;
            if (line.empty() || line[0] == '#')
                continue;

            std::vector<std::string> fields;
            std::size_t start = 0;
            while (true) {
                std::size_t tab = line.find('\t', start);
                fields.push_back(line.substr(start, tab == std::string::npos ? tab : tab - start));
                if (tab == std::string::npos)
                    break;
                start = tab + 1;
            }

            if (fields.size() != 4 || (fields[0] != "fetch" && fields[0] != "dependency")) {
                hp::printlnCl(std::format("[HelpMake] Error: Invalid lockfile entry at {}:{}.", lockPath.string(), lineNumber), hp::RED);
                return 1;
            }
            if ((fields[3].size() != 40 && fields[3].size() != 64) ||
                !std::ranges::all_of(fields[3], [](unsigned char c) { return std::isxdigit(c) != 0; })) {
                hp::printlnCl(std::format("[HelpMake] Error: Invalid Git commit in lockfile at {}:{}.", lockPath.string(), lineNumber), hp::RED);
                return 1;
            }
            if (fields[1].empty() || fields[2].empty() || (fields[0] == "fetch" && fields[1] != fields[2])) {
                hp::printlnCl(std::format("[HelpMake] Error: Incomplete lockfile entry at {}:{}.", lockPath.string(), lineNumber), hp::RED);
                return 1;
            }

            std::string key = (fields[0] == "fetch") ? "fetch:" + fields[1] : "dependency:" + fields[1];
            if (lockEntries.contains(key)) {
                hp::printlnCl(std::format("[HelpMake] Error: Duplicate lockfile entry at {}:{}.", lockPath.string(), lineNumber), hp::RED);
                return 1;
            }
            lockEntries[key] = {fields[2], fields[3]};
        }
    }

    if (cfg.create)
        createConfig(cfg);
    if (cfg.buildSere || cfg.compiler == "sere")
        return execute();
    if (cfg.n_file)
        return buildCommand();

    std::fstream file(filename);
    if (!file.is_open()) {
        hp::printlnCl(std::format("Error: Could not open file: {}\n", filename.string()), hp::RED);
        return 1;
    }

    std::ostringstream source;
    source << file.rdbuf();
    file.close();
    const std::string expandedSource = expandListsAndLoops(source.str());
    std::istringstream expandedFile(expandedSource);
    auto sections = splitIntoFileSections(expandedFile);

    for (auto &sec : sections) {
        if (sec.configName.empty()) {
            parseSection(sec, cfg, true);
        } else {
            if (configs.contains(sec.configName)) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: Duplicate config name '{}' found. Config names must be unique.", sec.configName));
                continue;
            }

            Config c;
            c.name = sec.configName;
            parseSection(sec, c, false);
            configs[sec.configName] = c;
        }
    }

    if (!cli.compiler.empty())
        cfg.compiler = cli.compiler;
    if (!cli.version.empty())
        cfg.version = cli.version;
    if (!cli.output.empty())
        cfg.output = cli.output;
    if (!cli.kind.empty())
        cfg.kind = cli.kind;
    if (!cli.pch.empty())
        cfg.pch = cli.pch;
    if (!cli.target.empty())
        cfg.target = cli.target;
    if (!cli.linker.empty())
        cfg.linker = cli.linker;
    if (cli.jobs > 0)
        cfg.jobs = cli.jobs;

    bool allowRootInputs = cfg.forceAuto || (configs.empty() && cfg.v_Subsets.empty() && !cfg.allCfgs);
    if (autoDetectConfig(cfg, "[HelpMake]", allowRootInputs) != 0)
        return 1;

    if (cfg.output.empty()) {
#ifdef _WIN32
        cfg.output = "a.exe";
#else
        cfg.output = "a.out";
#endif
        if (!cfg.updateLock)
            cfg.v_Info[std::format("Warning: Output not specified. Using default: {}", cfg.output) = hp::YELLOW];
    }

    bool rootNeedsExplicit = !cfg.autoDetect && !cfg.forceAuto && configs.empty() && cfg.v_Subsets.empty() && !cfg.allCfgs;
    if (rootNeedsExplicit) {
        if (cfg.compiler.empty())
            cfg.v_Errors.push_back("[HelpMake] Error: Compiler not specified (auto-detection disabled).");
        if (cfg.v_inputFiles.empty())
            cfg.v_Errors.push_back("[HelpMake] Error: InputFiles not specified (auto-detection disabled).");
        if (cfg.output.empty())
            cfg.v_Errors.push_back("[HelpMake] Error: Output not specified (auto-detection disabled).");
    }

    if (!cfg.v_Errors.empty()) {
        std::cout << '\n';
        for (const auto &e : cfg.v_Errors)
            hp::printlnCl(e, hp::RED);
        hp::printlnCl(std::format("\n[HelpMake] {} Errors generated.\n[HelpMake] {}", cfg.v_Errors.size(), cfg.check ? "" : "Build Failed"), hp::RED);
        return 1;
    }

    if (!cfg.v_Gens.empty() && !cfg.check && !cfg.updateLock) {
        Config genCfg = cfg;
        if (cfg.dryRun) {
            for (const auto &g : cfg.v_Gens) {
                if (g == "json" || g == "compile_commands") {
                    cfg.v_Info["[HelpMake] Dry run: would generate compile_commands.json"] = hp::CYAN;
                } else if (auto gen = hm::gen::makeGenerators(g)) {
                    cfg.v_Info[std::format("[HelpMake] Dry run: would generate {}", gen->Filename())] = hp::CYAN;
                }
            }
        } else {
            resolveDependencies(genCfg, "[HelpMake]");
            for (const auto &g : cfg.v_Gens) {
                if (g == "json" || g == "compile_commands") {
                    if (generateCompileCommands(genCfg) == 0)
                        cfg.v_Info["[HelpMake] Generated compile_commands.json"] = hp::GREEN;
                } else {
                    auto gen = hm::gen::makeGenerators(g);
                    if (gen->generate(genCfg))
                        cfg.v_Info[std::format("[HelpMake] Generated {}", gen->Filename())] = hp::GREEN;
                }
                for (const auto &[key, value] : genCfg.v_Info)
                    cfg.v_Info[key] = value;
            }
        }
    }

    baseName = std::filesystem::path(cfg.output).stem().string();
    r_logPath = r_logDir + "/" + baseName + ".txt";
    logPath = logDir + "/" + baseName + ".txt";

    normalizeOutput(cfg);
    for (auto &[name, config] : configs) {
        normalizeOutput(config);
    }

    addTime(cfg.v_Times, "Parse", t0);
    return 0;
}

std::string Parser::expandListsAndLoops(const std::string &source) {
    std::vector<std::string> lines;
    std::istringstream input(source);
    std::string line;

    while (std::getline(input, line))
        lines.push_back(line);

    std::map<std::string, std::vector<std::string>> lists;
    std::vector<std::string> expandedLines;
    int blockDepth = 0;

    for (std::size_t lineNo = 0; lineNo < lines.size();) {
        const std::string visibleLine = stripConfigComment(lines[lineNo]);
        const std::string trimmedLine = trim(visibleLine);
        const bool atRoot = blockDepth == 0;

        if (trimmedLine.starts_with("List:") || trimmedLine.starts_with("For:")) {
            const bool isList = trimmedLine.starts_with("List:");
            const std::string_view keyword = isList ? "List:" : "For:";

            if (isList && !atRoot) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: List blocks must be declared at the root level.", filename.string(), lineNo + 1));
                ParsedBlock block = collectBlock(lines, lineNo);
                if (!block.closed) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unclosed List block.", filename.string(), lineNo + 1));
                    break;
                }

                lineNo = block.endLine + 1;
                continue;
            }

            const std::size_t openBrace = trimmedLine.find('{');
            if (openBrace == std::string::npos || !trim_view(std::string_view(trimmedLine).substr(openBrace + 1)).empty()) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Malformed {} block. Use '{} ... {{' on its own line.", filename.string(), lineNo + 1, isList ? "List" : "For", keyword));
                ++lineNo;
                continue;
            }

            ParsedBlock block = collectBlock(lines, lineNo);
            if (!block.closed) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unclosed {} block.", filename.string(), lineNo + 1, isList ? "List" : "For"));
                break;
            }

            const std::string declaration = std::string(trim_view(std::string_view(trimmedLine).substr(keyword.size(), openBrace - keyword.size())));
            if (isList) {
                if (!validIdentifier(declaration)) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Invalid List name '{}'.", filename.string(), lineNo + 1, declaration));
                    lineNo = block.endLine + 1;
                    continue;
                }

                if (lists.contains(declaration)) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Duplicate List name '{}'.", filename.string(), lineNo + 1, declaration));
                    lineNo = block.endLine + 1;
                    continue;
                }

                std::vector<std::string> values;
                bool invalidEntry = false;
                for (std::size_t itemLineNo : block.bodyLines) {
                    const std::string value = trim(stripConfigComment(lines[itemLineNo]));
                    if (value.empty())
                        continue;

                    if (value.find_first_of("{}") != std::string::npos) {
                        cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: List entries must be one value per line.", filename.string(), itemLineNo + 1));
                        invalidEntry = true;
                        continue;
                    }

                    if (value.find('*') != std::string::npos) {
                        Config globConfig;
                        globConfig.v_inputFiles.push_back(value);
                        std::vector<std::string> matches = expandInputs(globConfig);
                        if (matches.empty()) {
                            cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: List glob '{}' matched no files.", filename.string(), itemLineNo + 1, value));
                            invalidEntry = true;
                            continue;
                        }
                        values.insert(values.end(), matches.begin(), matches.end());
                    } else {
                        values.push_back(value);
                    }
                }

                if (values.empty() && !invalidEntry) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: List '{}' has no values.", filename.string(), lineNo + 1, declaration));
                }
                lists.emplace(declaration, std::move(values));
            } else {
                std::istringstream declarationStream(declaration);
                std::string variable;
                std::string inKeyword;
                std::string listName;
                std::string extra;

                declarationStream >> variable >> inKeyword >> listName;
                bool isValidList = validIdentifier(listName) || listName.find('*') != std::string::npos;
                if (!validIdentifier(variable) || inKeyword != "in" || !isValidList || (declarationStream >> extra)) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Expected For: variable in list {{ .", filename.string(), lineNo + 1));
                    lineNo = block.endLine + 1;
                    continue;
                }

                std::vector<std::string> items;
                std::vector<std::string> globMatches;

                auto list = lists.find(listName);
                if (list != lists.end()) {
                    items = list->second;
                } else if (listName.find('*') != std::string::npos) {
                    Config globConfig;
                    globConfig.v_inputFiles.push_back(listName);
                    globMatches = expandInputs(globConfig);

                    if (globMatches.empty()) {
                        cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: For loop glob '{}' matched no files.", filename.string(), lineNo + 1, listName));
                        lineNo = block.endLine + 1;
                        continue;
                    }
                    items = globMatches;
                } else {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unknown List '{}'. Lists must be declared before use.", filename.string(), lineNo + 1, listName));
                    lineNo = block.endLine + 1;
                    continue;
                }

                bool validBody = true;
                for (std::size_t bodyLineNo : block.bodyLines) {
                    const std::string bodyVisible = stripConfigComment(lines[bodyLineNo]);
                    const std::string bodyTrimmed = trim(bodyVisible);

                    if (bodyTrimmed.starts_with("For:")) {
                        cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Nested For blocks are not supported.", filename.string(), bodyLineNo + 1));
                        validBody = false;
                    }
                }

                if (validBody) {
                    for (const std::string &value : items) {
                        for (std::size_t bodyLineNo : block.bodyLines) {
                            std::string expandedLine;
                            const std::string &sourceLine = lines[bodyLineNo];
                            bool inQuotes = false;

                            for (std::size_t i = 0; i < sourceLine.size();) {
                                if (sourceLine[i] == '"') {
                                    inQuotes = !inQuotes;
                                    expandedLine += sourceLine[i++];
                                    continue;
                                }

                                if (!inQuotes && sourceLine[i] == '#') {
                                    if (i + 1 < sourceLine.size() && sourceLine[i + 1] == '#') {
                                        expandedLine += "##";
                                        i += 2;
                                        continue;
                                    }
                                    expandedLine += sourceLine.substr(i);
                                    break;
                                }

                                if (sourceLine[i] != '$' || i + 1 >= sourceLine.size()) {
                                    expandedLine += sourceLine[i++];
                                    continue;
                                }

                                if (sourceLine[i + 1] == '$') {
                                    expandedLine += '$';
                                    i += 2;
                                    continue;
                                }

                                if (sourceLine[i + 1] != '{') {
                                    expandedLine += sourceLine[i++];
                                    continue;
                                }

                                const std::size_t closeBrace = sourceLine.find('}', i + 2);
                                if (closeBrace == std::string::npos) {
                                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unterminated For placeholder.", filename.string(), bodyLineNo + 1));
                                    validBody = false;
                                    break;
                                }

                                const std::string_view placeholder(sourceLine.data() + i + 2, closeBrace - i - 2);
                                if (placeholder != variable) {
                                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unknown For placeholder '${{{}}}'.", filename.string(), bodyLineNo + 1, placeholder));
                                    validBody = false;
                                    break;
                                }

                                expandedLine += value;
                                i = closeBrace + 1;
                            }
                            if (!validBody)
                                break;

                            expandedLines.push_back(std::move(expandedLine));
                        }
                        if (!validBody)
                            break;
                    }
                }
            }

            lineNo = block.endLine + 1;
            continue;
        }

        expandedLines.push_back(lines[lineNo]);
        blockDepth += configBraceDelta(visibleLine);
        lineNo++;
    }

    std::ostringstream output;
    for (const std::string &expandedLine : expandedLines)
        output << expandedLine << '\n';

    return output.str();
}

int Parser::updateLock() {
    std::map<std::string, LockEntry> updated;

    auto resolveCommit = [](const std::string &url, const std::string &tag, const std::string &specifiedCommit, std::string &commit) -> bool {
        if (!specifiedCommit.empty()) {
            commit = specifiedCommit;
            if ((commit.size() == 40 || commit.size() == 64) &&
                std::ranges::all_of(commit, [](unsigned char c) { return std::isxdigit(c) != 0; }))
                return true;
            hp::printlnCl(std::format("[HelpMake] Error: Invalid Git commit '{}' for '{}'.", commit, url), hp::RED);
            return false;
        }

        std::string refs = "HEAD";
        if (!tag.empty())
            refs = std::format("\"refs/tags/{}*\" \"refs/heads/{}\"", tag, tag);

        auto result = hm::Process::run(std::format("git ls-remote \"{}\" {}", url, refs));
        if (result.exitCode != 0) {
            hp::printlnCl(std::format("[HelpMake] Error: Could not resolve Git ref '{}' from '{}'.", tag.empty() ? "HEAD" : tag, url), hp::RED);
            if (!result.output.empty())
                hp::printlnCl(result.output, hp::RED);
            return false;
        }

        std::istringstream lines(result.output);
        std::string line;
        while (std::getline(lines, line)) {
            std::size_t separator = line.find('\t');
            if (separator == std::string::npos)
                continue;
            std::string ref = line.substr(separator + 1);
            if (ref == "HEAD" || ref == "refs/tags/" + tag + "^{}" || ref == "refs/tags/" + tag || ref == "refs/heads/" + tag) {
                commit = line.substr(0, separator);
                if (ref.ends_with("^{}"))
                    return true;
                if (ref == "HEAD" || ref == "refs/heads/" + tag)
                    return true;
            }
        }
        if (!commit.empty())
            return true;
        hp::printlnCl(std::format("[HelpMake] Error: Git ref '{}' was not found in '{}'.", tag.empty() ? "HEAD" : tag, url), hp::RED);
        return false;
    };

    for (const auto &[url, _] : fetchRoots) {
        std::string commit;
        if (!resolveCommit(url, "", "", commit))
            return 1;
        updated["fetch:" + url] = {url, commit};
    }

    for (const auto &[name, dep] : dependencies) {
        if (dep.git.empty()) {
            hp::printlnCl(std::format("[HelpMake] Error: Cannot lock non-Git dependency '{}'; use a Git source.", name), hp::RED);
            return 1;
        }
        std::string commit;
        if (!resolveCommit(dep.git, dep.tag, dep.commit, commit))
            return 1;
        updated["dependency:" + name] = {dep.git, commit};
    }

    std::filesystem::path lockDir = "build/HelpMake/dep/lock";
    std::filesystem::path lockPath = lockDir / "HelpMake.lock";

    std::error_code ec;
    std::filesystem::create_directories(lockDir, ec);
    if (ec) {
        hp::printlnCl(std::format("[HelpMake] Error: Cannot create lock directory '{}': {}", lockDir.string(), ec.message()), hp::RED);
        return 1;
    }

    if (std::filesystem::exists(lockPath, ec)) {
        auto status = std::filesystem::status(lockPath, ec);
        if (!ec && (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none) {
            std::filesystem::permissions(lockPath, std::filesystem::perms::owner_write,
                                         std::filesystem::perm_options::replace, ec);
            ec.clear();
        }

        std::filesystem::remove_all(lockPath, ec);
        if (ec) {
            hp::printlnCl(std::format("[HelpMake] Error: Existing lockfile '{}' cannot be removed: {}", lockPath.string(), ec.message()), hp::RED);
            hp::printlnCl("  Close any editor or process holding the file, then retry.", hp::YELLOW);
            return 1;
        }
    }

    std::ofstream lockFile(lockPath, std::ios::trunc);
    if (!lockFile) {
        hp::printlnCl(std::format("[HelpMake] Error: Could not write lockfile '{}'.", lockPath.string()), hp::RED);
        return 1;
    }

    lockFile << "# HelpMake lockfile v1\n";
    for (const auto &[key, entry] : updated) {
        const bool fetch = key.rfind("fetch:", 0) == 0;
        const std::string nameOrUrl = fetch ? key.substr(6) : key.substr(11);
        lockFile << (fetch ? "fetch" : "dependency") << '\t' << nameOrUrl << '\t' << entry.url << '\t' << entry.commit << '\n';
    }
    if (!lockFile) {
        hp::printlnCl(std::format("[HelpMake] Error: Failed while writing lockfile '{}'.", lockPath.string()), hp::RED);
        return 1;
    }

    hp::printlnCl(std::format("[HelpMake] Updated '{}'.", lockPath.string()), hp::GREEN);
    return 0;
}

std::vector<FileSection> Parser::splitIntoFileSections(std::istream &in) {
    std::vector<FileSection> sections;
    FileSection current;
    current.startLine = 1;

    std::string line;
    std::size_t lineNo = 0;
    int braceDepth = 0;
    bool inConfig = false;

    while (std::getline(in, line)) {
        ++lineNo;

        line = stripConfigComment(line);

        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        if (!inConfig) {
            if (std::size_t pos = line.find("Config:"); pos != std::string::npos) {
                if (!current.lines.empty() || !current.configName.empty() || sections.empty())
                    sections.push_back(std::move(current));
                current = FileSection{};
                current.startLine = lineNo + 1;

                std::string rest = line.substr(pos + 7);
                std::size_t brace = rest.find('{');
                if (brace == std::string::npos) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Config block missing '{{'", filename.string(), lineNo));
                    continue;
                }

                current.configName = trim(rest.substr(0, brace));
                if (current.configName.empty()) {
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Config name is empty.", filename.string(), lineNo));
                }

                inConfig = true;
                braceDepth = 1;
                continue;
            }
            current.lines.push_back(line);
        } else {
            for (char c : line) {
                if (c == '{')
                    braceDepth++;
                else if (c == '}')
                    braceDepth--;
            }
            if (braceDepth <= 0) {
                sections.push_back(std::move(current));
                current = FileSection{};
                inConfig = false;
                continue;
            }
            current.lines.push_back(line);
        }
    }

    if (inConfig) {
        cfg.v_Errors.push_back(std::format("[HelpMake] Error: Unclosed Config block starting at line {}", current.startLine));
    }

    if (!current.lines.empty() || !current.configName.empty())
        sections.push_back(std::move(current));

    return sections;
}

int Parser::parseSection(const FileSection &section, Config &target, bool isRoot) {

    std::string currentBlock;
    std::size_t lineNo = section.startLine - 1;
    hm::Dependency currentDep;
    TaskConfig currentTask;

    if (!isRoot && cfg.debug)
        hp::printlnCl(std::format("\nFound Config {}:", section.configName), hp::CYAN);

    static constexpr std::array<std::string_view, 43> knownKeys = {
        "Compiler:",
        "Version:",
        "Output:",
        "InputFiles:",
        "Includes:",
        "Flags:",
        "Modules:",
        "Run:",
        "Arguments:",
        "Kind:",
        "Jobs:",
        "PCH:",
        "Gen:",
        "Test:",
        "Subset:",
        "Sanitize:",
        "Strip:",
        "Linker:",
        "Ccache:",
        "Target:",
        "MsConformance:",
        "Run-After:",
        "Run-Before:",
        "Default:",
        "Copy {",
        "InputFiles {",
        "Includes {",
        "Flags {",
        "Fetch {",
        "Modules {",
        "PreBuild {",
        "PostBuild {",
        "Arguments {",
        "Set {",
        "Dependency:",
        "Depends:",
        "Gen {",
        "Subset {",
        "Package {",
        "Sanitize {",
        "PkgConfig {",
        "Config:",
        "Task:",
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 14> blockStarts = {{
        {"InputFiles {", "InputFiles"},
        {"Includes {", "Includes"},
        {"Flags {", "Flags"},
        {"Fetch {", "Fetch"},
        {"Modules {", "Modules"},
        {"PreBuild {", "PreBuild"},
        {"PostBuild {", "PostBuild"},
        {"Arguments {", "Argument"},
        {"Copy {", "Copy"},
        {"Gen {", "Gen"},
        {"Subset {", "Subset"},
        {"Package {", "Package"},
        {"Sanitize {", "Sanitize"},
        {"PkgConfig {", "PkgConfig"},
    }};

    static const std::map<std::string, std::pair<std::string Config::*, bool>> stringFields = {
        {"Compiler:", {&Config::compiler, false}},
        {"Version:", {&Config::version, false}},
        {"Output:", {&Config::output, false}},
        {"PCH:", {&Config::pch, false}},
        {"Run-After:", {&Config::run_afterCmd, false}},
        {"Run-Before:", {&Config::run_beforeCmd, false}},
        {"Target:", {&Config::target, true}},
        {"Linker:", {&Config::linker, true}},
    };

    static const std::map<std::string, bool Config::*> boolFields = {
        {"Ccache:", &Config::ccache},
        {"Strip:", &Config::strip},
        {"MsConformance:", &Config::msConformance},
    };

    auto appendSubset = [&](Config &c_target, const std::string &rawValue, std::size_t c_lineNo) {
        std::string path = rawValue;
        std::string subsetTarget;

        if (std::size_t arrow = rawValue.find("->"); arrow != std::string::npos) {
            path = trim(rawValue.substr(0, arrow));
            subsetTarget = trim(rawValue.substr(arrow + 2));

            if (subsetTarget.empty()) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Subset missing target after '->' in '{}'", filename.string(), c_lineNo, rawValue));
                return;
            }
        } else {
            path = trim(path);
        }

        if (path.empty() || !std::filesystem::exists(path)) {
            cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Subset '{}' is not a recognized path", filename.string(), c_lineNo, path));
            return;
        }

        c_target.v_Subsets.push_back({path, subsetTarget});
        debugField("Subset", subsetTarget.empty() ? path : std::format("{} -> {}", path, subsetTarget), section.configName);
    };

    for (const auto &e_line : section.lines) {
        ++lineNo;

        hm::PlatformLine pl;
        std::string_view line = e_line;
        bool skipLine = false;
        bool isConditional = false;

        while (true) {
            pl = hm::stripPlatformPrefix(line, target.compiler.empty() ? cfg.compiler : target.compiler);
            if (!pl.conditional) {
                break;
            }

            if (!pl.matches) {
                skipLine = true;
                break;
            }
            isConditional = true;
            line = pl.body;
        }

        if (skipLine)
            continue;

        if (trim_view(line).empty())
            continue;

        if (currentBlock.empty() && !isDependencySet && !isTaskSet) {
            std::string_view probe = trim_view(line);
            if (!probe.empty() && std::isalpha(static_cast<unsigned char>(probe.front()))) {
                for (auto key : knownKeys)
                    parseTypos(lineNo, filename, line, key);
            }
        }

        if (!currentBlock.empty()) {
            if (trim_view(line) == "}") {
                currentBlock.clear();
                continue;
            }
            std::string value = cfg.var.parseVar(std::string(trim_view(line)), cfg.v_Errors);
            if (value.empty())
                continue;

            if (currentBlock == "InputFiles")
                appendInputFiles(target, value);
            else if (currentBlock == "Includes")
                appendIncludes(target, value);
            else if (currentBlock == "Flags")
                appendFlags(target, value);
            else if (currentBlock == "Fetch") {
                if (cfg.check)
                    continue;
                std::string path = processGithubEntry(value);
                if (!path.empty()) {
                    target.flags += std::format(" -I{}", path);
                    target.v_Github.push_back(std::format("{} -> {}", value.substr(0, value.find("->")), path));
                }
            } else if (currentBlock == "Modules")
                appendModules(target, value);
            else if (currentBlock == "PreBuild")
                appendPreBuild(target, value);
            else if (currentBlock == "PostBuild")
                appendPostBuild(target, value);
            else if (currentBlock == "Copy")
                target.v_Copy.push_back(value);
            else if (currentBlock == "Gen")
                target.v_Gens.push_back(value);
            else if (currentBlock == "Argument")
                parseArgument(target, value);
            else if (currentBlock == "Subset")
                appendSubset(target, value, lineNo);
            else if (currentBlock == "Package")
                appendPackage(target, value);
            else if (currentBlock == "Sanitize")
                appendSanitize(target, value);
            else if (currentBlock == "PkgConfig") {
                target.v_PkgConfig.push_back(value);
                debugField("PkgConfig", value);
            }

            continue;
        }

        bool blockMatched = false;
        for (const auto &[pat, name] : blockStarts) {
            if (line.find(pat) != std::string_view::npos) {
                currentBlock = std::string(name);
                blockMatched = true;
                break;
            }
        }
        if (blockMatched) {
            if (line.find("}") != std::string_view::npos)
                currentBlock.clear();
            continue;
        }

        if (isTaskSet) {
            if (line.find("}") != std::string_view::npos) {
                target.v_Tasks.push_back(currentTask);
                tasks[currentTask.name] = currentTask;
                debugField("Task saved", currentTask.name);
                currentTask = TaskConfig{};
                isTaskSet = false;
                continue;
            }

            if (auto checksValue = fieldValue(line, "Check:"); checksValue) {
                for (const auto &f : splitArgs(*checksValue))
                    currentTask.checks.push_back(f);
                debugField("Task Check", *checksValue);
            } else if (auto GenValue = fieldValue(line, "Generate:"); GenValue) {
                currentTask.output = *GenValue;
                debugField("Task Generate", *GenValue);
            } else if (auto DependsValue = fieldValue(line, "Depends:"); DependsValue) {
                for (const auto &f : splitArgs(*DependsValue))
                    target.v_Depends.push_back(f);
                debugField("Task Depends", *DependsValue);
            } else {
                std::string cmd = std::string(trim_view(line));
                if (!cmd.empty())
                    currentTask.commands.push_back(cmd);
                debugField("Task Command", cmd);
            }
            continue;
        }

        if (isDependencySet) {
            if (line.find("}") != std::string_view::npos) {
                dependencies[currentDep.name] = currentDep;
                debugField("Dependency saved", currentDep.name, "", true);
                currentDep = hm::Dependency{};
                isDependencySet = false;
                continue;
            }

            if (auto gitValue = fieldValue(line, "Git:"); gitValue) {
                currentDep.git = *gitValue;
                debugField("Dependency Git", *gitValue);
            } else if (auto urlValue = fieldValue(line, "Url:"); urlValue) {
                currentDep.url = *urlValue;
                debugField("Dependency Url", *urlValue);
            } else if (auto pathValue = fieldValue(line, "Path:"); pathValue) {
                currentDep.path = *pathValue;
                debugField("Dependency Path", *pathValue);
            } else if (auto tagValue = fieldValue(line, "Tag:"); tagValue) {
                currentDep.tag = *tagValue;
                debugField("Dependency Tag", *tagValue);
            } else if (auto commitValue = fieldValue(line, "Commit:"); commitValue) {
                currentDep.commit = *commitValue;
                debugField("Dependency Commit", *commitValue);
            } else if (auto hashValue = fieldValue(line, "Hash:"); hashValue) {
                currentDep.hash = *hashValue;
                debugField("Dependency Hash", *hashValue);
            } else if (auto buildValue = fieldValue(line, "Build:"); buildValue) {
                currentDep.builds.push_back(*buildValue);
                debugField("Dependency Build", *buildValue);
            } else if (auto includeValue = fieldValue(line, "Include:"); includeValue) {
                currentDep.includes.push_back(*includeValue);
                debugField("Dependency Include", *includeValue);
            } else if (auto linkValue = fieldValue(line, "Link:"); linkValue) {
                currentDep.links.push_back(*linkValue);
                debugField("Dependency Link", *linkValue);
            } else if (auto linkDirValue = fieldValue(line, "LinkDir:"); linkDirValue) {
                currentDep.linkDirs.push_back(*linkDirValue);
                debugField("Dependency LinkDir", *linkDirValue);
            } else if (auto linkFlagsValue = fieldValue(line, "LinkFlags:"); linkFlagsValue) {
                currentDep.linkFlags.push_back(*linkFlagsValue);
                debugField("Dependency LinkFlags", *linkFlagsValue);
            } else if (auto dependencyNamesValue = fieldValue(line, "Depends:"); dependencyNamesValue) {
                std::string cleaned;
                for (char c : *dependencyNamesValue)
                    cleaned += (c == ',') ? ' ' : c;
                for (const auto &depName : splitArgs(cleaned))
                    if (!depName.empty())
                        currentDep.depends.push_back(depName);
                debugField("Dependency Depends", cleaned);
            }

            continue;
        }

        if (line.find("Dependency:") != std::string_view::npos) {
            if (!isRoot) {
                cfg.v_Errors.push_back(std::format(
                    "[HelpMake] Error: {}:{}: Dependency blocks are only valid at the root level",
                    filename.string(), lineNo));
                continue;
            }
            std::size_t colon = line.find(":");
            std::size_t brace = line.find("{");
            if (colon == std::string_view::npos || brace == std::string_view::npos || brace < colon) {
                cfg.v_Errors.push_back(std::format(
                    "[HelpMake] Error: {}:{}: Malformed Dependency line: '{}'",
                    filename.string(), lineNo, line));
                continue;
            }
            std::string_view name = trim_view(line.substr(colon + 1, brace - colon - 1));
            if (name.empty()) {
                cfg.v_Errors.push_back(std::format(
                    "[HelpMake] Error: {}:{}: Dependency name is empty",
                    filename.string(), lineNo));
                continue;
            }
            currentDep = hm::Dependency{};
            currentDep.name = name;
            isDependencySet = true;
            debugField("Dependency", name);
            continue;
        }

        if (line.find("Task:") != std::string::npos) {
            std::size_t colon = line.find(":");
            std::size_t brace = line.find("{");
            if (colon == std::string_view::npos || brace == std::string_view::npos || brace < colon) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Malformed Task line: '{}'", filename.string(), lineNo, line));
                continue;
            }

            std::string_view name = trim_view(line.substr(colon + 1, brace - colon - 1));
            if (name.empty()) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Task name is empty", filename.string(), lineNo));
                continue;
            }

            currentTask = TaskConfig{};
            currentTask.name = std::string(name);
            isTaskSet = true;
            debugField("Task", name);
            continue;
        }

        if (auto argumentsValue = fieldValue(line, "Arguments:"); argumentsValue) {
            parseArgument(target, *argumentsValue);
            continue;
        }

        bool fieldMatched = false;

        for (const auto &[key, field] : stringFields) {
            if (auto value = fieldValue(line, key); value) {
                const auto [member, alwaysOverwrite] = field;
                if (alwaysOverwrite || (target.*member).empty() || isConditional)
                    target.*member = *value;

                debugField(key.substr(0, key.size() - 1), target.*member, section.configName);
                fieldMatched = true;
                break;
            }
        }
        if (fieldMatched)
            continue;

        for (const auto &[key, member] : boolFields) {
            if (auto value = fieldValue(line, key); value) {
                const std::string label = key.substr(0, key.size() - 1);
                const std::string lowered = to_lower(*value);

                if (lowered == "true" || lowered == "false") {
                    target.*member = lowered == "true";
                    debugField(label, target.*member, section.configName);
                } else {
                    std::string hint;
                    if (is_typo(*value, "true"))
                        hint = " Did you mean true ?";
                    else if (is_typo(*value, "false"))
                        hint = " Did you mean false ?";
                    cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Unknown {} value '{}'.{}", filename.string(), lineNo, label, *value, hint));
                }
                fieldMatched = true;
                break;
            }
        }
        if (fieldMatched)
            continue;

        if (auto flagsValue = fieldValue(line, "Flags:"); flagsValue) {
            appendFlags(target, *flagsValue);
            debugField("Flags", *flagsValue, section.configName);
        } else if (auto inputFilesValue = fieldValue(line, "InputFiles:"); inputFilesValue) {
            appendInputFiles(target, *inputFilesValue);
        } else if (auto includesValue = fieldValue(line, "Includes:"); includesValue) {
            target.includes += (target.includes.empty() ? "" : " ") + *includesValue;
            appendIncludes(target, *includesValue);
        } else if (line.find("Run:") != std::string_view::npos) {
            target.run = true;
            debugField("Run", "true", section.configName);
        } else if (auto kindValue = fieldValue(line, "Kind:"); kindValue) {
            setKind(target, *kindValue, lineNo);
            debugField("Kind", target.kind, section.configName);
        } else if (auto jobsValue = fieldValue(line, "Jobs:"); jobsValue) {
            setJobs(target, *jobsValue, lineNo);
            debugField("Jobs", target.jobs, section.configName);
        } else if (auto modulesValue = fieldValue(line, "Modules:"); modulesValue) {
            appendModules(target, *modulesValue);
        } else if (auto generatorValue = fieldValue(line, "Gen:"); generatorValue) {
            target.v_Gens.push_back(*generatorValue);
            debugField("Generator", *generatorValue);
        } else if (auto SanitizeValue = fieldValue(line, "Sanitize:"); SanitizeValue) {
            if (!target.sanitize.empty())
                target.sanitize += " ";
            target.sanitize += *SanitizeValue;
            target.v_Sanitize.push_back(*SanitizeValue);
            debugField("Sanitize", *SanitizeValue, section.configName);
        } else if (auto SubsetsValue = fieldValue(line, "Subset:"); SubsetsValue) {
            appendSubset(target, *SubsetsValue, lineNo);
            debugField("Subset", *SubsetsValue, section.configName);
        } else if (auto testValue = fieldValue(line, "Test:"); testValue) {
            if (isRoot) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: 'Test:' is only valid inside a Config block", filename.string(), lineNo));
                continue;
            }

            std::string val = to_lower(trim(*testValue));

            if (val == "true" || val == "1")
                target.test = true;
            else if (val == "false" || val == "0")
                target.test = false;
            else {
                cfg.v_Info[std::format("{} Warning: Unknown value '{}' for Test:, defaulting to false", filename.string(), val)] = hp::YELLOW;
                target.test = false;
            }

            debugField("Test", target.test, section.configName);
        } else if (auto defaultValue = fieldValue(line, "Default:"); defaultValue) {
            if (isRoot) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: 'Default:' is only valid inside a Config block", filename.string(), lineNo));
                continue;
            }

            std::string val = to_lower(trim(*defaultValue));

            if (val == "true" || val == "1") {
                for (const auto &[existingName, existingCfg] : configs) {
                    if (existingCfg.isDefault && existingName != section.configName) {
                        cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Multiple default configs defined ('{}' and '{}').", filename.string(), lineNo, existingName, section.configName));
                        break;
                    }
                }
                target.isDefault = true;
            } else if (val == "false" || val == "0") {
                target.isDefault = false;
            } else {
                cfg.v_Info[std::format("{} Warning: Unknown value '{}' for Default:, defaulting to false", filename.string(), val)] = hp::YELLOW;
                target.isDefault = false;
            }

            debugField("Default", target.isDefault, section.configName);
        } else if (auto configDependenciesValue = fieldValue(line, "Depends:"); configDependenciesValue) {
            std::string cleaned;
            for (char c : *configDependenciesValue)
                cleaned += (c == ',') ? ' ' : c;
            for (const auto &name : splitArgs(cleaned))
                if (!name.empty())
                    target.v_Depends.push_back(name);
            debugField("Depends", cleaned, section.configName);
        } else if (line.find("Set {") != std::string_view::npos) {
            isVarSet = true;
        } else if (line.find("}") != std::string_view::npos && isVarSet) {
            isVarSet = false;
        } else if (isVarSet) {
            std::size_t pos = line.find_first_of(":=");
            if (pos == std::string_view::npos) {
                cfg.v_Errors.push_back(std::format("[HelpMake] Error: {}:{}: Missing ':' or '=' in '{}'", filename.string(), lineNo, line));
                continue;
            }
            std::string key = std::string(trim_view(line.substr(0, pos)));
            if (key.empty())
                continue;
            if (auto it = cfg.v_Vars.find(key); it != cfg.v_Vars.end()) {
                target.var.defineVar(key, it->second);
                continue;
            }
            std::string value = target.var.parseVar(std::string(trim_view(line.substr(pos + 1))), cfg.v_Errors);
            target.var.defineVar(key, value);
        }
    }
    return 0;
}

void Parser::setDependencies(const std::map<std::string, hm::Dependency> &deps) {
    for (const auto &[name, d] : deps) {
        if (!dependencies.contains(name))
            dependencies[name] = d;
    }
}

int Parser::autoDetectConfig(Config &c, const std::string &tag, bool allowAutoInputs) {
    if (!c.autoDetect && !c.forceAuto)
        return 0;

    if (c.v_inputFiles.empty()) {
        if (!allowAutoInputs)
            return 0;

        if (c.compiler.empty()) {
            if (autoCompiler(c, tag) != 0)
                return 1;
            c.v_inputFiles.clear();
        }

        if (autoInputFiles(c, tag) != 0)
            return 1;
    }

    if (c.compiler.empty() && autoCompiler(c, tag) != 0)
        return 1;
    if (c.version.empty() && autoVersion(c, tag) != 0)
        return 1;
    if (c.v_Modules.empty() && autoModules(c, tag) != 0)
        return 1;
    if (c.includeFiles.empty() && autoIncludes(c, tag) != 0)
        return 1;
    if (autoLinkFlags(c, tag) != 0)
        return 1;
    if (c.kind.empty() && autoKind(c, tag) != 0)
        return 1;
    if (c.output.empty() && autoOutput(c, tag) != 0)
        return 1;

    normalizeOutput(c);
    return 0;
}
