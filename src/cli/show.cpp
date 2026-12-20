#include "hm/cli/cli.hpp"
#include "hm/parser/parser.hpp"
#include "hp/colors/color.hpp"

#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace hm::cli {

    struct TreeNode {
        std::string label;
        std::string value;
        hp::Color valueColor = hp::WHITE;
        std::vector<std::pair<std::string, std::string>> children;
    };

    static void printTree(const std::vector<TreeNode> &nodes, const std::string &prefix = "") {
        const std::string dim = hp::getColorCode(hp::BRIGHT_BLACK);
        const std::string reset = hp::getColorCode(hp::RESET);

        for (std::size_t i = 0; i < nodes.size(); ++i) {
            bool isLast = (i == nodes.size() - 1);
            const auto &node = nodes[i];
            std::string branch = isLast ? "└─ " : "├─ ";

            if (node.children.empty()) {
                std::cout << prefix << dim << branch
                          << std::left << std::setw(13) << (node.label + ":")
                          << hp::getColorCode(node.valueColor) << node.value
                          << reset << "\n";
            } else {
                std::cout << prefix << dim << branch
                          << hp::getColorCode(hp::CYAN) << node.label
                          << dim << "  (" << node.children.size() << ")"
                          << reset << "\n";

                std::string childPrefix = prefix + dim + (isLast ? "   " : "│  ") + reset;
                for (std::size_t j = 0; j < node.children.size(); ++j) {
                    bool childLast = (j == node.children.size() - 1);
                    std::string childBranch = childLast ? "└─ " : "├─ ";
                    const auto &[k, v] = node.children[j];

                    if (k.empty()) {
                        std::cout << childPrefix << dim << childBranch
                                  << hp::getColorCode(hp::WHITE) << v << reset << "\n";
                    } else {
                        std::cout << childPrefix << dim << childBranch
                                  << std::left << std::setw(13) << (k + ":")
                                  << hp::getColorCode(hp::WHITE) << v << reset << "\n";
                    }
                }
            }
        }
    }

    static std::vector<TreeNode> buildConfigNodes(const Config &c, bool isRoot) {
        std::vector<TreeNode> nodes;

        auto addScalar = [&](const std::string &label, const std::string &val, hp::Color col = hp::WHITE) {
            if (!val.empty())
                nodes.push_back({label, val, col, {}});
        };

        auto addBool = [&](const std::string &label, bool val) {
            if (val)
                nodes.push_back({label, "true", hp::GREEN, {}});
        };

        auto addList = [&](const std::string &label, const std::vector<std::string> &items) {
            if (items.empty())
                return;
            std::vector<std::pair<std::string, std::string>> children;
            children.reserve(items.size());
            for (const auto &item : items)
                children.emplace_back("", item);
            nodes.push_back({label, "", hp::WHITE, std::move(children)});
        };

        if (!isRoot)
            addBool("Test", c.test);

        addScalar("Compiler", c.compiler);
        addScalar("Version", c.version);
        addScalar("Output", c.output, hp::BRIGHT_CYAN);

        if (!c.kind.empty() && c.kind != "executable")
            addScalar("Kind", c.kind);

        addScalar("Target", c.target);
        addScalar("Linker", c.linker);
        addScalar("PCH", c.pch);
        addScalar("Sanitize", c.sanitize);
        addScalar("Run-Before", c.run_beforeCmd);
        addScalar("Run-After", c.run_afterCmd);

        addBool("Run", c.run);
        addBool("Strip", c.strip);
        addBool("Ccache", c.ccache);
        addBool("Conformance", c.msConformance);

        if (c.jobs > 0)
            addScalar("Jobs", std::to_string(c.jobs));

        auto vars = c.var;
        if (!vars.getVariables().empty()) {
            std::vector<std::pair<std::string, std::string>> children;
            for (const auto &[k, v] : vars.getVariables())
                children.emplace_back(k, v);
            nodes.push_back({"Variables", "", hp::WHITE, std::move(children)});
        }

        if (!c.v_Subsets.empty()) {
            std::vector<std::string> subs;
            for (const auto &s : c.v_Subsets)
                subs.push_back(s.target.empty() ? s.path : (s.path + " -> " + s.target));
            addList("Subsets", subs);
        }

        addList("InputFiles", c.v_inputFiles);
        addList("Includes", c.includeFiles);
        addList("Flags", c.v_Flags);
        addList("Modules", c.v_Modules);
        addList("PkgConfig", c.v_PkgConfig);
        addList("Depends", c.v_Depends);
        addList("PreBuild", c.v_Precmd);
        addList("PostBuild", c.v_Postcmd);

        if (isRoot)
            addList("Fetch", c.v_Github);

        addList("Copy", c.v_Copy);
        addList("Gen", c.v_Gens);

        if (!c.v_Tasks.empty()) {
            std::vector<std::string> taskList;
            for (const auto &t : c.v_Tasks)
                taskList.push_back(t.output.empty() ? t.name : (t.name + " -> " + t.output));
            addList("Tasks", taskList);
        }

        if (!c.v_Packages.empty()) {
            std::vector<std::string> pkgList;
            for (const auto &p : c.v_Packages)
                pkgList.push_back(p.output);
            addList("Packages", pkgList);
        }

        return nodes;
    }

    int show(const std::filesystem::path &filename, Config &config) {
        Parser parser(filename, config);
        if (parser.parse() != 0)
            return 1;

        const std::string cyan = hp::getColorCode(hp::CYAN);
        const std::string yellow = hp::getColorCode(hp::YELLOW);
        const std::string dim = hp::getColorCode(hp::BRIGHT_BLACK);
        const std::string reset = hp::getColorCode(hp::RESET);

        const Config &root = parser.getConfig();
        auto rootNodes = buildConfigNodes(root, true);
        if (!rootNodes.empty()) {
            std::cout << cyan << "[HelpMake] Root" << reset << "\n";
            printTree(rootNodes, "  ");
            std::cout << "\n";
        }

        if (!parser.dependencies.empty()) {
            std::cout << cyan << "[HelpMake] Dependencies" << dim << "  (" << parser.dependencies.size() << ")" << reset << "\n";
            std::size_t depIdx = 0;
            for (const auto &[name, dep] : parser.dependencies) {
                bool isLastDep = (++depIdx == parser.dependencies.size());
                std::cout << "  " << dim << (isLastDep ? "└─ " : "├─ ") << yellow << name << reset << "\n";

                std::vector<TreeNode> depNodes;
                auto addDepScalar = [&](const std::string &l, const std::string &v) {
                    if (!v.empty())
                        depNodes.push_back({l, v, hp::WHITE, {}});
                };
                auto addDepList = [&](const std::string &l, const std::vector<std::string> &items) {
                    if (items.empty())
                        return;
                    std::vector<std::pair<std::string, std::string>> ch;
                    for (const auto &it : items)
                        ch.emplace_back("", it);
                    depNodes.push_back({l, "", hp::WHITE, std::move(ch)});
                };

                addDepScalar("Git", dep.git);
                addDepScalar("Url", dep.url);
                addDepScalar("Tag", dep.tag);
                addDepScalar("Hash", dep.hash);
                addDepScalar("Path", dep.path);
                addDepScalar("Commit", dep.commit);
                addDepList("Builds", dep.builds);
                addDepList("Includes", dep.includes);
                addDepList("Links", dep.links);
                addDepList("LinkDirs", dep.linkDirs);
                addDepList("LinkFlags", dep.linkFlags);
                addDepList("Depends", dep.depends);

                printTree(depNodes, isLastDep ? "     " : ("  " + dim + "│  " + reset));
            }
            std::cout << "\n";
        }

        const auto &configs = parser.getConfigs();
        if (configs.empty())
            return 0;

        std::cout << cyan << "[HelpMake] Configs" << dim << "  (" << configs.size() << ")" << reset << "\n";
        std::size_t cfgIdx = 0;
        for (const auto &[name, c] : configs) {
            bool isLastCfg = (++cfgIdx == configs.size());
            std::cout << "  " << dim << (isLastCfg ? "└─ " : "├─ ") << yellow << name << reset << "\n";
            auto cfgNodes = buildConfigNodes(c, false);
            printTree(cfgNodes, isLastCfg ? "     " : ("  " + dim + "│  " + reset));
        }

        return 0;
    }

} // namespace hm::cli