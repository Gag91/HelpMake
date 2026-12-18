#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "hm/config.hpp"

inline bool matchesGlob(std::string_view pattern, std::string_view path) {
    if (pattern.starts_with("./"))
        pattern.remove_prefix(2);

    if (path.starts_with("./"))
        path.remove_prefix(2);

    auto match = [&](auto &&self, std::size_t patternPos, std::size_t pathPos) -> bool {
        if (patternPos == pattern.size())
            return pathPos == path.size();

        if (pattern[patternPos] == '*') {
            const bool recursive = patternPos + 1 < pattern.size() && pattern[patternPos + 1] == '*';
            const std::size_t nextPatternPos = patternPos + (recursive ? 2 : 1);

            if (recursive && nextPatternPos < pattern.size() && pattern[nextPatternPos] == '/' &&
                self(self, nextPatternPos + 1, pathPos))
                return true;

            for (std::size_t nextPathPos = pathPos; nextPathPos <= path.size(); ++nextPathPos) {
                if (!recursive && nextPathPos > pathPos && path[nextPathPos - 1] == '/')
                    break;

                if (self(self, nextPatternPos, nextPathPos))
                    return true;
            }
            return false;
        }

        return pathPos < path.size() && pattern[patternPos] == path[pathPos] &&
               self(self, patternPos + 1, pathPos + 1);
    };

    return match(match, 0, 0);
}

inline std::vector<std::string> expandInputs(const Config &c) {
    std::vector<std::string> expanded;

    for (const auto &entry : c.v_inputFiles) {
        bool hasRecursive = entry.find("**") != std::string::npos;
        bool hasGlob = entry.find('*') != std::string::npos;
        std::string pattern = entry;
        std::replace(pattern.begin(), pattern.end(), '\\', '/');

        if (hasRecursive) {
            std::size_t starPos = entry.find("**");
            std::filesystem::path folder = entry.substr(0, starPos);
            if (folder.empty())
                folder = ".";

            std::string extension = std::filesystem::path(entry).extension().string();

            if (std::filesystem::exists(folder)) {
                for (const auto &f : std::filesystem::recursive_directory_iterator(folder)) {
                    if (!f.is_regular_file())
                        continue;
                    if (!extension.empty() && f.path().extension() != extension)
                        continue;
                    if (!matchesGlob(pattern, f.path().generic_string()))
                        continue;
                    expanded.push_back(f.path().generic_string());
                }
            }
        } else if (hasGlob) {
            std::filesystem::path p(entry);
            std::string dir = p.parent_path().string();
            if (dir.empty())
                dir = ".";

            std::string extension = p.extension().string();
            if (std::filesystem::exists(dir)) {
                for (const auto &f : std::filesystem::directory_iterator(dir)) {
                    if (!f.is_regular_file())
                        continue;
                    if (!extension.empty() && f.path().extension() != extension)
                        continue;
                    if (!matchesGlob(pattern, f.path().generic_string()))
                        continue;
                    expanded.push_back(f.path().generic_string());
                }
            }
        } else {
            expanded.push_back(entry);
        }
    }

    for (const auto &m : c.v_Modules)
        expanded.push_back(m);

    std::sort(expanded.begin(), expanded.end());
    expanded.erase(std::unique(expanded.begin(), expanded.end()), expanded.end());

    return expanded;
}