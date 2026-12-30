#pragma once

#include "rect_theme.hpp"
#include "text_buffer.hpp"
#include "xel_highlighter.hpp"

#include <cstdint>

#include "ui/node.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <cstddef>

namespace xel::graphics
{
class FontAtlas;
}

namespace code_editor
{
class CodeEditor : public xel::ui::Node
{
public:
    CodeEditor();

    void set_status(std::string text, bool error = false);
    const std::string& status_text() const { return status_text_; }
    bool status_error() const { return status_error_; }

    const TextBuffer& buffer() const { return active_tab().buffer; }
    TextBuffer& buffer() { return active_tab().buffer; }
    const std::string& file_name() const { return active_tab().name; }
    const std::string& file_path() const { return active_tab().path; }

    // 多页签
    std::size_t tab_count() const { return tabs_.size(); }
    std::size_t active_tab_index() const { return active_index_; }
    void switch_tab(std::size_t index);
    void new_tab();
    void close_tab(std::size_t index);

    // 搜索/替换
    bool search_open() const { return search_open_; }
    bool replace_mode() const { return replace_mode_; }
    const std::string& search_query() const { return search_query_; }
    const std::string& replace_query() const { return replace_text_; }
    void open_search(bool replace);
    void close_search();
    bool find_next_match(bool backwards);
    void replace_one();
    void replace_all();

    // IME preedit
    const std::string& preedit() const { return preedit_; }
    bool composing() const { return !preedit_.empty(); }

    bool load_file(const std::string& path, std::string* error = nullptr);
    void new_file();
    bool save_current();
    bool open_dialog();
    bool save_dialog();
    bool handle_tab_key(xel::event::Modifier mods);

    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::TextField; }
    std::string_view semantics_label() const override { return file_name(); }
    bool focusable() const override { return true; }
    bool hit_testable() const override { return true; }
    xel::ui::Node::Overflow overflow() const override { return xel::ui::Node::Overflow::Clip; }

    void arrange(xel::ui::Rect slot) override;
    void paint(xel::ui::PaintContext& ctx) const override;

    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    bool on_click(glm::vec2 pos, int button) override;
    void on_mouse_leave() override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_event(xel::ui::input::Event& event) override;
    bool on_key_down(xel::event::KeyCode key, xel::event::Modifier mods) override;
    bool on_char(char32_t codepoint) override;
    void on_focus_gained() override;
    void on_focus_lost() override;

private:
    struct Tab
    {
        TextBuffer buffer;
        std::string path;
        std::string name = "untitled.xel";
        float scroll_x = 0.0f;
        float scroll_y = 0.0f;
        mutable std::uint64_t width_revision = 0;
        mutable const xel::graphics::FontAtlas* width_atlas = nullptr;
        mutable float width_font_size = -1.0f;
        mutable float content_width = 0.0f;
        mutable std::uint64_t highlight_revision = ~0ull;
        mutable std::vector<std::vector<TokenSpan>> highlight_spans;
        mutable std::vector<char> highlight_ready;
    };

    struct Layout
    {
        xel::ui::Rect toolbar;
        xel::ui::Rect tabs;
        xel::ui::Rect body;
        xel::ui::Rect gutter;
        xel::ui::Rect code;
        xel::ui::Rect status;
        float line_height = 22.0f;
    };

    struct ScrollMetrics
    {
        bool vertical = false;
        bool horizontal = false;
        xel::ui::Rect v_track;
        xel::ui::Rect v_thumb;
        xel::ui::Rect h_track;
        xel::ui::Rect h_thumb;
        float max_x = 0.0f;
        float max_y = 0.0f;
    };

    enum class DragMode
    {
        None,
        SelectText,
        ScrollV,
        ScrollH,
    };

    Layout compute_layout() const;
    ScrollMetrics compute_scroll(const Layout& layout) const;
    float text_width(std::string_view text, float size) const;
    float line_height_for(float size) const;
    void clamp_scroll();
    void ensure_cursor_visible();
    Cursor cursor_from_point(glm::vec2 pos, const Layout& layout) const;
    int button_at(glm::vec2 pos) const;
    xel::ui::Rect button_rect(int index, const Layout& layout) const;
    void activate_button(int index);
    void apply_vertical_drag(float pointer_y, const Layout& layout);
    void apply_horizontal_drag(float pointer_x, const Layout& layout);
    void copy_selection();
    void cut_selection();
    void paste_clipboard();
    bool write_to_path(const std::string& path);
    Tab& active_tab();
    const Tab& active_tab() const;
    xel::ui::Rect tab_rect(std::size_t index, const Layout& layout) const;
    xel::ui::Rect tab_new_rect(const Layout& layout) const;
    int tab_at(glm::vec2 pos, bool& on_close) const;
    bool handle_search_key(xel::event::KeyCode key, xel::event::Modifier mods);
    void insert_search_text(std::string_view text);
    xel::ui::Rect search_bar_rect(const Layout& layout) const;
    xel::ui::Rect search_field_rect(int field, const Layout& layout) const;
    void sync_ime_active();
    void update_ime_cursor_area();

    std::vector<std::unique_ptr<Tab>> tabs_;
    std::size_t active_index_ = 0;
    std::string status_text_;
    bool status_error_ = false;

    bool search_open_ = false;
    bool replace_mode_ = false;
    int search_field_ = 0;
    std::string search_query_;
    std::string replace_text_;
    std::string preedit_;

    float scroll_x_ = 0.0f;
    float scroll_y_ = 0.0f;
    int hover_button_ = -1;
    int pressed_button_ = -1;
    DragMode drag_ = DragMode::None;
    float drag_offset_ = 0.0f;
};
} // namespace code_editor
