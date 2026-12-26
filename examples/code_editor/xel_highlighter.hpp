#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace code_editor
{
enum class TokenKind
{
    Keyword,
    Builtin,
    String,
    Number,
    Comment,
    Operator,
};

struct TokenSpan
{
    std::size_t start = 0;
    std::size_t end = 0;
    TokenKind kind = TokenKind::Keyword;
};

// 旧 XEL 关键字表：语法块与关键字表分离 后续换新语法只改这里
bool is_xel_keyword(std::string_view word);
bool is_xel_builtin(std::string_view word);
std::vector<TokenSpan> highlight_xel_line(std::string_view line);
} // namespace code_editor
