#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace md
{
enum InlineFlag : std::uint8_t
{
    kInlineBold = 1u << 0,
    kInlineItalic = 1u << 1,
    kInlineCode = 1u << 2,
    kInlineStrike = 1u << 3,
    kInlineLink = 1u << 4,
    kInlineImage = 1u << 5,
    kInlineBreak = 1u << 6,
};

struct Inline
{
    std::string text;
    std::string url;
    std::uint8_t flags = 0;
};

struct ListItem
{
    int indent = 0;
    bool ordered = false;
    int number = 0;
    bool task = false;
    bool checked = false;
    std::vector<Inline> inlines;
};

struct TableCell
{
    std::vector<Inline> inlines;
};

enum class BlockKind
{
    Heading,
    Paragraph,
    CodeBlock,
    BlockQuote,
    List,
    Rule,
    Table,
};

struct Block
{
    BlockKind kind = BlockKind::Paragraph;
    int level = 1;
    std::vector<Inline> inlines;
    std::string code;
    std::string language;
    std::vector<ListItem> items;
    // Table：行 -> 列；align 0=left 1=center 2=right
    std::vector<std::vector<TableCell>> table_rows;
    std::vector<int> table_align;
    std::vector<Block> children;
};

struct Document
{
    std::vector<Block> blocks;
};

Document parse_markdown(std::string_view text);
const char* sample_markdown();
} // namespace md
