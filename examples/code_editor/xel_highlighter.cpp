#include "xel_highlighter.hpp"

#include <array>
#include <cctype>

namespace code_editor
{
namespace
{
constexpr std::array<std::string_view, 16> kOldKeywords = {
    "and", "class", "else", "false", "for", "fun", "if", "nil",
    "or", "print", "return", "super", "this", "true", "var", "while",
};

bool is_ident_start(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

bool is_ident_char(unsigned char c)
{
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

bool is_digit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

bool is_operator(unsigned char c)
{
    switch (c) {
        case '+': case '-': case '*': case '/': case '%':
        case '=': case '<': case '>': case '!':
        case ';': case '(': case ')': case '{': case '}':
        case '[': case ']': case ',': case '.':
            return true;
        default:
            return false;
    }
}
} // namespace

bool is_xel_keyword(std::string_view word)
{
    for (const std::string_view keyword : kOldKeywords) {
        if (keyword == word) return true;
    }
    return false;
}

bool is_xel_builtin(std::string_view word)
{
    return word == "clock";
}

std::vector<TokenSpan> highlight_xel_line(std::string_view line)
{
    std::vector<TokenSpan> spans;
    const std::size_t n = line.size();
    std::size_t i = 0;
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        // 单行注释直接吞到行尾
        if (c == '/' && i + 1 < n && line[i + 1] == '/') {
            spans.push_back({i, n, TokenKind::Comment});
            break;
        }
        if (c == '"') {
            std::size_t j = i + 1;
            while (j < n) {
                if (line[j] == '\\' && j + 1 < n) {
                    j += 2;
                    continue;
                }
                if (line[j] == '"') {
                    ++j;
                    break;
                }
                ++j;
            }
            spans.push_back({i, j, TokenKind::String});
            i = j;
            continue;
        }
        if (is_digit(c)) {
            std::size_t j = i + 1;
            while (j < n && is_digit(static_cast<unsigned char>(line[j]))) ++j;
            if (j + 1 < n && line[j] == '.' &&
                is_digit(static_cast<unsigned char>(line[j + 1]))) {
                ++j;
                while (j < n && is_digit(static_cast<unsigned char>(line[j]))) ++j;
            }
            spans.push_back({i, j, TokenKind::Number});
            i = j;
            continue;
        }
        if (is_ident_start(c)) {
            std::size_t j = i + 1;
            while (j < n && is_ident_char(static_cast<unsigned char>(line[j]))) ++j;
            const std::string_view word = line.substr(i, j - i);
            if (is_xel_keyword(word)) {
                spans.push_back({i, j, TokenKind::Keyword});
            } else if (is_xel_builtin(word)) {
                spans.push_back({i, j, TokenKind::Builtin});
            }
            i = j;
            continue;
        }
        if (is_operator(c)) {
            spans.push_back({i, i + 1, TokenKind::Operator});
            ++i;
            continue;
        }
        ++i;
    }
    return spans;
}
} // namespace code_editor
