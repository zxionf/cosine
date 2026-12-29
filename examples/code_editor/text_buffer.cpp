#include "text_buffer.hpp"

#include "core/utf8.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace code_editor
{
namespace graphics = xel::graphics;
namespace
{
constexpr std::size_t kMaxUndo = 200;

std::string normalize_newlines(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') ++i;
            out.push_back('\n');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

bool cursor_less(Cursor a, Cursor b)
{
    if (a.line != b.line) return a.line < b.line;
    return a.col < b.col;
}

bool is_space_byte(char c)
{
    return c == ' ' || c == '\t';
}
} // namespace

TextBuffer::TextBuffer()
{
    lines_.push_back({});
}

TextBuffer::TextBuffer(std::string_view text)
{
    set_text(text);
}

void TextBuffer::set_text(std::string_view text)
{
    const std::string normalized = normalize_newlines(text);
    lines_.clear();
    lines_.push_back({});
    for (const char c : normalized) {
        if (c == '\n') lines_.push_back({});
        else lines_.back().push_back(c);
    }
    cursor_ = {};
    anchor_ = {};
    dirty_ = false;
    ++revision_;
    undo_.clear();
    redo_.clear();
}

std::string TextBuffer::text() const
{
    std::string out;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (i > 0) out.push_back('\n');
        out += lines_[i];
    }
    return out;
}

const std::string& TextBuffer::line(std::size_t index) const
{
    return lines_[std::min(index, lines_.size() - 1)];
}

Cursor TextBuffer::clamp_cursor(Cursor c) const
{
    Cursor out;
    out.line = std::min(c.line, lines_.size() - 1);
    const std::string& content = lines_[out.line];
    out.col = std::min(c.col, content.size());
    // 鼠标定位可能落到 UTF-8 续字节中间 回退到字符边界
    while (out.col > 0 && out.col < content.size() &&
           (static_cast<unsigned char>(content[out.col]) & 0xC0) == 0x80) {
        --out.col;
    }
    return out;
}

Cursor TextBuffer::selection_start() const
{
    return cursor_less(cursor_, anchor_) ? cursor_ : anchor_;
}

Cursor TextBuffer::selection_end() const
{
    return cursor_less(cursor_, anchor_) ? anchor_ : cursor_;
}

std::string TextBuffer::selection_text() const
{
    if (!has_selection()) return {};
    const Cursor a = selection_start();
    const Cursor b = selection_end();
    std::string out;
    if (a.line == b.line) {
        out = lines_[a.line].substr(a.col, b.col - a.col);
        return out;
    }
    out = lines_[a.line].substr(a.col);
    for (std::size_t row = a.line + 1; row < b.line; ++row) {
        out.push_back('\n');
        out += lines_[row];
    }
    out.push_back('\n');
    out += lines_[b.line].substr(0, b.col);
    return out;
}

void TextBuffer::set_cursor(Cursor cursor, bool extend)
{
    cursor_ = clamp_cursor(cursor);
    if (!extend) anchor_ = cursor_;
}

std::size_t TextBuffer::offset_of(Cursor cursor) const
{
    const Cursor c = clamp_cursor(cursor);
    std::size_t offset = 0;
    for (std::size_t row = 0; row < c.line && row < lines_.size(); ++row) {
        offset += lines_[row].size() + 1;
    }
    return offset + c.col;
}

Cursor TextBuffer::cursor_of(std::size_t offset) const
{
    Cursor c{};
    while (c.line + 1 < lines_.size() && offset > lines_[c.line].size()) {
        offset -= lines_[c.line].size() + 1;
        ++c.line;
    }
    c.col = std::min(offset, lines_[c.line].size());
    while (c.col > 0 && c.col < lines_[c.line].size() &&
           (static_cast<unsigned char>(lines_[c.line][c.col]) & 0xC0) == 0x80) {
        --c.col;
    }
    return c;
}

bool TextBuffer::find_next(std::string_view needle, bool backwards)
{
    if (needle.empty()) return false;
    const std::string content = text();
    std::vector<std::size_t> matches;
    for (std::size_t pos = content.find(needle); pos != std::string::npos;
         pos = content.find(needle, pos + 1)) {
        matches.push_back(pos);
    }
    if (matches.empty()) return false;
    const std::size_t current = has_selection()
        ? offset_of(backwards ? selection_start() : selection_end())
        : offset_of(cursor_);
    std::size_t target = matches.front();
    bool found = false;
    if (!backwards) {
        for (const std::size_t pos : matches) {
            if (pos >= current) {
                target = pos;
                found = true;
                break;
            }
        }
        if (!found) target = matches.front();
    } else {
        for (auto it = matches.rbegin(); it != matches.rend(); ++it) {
            if (*it < current) {
                target = *it;
                found = true;
                break;
            }
        }
        if (!found) target = matches.back();
    }
    cursor_ = cursor_of(target);
    anchor_ = cursor_;
    cursor_ = cursor_of(target + needle.size());
    return true;
}

void TextBuffer::select_all()
{
    anchor_ = {0, 0};
    cursor_ = {lines_.size() - 1, lines_.back().size()};
}

void TextBuffer::clear_selection()
{
    anchor_ = cursor_;
}

void TextBuffer::push_undo()
{
    if (undo_.size() >= kMaxUndo) {
        undo_.erase(undo_.begin());
    }
    undo_.push_back({lines_, cursor_, anchor_, dirty_});
    redo_.clear();
}

void TextBuffer::restore(Snapshot snapshot)
{
    lines_ = std::move(snapshot.lines);
    cursor_ = snapshot.cursor;
    anchor_ = snapshot.anchor;
    dirty_ = snapshot.dirty;
    ++revision_;
}

void TextBuffer::erase_range(Cursor a, Cursor b)
{
    if (cursor_less(b, a)) std::swap(a, b);
    if (a == b) {
        cursor_ = a;
        anchor_ = a;
        return;
    }
    if (a.line == b.line) {
        lines_[a.line].erase(a.col, b.col - a.col);
    } else {
        std::string merged = lines_[a.line].substr(0, a.col) + lines_[b.line].substr(b.col);
        lines_[a.line] = std::move(merged);
        lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(a.line + 1),
                     lines_.begin() + static_cast<std::ptrdiff_t>(b.line + 1));
    }
    cursor_ = a;
    anchor_ = a;
}

bool TextBuffer::delete_selection()
{
    if (!has_selection()) return false;
    push_undo();
    erase_range(selection_start(), selection_end());
    mark_changed();
    return true;
}

void TextBuffer::insert_text(std::string_view text)
{
    const std::string normalized = normalize_newlines(text);
    if (normalized.empty() && !has_selection()) return;

    push_undo();
    insert_text_raw(normalized);
}

void TextBuffer::insert_text_raw(std::string_view normalized)
{
    if (has_selection()) {
        erase_range(selection_start(), selection_end());
    }

    std::vector<std::string> segments;
    segments.emplace_back();
    for (const char c : normalized) {
        if (c == '\n') segments.emplace_back();
        else segments.back().push_back(c);
    }

    const std::size_t row = cursor_.line;
    const std::size_t col = cursor_.col;
    if (segments.size() == 1) {
        lines_[row].insert(col, segments.front());
        cursor_.col = col + segments.front().size();
        anchor_ = cursor_;
    } else {
        const std::string suffix = lines_[row].substr(col);
        lines_[row].erase(col);
        lines_[row] += segments.front();

        std::vector<std::string> inserted;
        inserted.reserve(segments.size() - 1);
        for (std::size_t i = 1; i + 1 < segments.size(); ++i) {
            inserted.push_back(std::move(segments[i]));
        }
        inserted.push_back(segments.back() + suffix);
        lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(row + 1),
                      std::make_move_iterator(inserted.begin()),
                      std::make_move_iterator(inserted.end()));
        cursor_ = {row + segments.size() - 1, segments.back().size()};
        anchor_ = cursor_;
    }
    mark_changed();
}

bool TextBuffer::replace_selection(std::string_view replacement)
{
    if (!has_selection()) return false;
    push_undo();
    erase_range(selection_start(), selection_end());
    const std::string normalized = normalize_newlines(replacement);
    if (!normalized.empty()) insert_text_raw(normalized);
    else mark_changed();
    return true;
}

void TextBuffer::backspace()
{
    if (has_selection()) {
        delete_selection();
        return;
    }
    cursor_ = clamp_cursor(cursor_);
    if (cursor_.col > 0) {
        push_undo();
        std::string& content = lines_[cursor_.line];
        const std::size_t prev = graphics::utf8_prev(content, cursor_.col);
        content.erase(prev, cursor_.col - prev);
        cursor_.col = prev;
        anchor_ = cursor_;
        mark_changed();
        return;
    }
    if (cursor_.line > 0) {
        push_undo();
        const std::size_t prev_row = cursor_.line - 1;
        const std::size_t join_col = lines_[prev_row].size();
        lines_[prev_row] += lines_[cursor_.line];
        lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(cursor_.line));
        cursor_ = {prev_row, join_col};
        anchor_ = cursor_;
        mark_changed();
    }
}

void TextBuffer::delete_forward()
{
    if (has_selection()) {
        delete_selection();
        return;
    }
    cursor_ = clamp_cursor(cursor_);
    std::string& content = lines_[cursor_.line];
    if (cursor_.col < content.size()) {
        push_undo();
        const std::size_t next = graphics::utf8_next(content, cursor_.col);
        content.erase(cursor_.col, next - cursor_.col);
        anchor_ = cursor_;
        mark_changed();
        return;
    }
    if (cursor_.line + 1 < lines_.size()) {
        push_undo();
        lines_[cursor_.line] += lines_[cursor_.line + 1];
        lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(cursor_.line + 1));
        anchor_ = cursor_;
        mark_changed();
    }
}

void TextBuffer::insert_newline_auto_indent()
{
    const std::string& content = lines_[std::min(cursor_.line, lines_.size() - 1)];
    std::size_t indent_len = 0;
    while (indent_len < content.size() && is_space_byte(content[indent_len])) ++indent_len;
    std::string insert = "\n";
    insert += content.substr(0, indent_len);
    insert_text(insert);
}

void TextBuffer::insert_indent(std::size_t spaces)
{
    insert_text(std::string(spaces, ' '));
}

void TextBuffer::move_left(bool extend, bool by_word)
{
    if (!extend && has_selection()) {
        cursor_ = selection_start();
        anchor_ = cursor_;
        return;
    }
    Cursor c = cursor_;
    const std::string& content = lines_[c.line];
    if (c.col > 0) {
        if (by_word) {
            while (c.col > 0) {
                const std::size_t prev = graphics::utf8_prev(content, c.col);
                if (!is_space_byte(content[prev])) break;
                c.col = prev;
            }
            while (c.col > 0) {
                const std::size_t prev = graphics::utf8_prev(content, c.col);
                if (is_space_byte(content[prev])) break;
                c.col = prev;
            }
        } else {
            c.col = graphics::utf8_prev(content, c.col);
        }
    } else if (c.line > 0) {
        c.line -= 1;
        c.col = lines_[c.line].size();
    }
    cursor_ = clamp_cursor(c);
    if (!extend) anchor_ = cursor_;
}

void TextBuffer::move_right(bool extend, bool by_word)
{
    if (!extend && has_selection()) {
        cursor_ = selection_end();
        anchor_ = cursor_;
        return;
    }
    Cursor c = cursor_;
    const std::string& content = lines_[c.line];
    if (c.col < content.size()) {
        if (by_word) {
            while (c.col < content.size()) {
                const std::size_t next = graphics::utf8_next(content, c.col);
                if (!is_space_byte(content[c.col])) break;
                c.col = next;
            }
            while (c.col < content.size()) {
                const std::size_t next = graphics::utf8_next(content, c.col);
                if (is_space_byte(content[c.col])) break;
                c.col = next;
            }
        } else {
            c.col = graphics::utf8_next(content, c.col);
        }
    } else if (c.line + 1 < lines_.size()) {
        c.line += 1;
        c.col = 0;
    }
    cursor_ = clamp_cursor(c);
    if (!extend) anchor_ = cursor_;
}

void TextBuffer::move_vertical(int delta_lines, bool extend)
{
    const int current = static_cast<int>(cursor_.line);
    int target = current + delta_lines;
    target = std::clamp(target, 0, static_cast<int>(lines_.size() - 1));
    Cursor c{static_cast<std::size_t>(target), cursor_.col};
    cursor_ = clamp_cursor(c);
    if (!extend) anchor_ = cursor_;
}

void TextBuffer::move_home(bool extend, bool document_start)
{
    Cursor c = document_start ? Cursor{0, 0} : Cursor{cursor_.line, 0};
    cursor_ = clamp_cursor(c);
    if (!extend) anchor_ = cursor_;
}

void TextBuffer::move_end(bool extend, bool document_end)
{
    Cursor c = document_end
        ? Cursor{lines_.size() - 1, lines_.back().size()}
        : Cursor{cursor_.line, lines_[cursor_.line].size()};
    cursor_ = clamp_cursor(c);
    if (!extend) anchor_ = cursor_;
}

bool TextBuffer::undo()
{
    if (undo_.empty()) return false;
    redo_.push_back({lines_, cursor_, anchor_, dirty_});
    Snapshot snapshot = std::move(undo_.back());
    undo_.pop_back();
    restore(std::move(snapshot));
    return true;
}

bool TextBuffer::redo()
{
    if (redo_.empty()) return false;
    undo_.push_back({lines_, cursor_, anchor_, dirty_});
    Snapshot snapshot = std::move(redo_.back());
    redo_.pop_back();
    restore(std::move(snapshot));
    return true;
}
} // namespace code_editor
