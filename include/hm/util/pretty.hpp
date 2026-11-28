#pragma once

#include "hp/colors/color.hpp"

namespace hp {
    inline void print_segments() {}
    template <typename... Rest>
    void print_segments(Color c, std::string_view text, Rest &&...rest) {
        std::cout << getColorCode(c) << text;
        print_segments(std::forward<Rest>(rest)...);
    }
} // namespace hp

inline void print_branch_line(bool isLast) {
    std::cout << hp::getColorCode(hp::BRIGHT_BLACK)
              << "  " << (isLast ? "└─ " : "├─ ")
              << hp::getColorCode(hp::RESET) << '\n';
}

template <typename... Args>
void print_branch_line(bool isLast, Args &&...args) {
    std::cout << hp::getColorCode(hp::BRIGHT_BLACK)
              << "  " << (isLast ? "└─ " : "├─ ");
    hp::print_segments(std::forward<Args>(args)...);
    std::cout << hp::getColorCode(hp::RESET) << '\n';
}

inline void print_section(std::string_view name, hp::Color color = hp::CYAN) {
    std::cout << '\n'
              << hp::getColorCode(hp::YELLOW) << "[HelpMake] "
              << hp::getColorCode(color) << name
              << hp::getColorCode(hp::RESET) << '\n';
}