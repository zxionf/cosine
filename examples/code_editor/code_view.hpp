#pragma once

#include "rect_theme.hpp"
#include "text_buffer.hpp"

#include "ui/node.hpp"

#include <string>
#include <string_view>

namespace code_editor
{
class CodeEditor : public xel::ui::Node
{
public:
    CodeEditor();

    void set_status(std::string text, bool error = false);
    const std::string& status_text() const { return status_text_; }
    bool status_error() const { return status_error_; }

    const TextBuffer& buffer() const { return buffer_; }
    TextBuffer& buffer() { return buffer_; }
    const std::string& file_name() const { return file_name_; }
    const std::string& file_path() const { return file_path_; }

    bool load_file(const std::string& path, std::string* error = nullptr);
    void new_file();
    bool save_current();
    bool open_dialog();
    bool save_dialog();
    bool handle_tab_key(xel::event::Modifier mods);

    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::TextField; }
    std::string_view semantics_label() const override { return file_name_; }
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
    bool on_key_down(xel::event::KeyCode key, xel::event::Modifier mods) override;
    bool on_char(char32_t codepoint) override;
    void on_focus_lost() override;

private:
    struct Layout
    {
        xel::ui::Rect toolbar;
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

    TextBuffer buffer_;
    std::string file_path_;
    std::string file_name_ = "sample.xel";
    std::string status_text_;
    bool status_error_ = false;

    float scroll_x_ = 0.0f;
    float scroll_y_ = 0.0f;
    int hover_button_ = -1;
    int pressed_button_ = -1;
    DragMode drag_ = DragMode::None;
    float drag_offset_ = 0.0f;
};
} // namespace code_editor
