#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace code_editor
{
struct Cursor
{
    std::size_t line = 0;
    std::size_t col = 0;

    bool operator==(const Cursor&) const = default;
};

// 行文本缓冲：光标按 UTF-8 字节偏移存 (line, col)
class TextBuffer
{
public:
    TextBuffer();
    explicit TextBuffer(std::string_view text);

    void set_text(std::string_view text);
    std::string text() const;

    const std::vector<std::string>& lines() const { return lines_; }
    std::size_t line_count() const { return lines_.size(); }
    const std::string& line(std::size_t index) const;

    Cursor cursor() const { return cursor_; }
    Cursor anchor() const { return anchor_; }
    bool has_selection() const { return cursor_ != anchor_; }
    Cursor selection_start() const;
    Cursor selection_end() const;
    std::string selection_text() const;

    void set_cursor(Cursor cursor, bool extend);
    void select_all();
    void clear_selection();
    // 查找下一个/上一个匹配并选中（循环）；找不到返回 false
    bool find_next(std::string_view needle, bool backwards = false);
    // 用 replacement 一次撤销地替换当前选区
    bool replace_selection(std::string_view replacement);

    void move_left(bool extend, bool by_word = false);
    void move_right(bool extend, bool by_word = false);
    void move_vertical(int delta_lines, bool extend);
    void move_home(bool extend, bool document_start = false);
    void move_end(bool extend, bool document_end = false);

    bool delete_selection();
    void insert_text(std::string_view text);
    void backspace();
    void delete_forward();
    void insert_newline_auto_indent();
    void insert_indent(std::size_t spaces = 4);

    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    bool dirty() const { return dirty_; }
    void mark_saved() { dirty_ = false; }
    // 文本内容版本：文本增删/撤销后递增 供宽度缓存失效
    std::uint64_t revision() const { return revision_; }

private:
    struct Snapshot
    {
        std::vector<std::string> lines;
        Cursor cursor;
        Cursor anchor;
        bool dirty = false;
    };

    Cursor clamp_cursor(Cursor c) const;
    void push_undo();
    void restore(Snapshot snapshot);
    void erase_range(Cursor a, Cursor b);
    std::size_t offset_of(Cursor cursor) const;
    Cursor cursor_of(std::size_t offset) const;
    void insert_text_raw(std::string_view normalized);
    void mark_changed() { dirty_ = true; ++revision_; }

    std::vector<std::string> lines_;
    std::uint64_t revision_ = 0;
    Cursor cursor_{};
    Cursor anchor_{};
    bool dirty_ = false;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
};
} // namespace code_editor
