#pragma once

#include "ui/node.hpp"
#include "ui/paint/painters.hpp"
#include "ui/style/style.hpp"
#include "ui/style/theme.hpp"
#include "graphics/text/font_atlas.hpp"

#include <functional>
#include <string>
#include <utility>

namespace xel::ui
{
// Tag：一个「新控件到底要写多少行」的实证。
//
// 它的需求覆盖了典型交互叶子：可点、可禁用、有 hover/pressed、带焦点环、文字居中。
// 这些全部由基类与绘制部件提供，本类只剩「我是什么」：
//   - 尺寸 按标签文字测量 高度跟随主题控件高度
//   - 外观：StyleRole::Control 的一帧样式（painters 画框 + 焦点环 + 文字）
//   - 交互：pressed 状态、点击回调、Enter/Space 触发
//   - 语义：role/label 供通用代码查询
//
class Tag : public Node
{
public:
    explicit Tag(std::string label, std::function<void()> on_click = {})
        : label_{std::move(label)}, on_click_{std::move(on_click)}
    {}

    void set_label(std::string label)
    {
        label_ = std::move(label);
        mark_layout_dirty();
    }

    glm::vec2 measure(glm::vec2) override
    {
        const auto& t = ui_theme();
        float text_width = graphics::FontAtlas::estimate_text_width(label_, t.text_size);
        if (auto* atlas = font_atlas()) text_width = atlas->measure(label_, t.text_size).x;
        return {text_width + t.padding * 2.0f, t.control_height};
    }

    NodeRole semantics_role() const override { return NodeRole::Button; }
    std::string_view semantics_label() const override { return label_; }
    bool focusable() const override { return true; }

    void set_on_click(std::function<void()> handler) { on_click_ = std::move(handler); }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const BoxStyle style = visual_style(StyleRole::Control, input.state());
        const Rect bounds{bounds_.pos, bounds_.size};
        const float radius = corner_radius(style.radius);
        paint::box_with_focus(list, bounds, style, radius, ui_theme(), focus_visible());
        paint::centered_text(list, bounds, label_, style, font_atlas());
    }

    void on_mouse_leave() override { input.pressed = false; }
    bool on_mouse_down(glm::vec2, int) override
    {
        if (!is_enabled()) return false;
        input.pressed = true;
        return true;
    }
    bool on_mouse_up(glm::vec2, int) override
    {
        input.pressed = false;
        return true;
    }
    bool on_click(glm::vec2, int) override
    {
        if (!is_enabled()) return false;
        if (on_click_) on_click_();
        return true;
    }
    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (!is_enabled()) return false;
        if (key != event::KeyCode::Enter && key != event::KeyCode::Space) return false;
        if (on_click_) on_click_();
        return true;
    }

private:
    std::string label_;
    std::function<void()> on_click_;
};
} // namespace xel::ui
