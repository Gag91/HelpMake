#include "hm/parser/parser.hpp"

std::optional<std::string> Parser::needsRebuild(const std::string &src, const std::string &obj, bool rebuild) {
    if (!std::filesystem::exists(src)) {
        hp::printlnCl(std::format("[HelpMake] Error: source file not found: {}", src), hp::RED);
        exit(EXIT_FAILURE);
    }

    if (rebuild)
        return "forced rebuild";

    if (!std::filesystem::exists(obj))
        return "missing object";

    auto srcTime = std::filesystem::last_write_time(src);
    auto objTime = std::filesystem::last_write_time(obj);

    if (srcTime > objTime)
        return "source newer";

    std::ifstream depFile(std::filesystem::path(obj).replace_filename(std::filesystem::path(obj).stem().string() + ".d").generic_string());
    if (!depFile.is_open())
        return "missing .d file";

    std::string line;
    auto depTime = (std::filesystem::file_time_type::min)();

    while (std::getline(depFile, line)) {
        std::istringstream iss(line);
        std::string depFilePath;
        while (iss >> depFilePath) {
            if (depFilePath.find(":") != std::string::npos || depFilePath == "\\" || (depFilePath.length() <= 2 && depFilePath.back() == '\\'))
                continue;
            if (depFilePath == "CXX_IMPORTS" || depFilePath == "+=")
                continue;
            if (depFilePath.find(".c++-module") != std::string::npos)
                continue;

            if (!std::filesystem::exists(depFilePath))
                return std::format("missing '{}'", depFilePath);

            depTime = std::filesystem::last_write_time(depFilePath);
            if (depTime > objTime)
                return std::format("'{}' newer", depFilePath);

            v_DepFiles.push_back(depFilePath);
        }
    }

    return std::nullopt;
}