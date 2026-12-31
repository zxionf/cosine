#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/style/theme.hpp"
#include "ui/paint/painters.hpp"
#include "ui/node.hpp"
#include "graphics/text/font_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace xel::ui
{
// 拖动改值的数值框（属性面板用）
// 左键按住横向拖动改变数值；方向键微调；Home/End 到边界
// 显示 `label  value` label 为空时只显示数值
class DragFloat : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::TextField; }
    std::string_view semantics_label() const override { return label_; }
    explicit DragFloat(std::string label = {}, float width = 150.0f)
        : label_(std::move(label)), preferred_width_(width)
    {
        set_step(0.5f);
    }

    void set_range(float min_value, float max_value)
    {
        min_value_ = std::min(min_value, max_value);
        max_value_ = std::max(min_value, max_value);
        set_value(value_);
    }

    // 拖动灵敏度：每像素改变多少 <= 0 时按「200 像素走完全程」自动推导
    void set_step(float step) { step_ = std::max(0.0f, step); }

    // 属性网格使用独立左侧标签时隐藏内嵌 label（semantics_label 仍保留）
    void set_show_label(bool show) { show_label_ = show; }
    bool show_label() const { return show_label_; }

    void set_precision(int digits) { precision_ = std::clamp(digits, 0, 6); }
    void set_suffix(std::string suffix) { suffix_ = std::move(suffix); }

    void set_value(float value)
    {
        value_ = std::clamp(value, min_value_, max_value_);
    }
    float value() const { return value_; }

    void set_on_change(std::function<void(float)> handler) { handler_ = std::move(handler); }
    // 键盘微调：每次改动上报 (before, after) 供编辑器生成一条撤销命令
    void set_on_commit(std::function<void(float, float)> handler) { commit_ = std::move(handler); }
    // 拖动开始/结束：供编辑器把一次拖动合并成一条撤销命令
    void set_on_drag_begin(std::function<void()> handler) { drag_begin_ = std::move(handler); }
    void set_on_drag_end(std::function<void()> handler) { drag_end_ = std::move(handler); }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        // 面板变窄时跟随可用宽度 避免数值被挤出可视区
        const float available = constraints.x;
        const float width = (is_bounded(available) && available > 0.0f)
                                ? std::min(preferred_width_, available)
                                : preferred_width_;
        return {width, ui_theme().control_height};
    }


    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();
        // 拖动 = Pressed 其余状态走 Interaction
        const ControlState state = input.state();

        const glm::vec4 bounds{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        const BoxStyle style = visual_style(StyleRole::Input, state);
        const float radius = corner_radius(style.radius);
        ::xel::ui::paint::box_with_focus(list, Rect{bounds_.pos, bounds_.size}, style, radius, t,
                              focus_visible());

        auto* atlas = font_atlas();
        if (atlas == nullptr) return;

        const float size = t.text_size;
        const float line = atlas->line_height(size);
        const float text_y = bounds_.pos.y + (bounds_.size.y - line) * 0.5f;
        const float pad = std::max(4.0f, t.padding * 0.5f);
        // 文字色取 style.text（已按 Disabled 切换）
        const glm::vec4 label_color = input.enabled ? t.text_muted : t.text_disabled;
        const glm::vec4 value_color = input.dragging && is_enabled() ? t.accent_text : style.text;

        float x = bounds_.pos.x + pad;
        if (show_label_ && !label_.empty()) {
            atlas->append_text(list, x, text_y, size, label_, label_color);
            x += atlas->measure_width(label_, size) + pad;
        }

        const std::string shown = std::format("{:.{}f}{}", value_, precision_, suffix_);
        const float shown_width = atlas->measure_width(shown, size);
        const float shown_x = std::max(x, bounds_.pos.x + bounds_.size.x - pad - shown_width);
        atlas->append_text(list, shown_x, text_y, size, shown, value_color);
    }

    bool focusable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (!is_enabled() || button != 0) return false;
        input.dragging = true;
        drag_start_x_ = pos.x;
        drag_start_value_ = value_;
        drag_touched_ = false;
        if (drag_begin_) drag_begin_();
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (!input.dragging) return false;
        const float per_pixel = step_per_pixel();
        set_value(drag_start_value_ + (pos.x - drag_start_x_) * per_pixel);
        if (std::fabs(value_ - drag_start_value_) > 1.0e-6f) drag_touched_ = true;
        notify();
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        const bool was_dragging = input.dragging;
        const bool changed = std::fabs(value_ - drag_start_value_) > 1.0e-6f;
        input.dragging = false;
        if (was_dragging && (changed || drag_touched_) && drag_end_) drag_end_();
        drag_touched_ = false;
        return was_dragging;
    }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (!is_enabled()) return false;
        const float delta =
            step_ > 0.0f ? step_ : std::max(1.0e-4f, (max_value_ - min_value_) / 100.0f);
        if (key == event::KeyCode::Left || key == event::KeyCode::Down) {
            nudge(value_ - delta);
            return true;
        }
        if (key == event::KeyCode::Right || key == event::KeyCode::Up) {
            nudge(value_ + delta);
            return true;
        }
        if (key == event::KeyCode::Home) {
            nudge(min_value_);
            return true;
        }
        if (key == event::KeyCode::End) {
            nudge(max_value_);
            return true;
        }
        return false;
    }

    void on_focus_lost() override
    {
        const bool was_dragging = input.dragging;
        const bool changed = std::fabs(value_ - drag_start_value_) > 1.0e-6f;
        input.dragging = false;
        if (was_dragging && (changed || drag_touched_) && drag_end_) drag_end_();
        drag_touched_ = false;
        Node::on_focus_lost();
    }

private:
    float step_per_pixel() const
    {
        if (step_ > 0.0f) return step_;
        return std::max(1.0e-4f, (max_value_ - min_value_) / 200.0f);
    }

    // 键盘微调：只在值真的变化时通知并上报 commit
    void nudge(float target)
    {
        const float before = value_;
        set_value(target);
        if (std::fabs(before - value_) <= 1.0e-6f) return;
        notify();
        if (commit_) commit_(before, value_);
    }

    void notify()
    {
        if (handler_) handler_(value_);
    }

    std::string label_;
    std::string suffix_;
    bool show_label_ = true;
    float preferred_width_ = 150.0f;
    float min_value_ = 0.0f;
    float max_value_ = 1.0f;
    float value_ = 0.0f;
    float step_ = 0.0f;
    int precision_ = 1;
    float drag_start_x_ = 0.0f;
    float drag_start_value_ = 0.0f;
    bool drag_touched_ = false;
    std::function<void(float)> handler_;
    std::function<void(float, float)> commit_;
    std::function<void()> drag_begin_;
    std::function<void()> drag_end_;
};
} // namespace xel::ui
