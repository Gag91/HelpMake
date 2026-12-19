#include "hm/parser/parser.hpp"

void Parser::parseTypos(std::size_t num, std::filesystem::path file_name, std::string_view line, std::string_view expected) {
    std::string_view trimmed = trim_view(line);
    if (trimmed.empty())
        return;

    std::string_view token = trimmed;
    if (std::size_t colon = trimmed.find(':'); colon != std::string_view::npos) {
        token = trimmed.substr(0, colon + 1);
    } else if (std::size_t brace = trimmed.find('{'); brace != std::string_view::npos) {
        token = trim_view(trimmed.substr(0, brace + 1));
    }

    std::string_view display = expected;
    if (display.ends_with(':'))
        display.remove_suffix(1);
    else if (display.ends_with('{'))
        display = trim_view(display.substr(0, display.size() - 1));

    if (is_typo(token, expected)) {
        cfg.v_Errors.push_back(std::format("\n[HelpMake] Error: {}:{}: Found '{}'. Did you mean '{}'?", file_name.string(), num, token, display));
    }
}