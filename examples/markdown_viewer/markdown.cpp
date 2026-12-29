#include "markdown.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace md
{
namespace
{
constexpr const char* kSampleMarkdown =
R"MD(# XEL Markdown Viewer

A small Markdown renderer for **cosine**, drawn with `FontAtlas` + `DrawList` + `ScrollView`.

这是一段中英文混排的测试段落 用来检查实际字形宽度折行 长段落会自动换行 不需要手动插入换行符 支持 CJK 标点 和 English words mixed together.

## Inline styles

- **Bold text** and *italic text* and ~~strike text~~
- Inline `code span` and [a link](https://example.com)
- Escaped \*stars\* stay literal

1. First ordered item
2. Second ordered item
3. Third ordered item
   - Nested unordered item
   - Another nested item

- [ ] unchecked task
- [x] checked task

> Markdown rendering demo.
> Chinese text and English text wrap by measured glyph width.
>> Nested quote can contain another paragraph.

### Code Block

```cpp
fun main() {
    var count = 0;
    for (var i = 0; i < 3; i = i + 1) {
        print "hello markdown";
        count = count + i;
    }
}
```

---

## Headings

### Heading level 3

#### Heading level 4

##### Heading level 5

###### Heading level 6

## Table

| Feature | Status | Notes |
| :--- | :---: | ---: |
| Tables | done | GFM pipe |
| Tasks | done | `[ ]` / `[x]` |
| Images | done | relative path |

## HTML

<p>HTML inline: <b>bold</b>, <i>italic</i>, <code>code</code>, <s>strike</s>, <a href="https://example.com">link</a>.<br>Second line after br.</p>

![Cosine fallback atlas](assets/fonts/default8.png)

### Long paragraph

This is a deliberately long paragraph used to test wrapping across multiple lines. It contains English words, punctuation, and inline `code` segments. The renderer measures glyph advances through FontAtlas and wraps lines to the available content width.

这是一个很长的中文测试段落 用来验证自动折行 缩进 行距 以及中英文混排时标点不会溢出内容区域 当窗口宽度变化时 阅读区域会保持居中 最大宽度为 820 逻辑像素.

### End

The document ends here. Scroll with the mouse wheel or scrollbar.
)MD";

std::string trim_copy(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    return std::string(text.substr(begin, end - begin));
}

bool is_blank(std::string_view line)
{
    for (const char c : line) {
        if (c != ' ' && c != '\t') return false;
    }
    return true;
}

int leading_indent(std::string_view line)
{
    int indent = 0;
    for (const char c : line) {
        if (c == ' ') ++indent;
        else if (c == '\t') indent += 4;
        else break;
    }
    return indent;
}

std::size_t leading_spaces(std::string_view line, std::size_t limit)
{
    std::size_t count = 0;
    while (count < line.size() && count < limit && line[count] == ' ') ++count;
    return count;
}

void append_inline(std::vector<Inline>& out, std::string text, std::uint8_t flags,
                   const std::string& url = {})
{
    if (text.empty()) return;
    if (!out.empty() && out.back().flags == flags && out.back().url == url) {
        out.back().text += text;
        return;
    }
    Inline run;
    run.text = std::move(text);
    run.url = url;
    run.flags = flags;
    out.push_back(std::move(run));
}

std::size_t find_closing(std::string_view text, std::size_t from, std::string_view marker)
{
    const bool single_star = marker == "*";
    std::size_t i = from;
    while (i < text.size()) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            i += 2;
            continue;
        }
        // 单星号闭合时跳过成对的 ** 避免提前截断嵌套粗体
        if (single_star && text[i] == '*' && i + 1 < text.size() && text[i + 1] == '*') {
            i += 2;
            continue;
        }
        if (text.substr(i, marker.size()) == marker) return i;
        ++i;
    }
    return std::string_view::npos;
}

std::string lower_copy(std::string_view text)
{
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string html_attr(std::string_view tag, std::string_view name)
{
    const std::string lower = lower_copy(tag);
    std::size_t pos = 0;
    while ((pos = lower.find(name, pos)) != std::string::npos) {
        const bool left_ok = pos == 0 || !std::isalnum(static_cast<unsigned char>(lower[pos - 1]));
        const std::size_t after = pos + name.size();
        if (!left_ok || after >= lower.size()) {
            pos = after;
            continue;
        }
        std::size_t i = after;
        while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) ++i;
        if (i >= lower.size() || lower[i] != '=') {
            pos = after;
            continue;
        }
        ++i;
        while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) ++i;
        if (i >= tag.size()) return {};
        if (tag[i] == '"' || tag[i] == '\'') {
            const char quote = tag[i++];
            const std::size_t end = tag.find(quote, i);
            if (end == std::string_view::npos) return {};
            return std::string(tag.substr(i, end - i));
        }
        const std::size_t end = tag.find_first_of(" \t/", i);
        return std::string(tag.substr(i, end == std::string_view::npos ? tag.size() - i : end - i));
    }
    return {};
}

std::size_t find_html_close(std::string_view text, std::size_t from, std::string_view name)
{
    const std::string lower_name = lower_copy(name);
    std::size_t i = from;
    while (i < text.size()) {
        const std::size_t open = text.find('<', i);
        if (open == std::string_view::npos) return std::string_view::npos;
        if (open + 2 < text.size() && text[open + 1] == '/') {
            std::size_t p = open + 2;
            while (p < text.size() && (text[p] == ' ' || text[p] == '\t')) ++p;
            const std::size_t end = text.find('>', p);
            if (end != std::string_view::npos) {
                if (lower_copy(text.substr(p, end - p)) == lower_name) return open;
                i = end + 1;
                continue;
            }
        }
        i = open + 1;
    }
    return std::string_view::npos;
}

bool decode_entity(std::string_view text, std::size_t start, std::string& out,
                   std::size_t& consumed)
{
    const std::size_t semi = text.find(';', start + 1);
    if (semi == std::string_view::npos || semi - start > 10) return false;
    const std::string_view name = text.substr(start + 1, semi - start - 1);
    if (name == "amp") out.push_back('&');
    else if (name == "lt") out.push_back('<');
    else if (name == "gt") out.push_back('>');
    else if (name == "quot") out.push_back('"');
    else if (name == "apos") out.push_back('\'');
    else if (name == "nbsp") out += "\xC2\xA0";
    else return false;
    consumed = semi + 1 - start;
    return true;
}

void parse_inline_span(std::string_view text, std::uint8_t flags, const std::string& url,
                       std::vector<Inline>& out)
{
    std::string buffer;
    const auto flush = [&]() {
        if (!buffer.empty()) {
            append_inline(out, std::move(buffer), flags, url);
            buffer.clear();
        }
    };

    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.size()) {
            buffer.push_back(text[i + 1]);
            i += 2;
            continue;
        }
        if (c == '&') {
            std::string entity;
            std::size_t consumed = 0;
            if (decode_entity(text, i, entity, consumed)) {
                buffer += entity;
                i += consumed;
                continue;
            }
        }
        if (c == '<' && i + 1 < text.size() &&
            (std::isalpha(static_cast<unsigned char>(text[i + 1])) || text[i + 1] == '/' ||
             text[i + 1] == '!')) {
            const std::size_t gt = text.find('>', i + 1);
            if (gt != std::string_view::npos) {
                std::string tag(text.substr(i + 1, gt - i - 1));
                bool closing = false;
                if (!tag.empty() && tag[0] == '/') {
                    closing = true;
                    tag.erase(tag.begin());
                }
                while (!tag.empty() && (tag.front() == ' ' || tag.front() == '\t')) tag.erase(tag.begin());
                std::size_t name_end = 0;
                while (name_end < tag.size() &&
                       (std::isalnum(static_cast<unsigned char>(tag[name_end])) ||
                        tag[name_end] == '-' || tag[name_end] == '_')) {
                    ++name_end;
                }
                const std::string name = lower_copy(std::string_view(tag).substr(0, name_end));
                if (!closing && name == "br") {
                    flush();
                    append_inline(out, "\n", static_cast<std::uint8_t>(flags | kInlineBreak));
                    i = gt + 1;
                    continue;
                }
                if (!closing && name == "img") {
                    const std::string src = html_attr(tag, "src");
                    const std::string alt = html_attr(tag, "alt");
                    if (!src.empty()) {
                        flush();
                        Inline image;
                        image.text = alt;
                        image.url = src;
                        image.flags = static_cast<std::uint8_t>(flags | kInlineImage);
                        out.push_back(std::move(image));
                    }
                    i = gt + 1;
                    continue;
                }
                std::uint8_t tag_flag = 0;
                if (name == "b" || name == "strong") tag_flag = kInlineBold;
                else if (name == "i" || name == "em") tag_flag = kInlineItalic;
                else if (name == "code" || name == "kbd" || name == "tt") tag_flag = kInlineCode;
                else if (name == "s" || name == "strike" || name == "del") tag_flag = kInlineStrike;
                else if (name == "a") tag_flag = kInlineLink;
                if (!closing && (tag_flag != 0 || name == "span")) {
                    const std::size_t close = find_html_close(text, gt + 1, name);
                    if (close != std::string_view::npos) {
                        flush();
                        std::string tag_url = url;
                        if (name == "a") {
                            const std::string href = html_attr(tag, "href");
                            if (!href.empty()) tag_url = href;
                        }
                        const std::string_view inner = text.substr(gt + 1, close - gt - 1);
                        parse_inline_span(inner, static_cast<std::uint8_t>(flags | tag_flag), tag_url, out);
                        const std::size_t close_gt = text.find('>', close + 1);
                        i = close_gt == std::string_view::npos ? close + 1 : close_gt + 1;
                        continue;
                    }
                }
                // 未知/闭合 HTML 标签直接剥离；块级标签如 <p> 保留内部文本
                i = gt + 1;
                continue;
            }
        }
        if (c == '!' && i + 1 < text.size() && text[i + 1] == '[') {
            const std::size_t sep = text.find("](", i + 2);
            if (sep != std::string_view::npos) {
                const std::size_t close = text.find(')', sep + 2);
                if (close != std::string_view::npos) {
                    flush();
                    Inline image;
                    image.text = std::string(text.substr(i + 2, sep - i - 2));
                    image.url = std::string(text.substr(sep + 2, close - sep - 2));
                    image.flags = static_cast<std::uint8_t>(flags | kInlineImage);
                    out.push_back(std::move(image));
                    i = close + 1;
                    continue;
                }
            }
        }
        if (c == '`') {
            const std::size_t close = text.find('`', i + 1);
            if (close != std::string_view::npos) {
                flush();
                append_inline(out, std::string(text.substr(i + 1, close - i - 1)),
                              static_cast<std::uint8_t>(flags | kInlineCode), url);
                i = close + 1;
                continue;
            }
        }
        if (c == '~' && i + 1 < text.size() && text[i + 1] == '~') {
            const std::size_t close = find_closing(text, i + 2, "~~");
            if (close != std::string_view::npos && close > i + 2) {
                flush();
                parse_inline_span(text.substr(i + 2, close - i - 2),
                                  static_cast<std::uint8_t>(flags | kInlineStrike), url, out);
                i = close + 2;
                continue;
            }
        }
        if (c == '*' && i + 1 < text.size() && text[i + 1] == '*') {
            const std::size_t close = find_closing(text, i + 2, "**");
            if (close != std::string_view::npos && close > i + 2) {
                flush();
                parse_inline_span(text.substr(i + 2, close - i - 2),
                                  static_cast<std::uint8_t>(flags | kInlineBold), url, out);
                i = close + 2;
                continue;
            }
            buffer.push_back(c);
            ++i;
            continue;
        }
        if (c == '*') {
            const std::size_t close = find_closing(text, i + 1, "*");
            if (close != std::string_view::npos && close > i + 1) {
                flush();
                parse_inline_span(text.substr(i + 1, close - i - 1),
                                  static_cast<std::uint8_t>(flags | kInlineItalic), url, out);
                i = close + 1;
                continue;
            }
        }
        if (c == '[') {
            const std::size_t sep = text.find("](", i + 1);
            if (sep != std::string_view::npos) {
                const std::size_t close = text.find(')', sep + 2);
                if (close != std::string_view::npos) {
                    flush();
                    const std::string link_url(text.substr(sep + 2, close - sep - 2));
                    parse_inline_span(text.substr(i + 1, sep - i - 1),
                                      static_cast<std::uint8_t>(flags | kInlineLink), link_url, out);
                    i = close + 1;
                    continue;
                }
            }
        }
        buffer.push_back(c);
        ++i;
    }
    flush();
}

struct ListMarker
{
    bool valid = false;
    int indent = 0;
    bool ordered = false;
    int number = 0;
    std::string_view content;
};

ListMarker parse_list_marker(std::string_view line)
{
    ListMarker marker;
    const std::size_t spaces = leading_spaces(line, line.size());
    const int indent = leading_indent(line.substr(0, spaces));
    std::size_t pos = spaces;
    if (pos >= line.size()) return marker;
    const char c = line[pos];
    if (c == '-' || c == '*' || c == '+') {
        if (pos + 1 < line.size() && line[pos + 1] != ' ' && line[pos + 1] != '\t') return marker;
        marker.valid = true;
        marker.indent = indent;
        marker.ordered = false;
        marker.content = std::string_view(line).substr(pos + 1);
        return marker;
    }
    if (std::isdigit(static_cast<unsigned char>(c))) {
        std::size_t end = pos;
        while (end < line.size() && std::isdigit(static_cast<unsigned char>(line[end]))) ++end;
        if (end >= line.size() || line[end] != '.') return marker;
        if (end + 1 < line.size() && line[end + 1] != ' ' && line[end + 1] != '\t') return marker;
        int number = 0;
        for (std::size_t k = pos; k < end; ++k) {
            number = number * 10 + (line[k] - '0');
            if (number > 9999) number = 9999;
        }
        marker.valid = true;
        marker.indent = indent;
        marker.ordered = true;
        marker.number = number;
        marker.content = std::string_view(line).substr(end + 1);
        return marker;
    }
    return marker;
}

bool parse_quote_line(std::string_view line, std::string& inner)
{
    const std::size_t spaces = leading_spaces(line, 3);
    if (spaces >= line.size() || line[spaces] != '>') return false;
    std::size_t pos = spaces + 1;
    if (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) ++pos;
    inner = std::string(line.substr(pos));
    return true;
}

bool parse_heading(std::string_view line, int& level, std::string_view& content)
{
    const std::size_t spaces = leading_spaces(line, 3);
    std::size_t pos = spaces;
    if (pos >= line.size() || line[pos] != '#') return false;
    const std::size_t marker_start = pos;
    while (pos < line.size() && line[pos] == '#') ++pos;
    const std::size_t count = pos - marker_start;
    if (count < 1 || count > 6) return false;
    if (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') return false;
    std::string_view text = line.substr(pos);
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    // 去掉末尾闭合 # 序列
    std::size_t end = text.size();
    while (end > 0 && text[end - 1] == '#') --end;
    if (end < text.size() && (end == 0 || text[end - 1] == ' ' || text[end - 1] == '\t')) {
        text = text.substr(0, end);
        while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    }
    level = static_cast<int>(count);
    content = text;
    return true;
}

bool is_rule(std::string_view line)
{
    std::string_view text = line;
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
    if (text.size() < 3) return false;
    char marker = 0;
    int count = 0;
    for (const char c : text) {
        if (c == ' ' || c == '\t') continue;
        if (c != '-' && c != '*' && c != '_') return false;
        if (marker == 0) marker = c;
        else if (c != marker) return false;
        ++count;
    }
    return count >= 3;
}

bool parse_fence_open(std::string_view line, char& marker, std::size_t& count, std::string& language)
{
    const std::size_t spaces = leading_spaces(line, 3);
    if (spaces >= line.size()) return false;
    const char c = line[spaces];
    if (c != '`' && c != '~') return false;
    std::size_t pos = spaces;
    while (pos < line.size() && line[pos] == c) ++pos;
    count = pos - spaces;
    if (count < 3) return false;
    std::string info = trim_copy(line.substr(pos));
    const std::size_t space = info.find_first_of(" \t");
    if (space != std::string::npos) info.resize(space);
    language = std::move(info);
    marker = c;
    return true;
}

bool is_fence_close(std::string_view line, char marker, std::size_t count)
{
    const std::size_t spaces = leading_spaces(line, 3);
    std::size_t pos = spaces;
    if (pos >= line.size() || line[pos] != marker) return false;
    std::size_t seen = 0;
    while (pos < line.size() && line[pos] == marker) {
        ++pos;
        ++seen;
    }
    if (seen < count) return false;
    while (pos < line.size()) {
        if (line[pos] != ' ' && line[pos] != '\t') return false;
        ++pos;
    }
    return true;
}

std::vector<std::string> split_table_row(std::string_view line)
{
    std::string text = trim_copy(line);
    if (text.empty()) return {};
    if (text.front() == '|') text.erase(text.begin());
    if (!text.empty() && text.back() == '|') text.pop_back();
    std::vector<std::string> cells;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('|', start);
        const std::size_t stop = end == std::string::npos ? text.size() : end;
        cells.push_back(trim_copy(std::string_view(text).substr(start, stop - start)));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return cells;
}

bool parse_table_separator(std::string_view line, std::vector<int>& aligns)
{
    if (line.find('|') == std::string_view::npos) return false;
    const std::vector<std::string> cells = split_table_row(line);
    if (cells.empty()) return false;
    aligns.clear();
    for (const std::string& raw : cells) {
        const std::string cell = trim_copy(raw);
        if (cell.empty()) return false;
        bool left_colon = false;
        bool right_colon = false;
        std::size_t begin = 0;
        std::size_t end = cell.size();
        if (cell.front() == ':') {
            left_colon = true;
            ++begin;
        }
        if (end > begin && cell[end - 1] == ':') {
            right_colon = true;
            --end;
        }
        if (end <= begin) return false;
        for (std::size_t i = begin; i < end; ++i) {
            if (cell[i] != '-') return false;
        }
        if (left_colon && right_colon) aligns.push_back(1);
        else if (right_colon) aligns.push_back(2);
        else aligns.push_back(0);
    }
    return !aligns.empty();
}

bool is_html_hr(std::string_view line)
{
    std::string text = lower_copy(trim_copy(line));
    std::string compact;
    for (const char c : text) {
        if (c != ' ' && c != '\t') compact.push_back(c);
    }
    return compact == "<hr>" || compact == "<hr/>";
}

bool is_block_start(std::string_view line)
{
    if (is_blank(line)) return true;
    if (is_html_hr(line)) return true;
    int level = 0;
    std::string_view heading;
    if (parse_heading(line, level, heading)) return true;
    std::string quote;
    if (parse_quote_line(line, quote)) return true;
    char marker = 0;
    std::size_t count = 0;
    std::string language;
    if (parse_fence_open(line, marker, count, language)) return true;
    if (is_rule(line)) return true;
    return parse_list_marker(line).valid;
}

std::vector<Inline> parse_inlines(std::string_view text)
{
    std::vector<Inline> out;
    parse_inline_span(text, 0, {}, out);
    return out;
}

std::vector<std::string> split_lines(std::string_view text)
{
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::size_t stop = end == std::string_view::npos ? text.size() : end;
        lines.emplace_back(text.substr(start, stop - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return lines;
}

Document parse_lines(const std::vector<std::string>& lines)
{
    Document document;
    std::size_t i = 0;
    const std::size_t n = lines.size();
    while (i < n) {
        const std::string& line = lines[i];
        if (is_blank(line)) {
            ++i;
            continue;
        }

        std::string quote_inner;
        if (parse_quote_line(line, quote_inner)) {
            std::vector<std::string> inner;
            while (i < n) {
                std::string stripped;
                if (parse_quote_line(lines[i], stripped)) {
                    inner.push_back(std::move(stripped));
                    ++i;
                } else if (is_blank(lines[i]) && i + 1 < n &&
                           parse_quote_line(lines[i + 1], stripped)) {
                    inner.emplace_back();
                    ++i;
                } else {
                    break;
                }
            }
            Block block;
            block.kind = BlockKind::BlockQuote;
            block.children = parse_lines(inner).blocks;
            document.blocks.push_back(std::move(block));
            continue;
        }

        char fence_char = 0;
        std::size_t fence_count = 0;
        std::string language;
        if (parse_fence_open(line, fence_char, fence_count, language)) {
            std::string code;
            ++i;
            while (i < n && !is_fence_close(lines[i], fence_char, fence_count)) {
                if (!code.empty()) code.push_back('\n');
                code += lines[i];
                ++i;
            }
            if (i < n) ++i;
            Block block;
            block.kind = BlockKind::CodeBlock;
            block.language = std::move(language);
            block.code = std::move(code);
            document.blocks.push_back(std::move(block));
            continue;
        }

        int heading_level = 0;
        std::string_view heading_content;
        if (parse_heading(line, heading_level, heading_content)) {
            Block block;
            block.kind = BlockKind::Heading;
            block.level = heading_level;
            block.inlines = parse_inlines(heading_content);
            document.blocks.push_back(std::move(block));
            ++i;
            continue;
        }

        if (is_rule(line) || is_html_hr(line)) {
            Block block;
            block.kind = BlockKind::Rule;
            document.blocks.push_back(std::move(block));
            ++i;
            continue;
        }

        // GFM 表格：表头行 + 分隔行，后续行带管道符直到空行/块边界
        if (line.find('|') != std::string::npos && i + 1 < n) {
            std::vector<int> aligns;
            if (parse_table_separator(lines[i + 1], aligns)) {
                const std::vector<std::string> header = split_table_row(line);
                if (header.size() == aligns.size()) {
                    Block table;
                    table.kind = BlockKind::Table;
                    table.table_align = aligns;
                    std::vector<TableCell> header_cells;
                    for (const std::string& cell : header) {
                        TableCell parsed;
                        parsed.inlines = parse_inlines(cell);
                        header_cells.push_back(std::move(parsed));
                    }
                    table.table_rows.push_back(std::move(header_cells));
                    i += 2;
                    while (i < n && !is_blank(lines[i]) && lines[i].find('|') != std::string::npos &&
                           !parse_list_marker(lines[i]).valid) {
                        std::vector<std::string> cells = split_table_row(lines[i]);
                        if (cells.empty()) break;
                        cells.resize(aligns.size());
                        std::vector<TableCell> row;
                        for (const std::string& cell : cells) {
                            TableCell parsed;
                            parsed.inlines = parse_inlines(cell);
                            row.push_back(std::move(parsed));
                        }
                        table.table_rows.push_back(std::move(row));
                        ++i;
                    }
                    document.blocks.push_back(std::move(table));
                    continue;
                }
            }
        }

        ListMarker marker = parse_list_marker(line);
        if (marker.valid) {
            Block list;
            list.kind = BlockKind::List;
            while (i < n) {
                ListMarker current = parse_list_marker(lines[i]);
                if (!current.valid) break;
                ListItem item;
                item.indent = current.indent;
                item.ordered = current.ordered;
                item.number = current.number;
                std::string text = trim_copy(current.content);
                if (text.size() >= 3 && text[0] == '[' && text[2] == ']' &&
                    (text[1] == ' ' || text[1] == 'x' || text[1] == 'X')) {
                    item.task = true;
                    item.checked = text[1] == 'x' || text[1] == 'X';
                    text = trim_copy(std::string_view(text).substr(3));
                }
                ++i;
                while (i < n) {
                    if (is_blank(lines[i])) break;
                    if (is_block_start(lines[i])) break;
                    if (leading_indent(lines[i]) >= current.indent + 2) {
                        if (!text.empty()) text.push_back(' ');
                        text += trim_copy(lines[i]);
                        ++i;
                    } else {
                        break;
                    }
                }
                item.inlines = parse_inlines(text);
                list.items.push_back(std::move(item));
                if (i < n && is_blank(lines[i]) && i + 1 < n &&
                    parse_list_marker(lines[i + 1]).valid) {
                    ++i;
                    continue;
                }
                if (i >= n || !parse_list_marker(lines[i]).valid) break;
            }
            document.blocks.push_back(std::move(list));
            continue;
        }

        std::string paragraph;
        while (i < n && !is_blank(lines[i]) && !is_block_start(lines[i])) {
            if (!paragraph.empty()) paragraph.push_back(' ');
            paragraph += trim_copy(lines[i]);
            ++i;
        }
        if (!paragraph.empty()) {
            Block block;
            block.kind = BlockKind::Paragraph;
            block.inlines = parse_inlines(paragraph);
            document.blocks.push_back(std::move(block));
        } else {
            ++i;
        }
    }
    return document;
}
} // namespace

Document parse_markdown(std::string_view text)
{
    std::string normalized;
    normalized.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            normalized.push_back('\n');
        } else {
            normalized.push_back(text[i]);
        }
    }
    return parse_lines(split_lines(normalized));
}

const char* sample_markdown()
{
    return kSampleMarkdown;
}
} // namespace md
