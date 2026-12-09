#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/node.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/text/font_atlas.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <string>


namespace xel::ui
{
class Slider : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Slider; }
    explicit Slider(float width = 180.0f)
        : preferred_width_{width}
    {}

    void set_range(float min_value, float max_value)
    {
        min_value_ = min_value;
        max_value_ = max_value;
        set_value(value_);
    }

    void set_value(float value)
    {
        const float hi = std::max(min_value_, max_value_);
        const float lo = std::min(min_value_, max_value_);
        value_ = std::clamp(value, lo, hi);
        if (step_ > 0.0f) {
            value_ = lo + std::round((value_ - lo) / step_) * step_;
            value_ = std::clamp(value_, lo, hi);
        }
    }

    float value() const { return value_; }
    void set_step(float step)
    {
        step_ = step;
        set_value(value_);
    }

    // 数值文本格式（std::format 语法 只能有一个 {} 占位符）
    // 留空时按 step 自动选精度：step >= 1 取整 否则两位小数
    void set_format(std::string format)
    {
        format_ = std::move(format);
        mark_layout_dirty();
    }
    const std::string& format() const { return format_; }

    // 隐藏数值文本（极窄的滑块用）
    void set_show_value(bool show) { show_value_ = show; }
    bool show_value() const { return show_value_; }

    void set_on_change(std::function<void(float)> handler) { handler_ = std::move(handler); }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        (void)constraints;
        // ImGui 的滑块就是一行标准控件高：不需要给圆手柄留额外空间
        return {preferred_width_, ui_theme().control_height};
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();

        const glm::vec4 frame{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        const StateColors colors = colors_for(t);
        const float frame_radius = corner_radius(t.radius);

        // 外框
        graphics::append_rounded_rect(list, frame, frame_radius, colors.frame_fill);
        if (t.border > 0.0f) {
            graphics::append_rounded_ring(list, frame, frame_radius, t.border, colors.frame_border);
        }

        // grab竖条 贴满内高
        const Rect grab = grab_rect();
        const BoxStyle grab_style = visual_style(StyleRole::Accent, input.state(input.dragging));
        graphics::append_rounded_rect(list, {grab.pos.x, grab.pos.y, grab.size.x, grab.size.y},
                                      corner_radius(t.radius), grab_style.fill);

        // 数值 常显居中
        paint_value(list, t, colors);

        // 拖动反馈 极细的强调色描边
        if (input.dragging && is_enabled() && t.border > 0.0f) {
            graphics::append_rounded_ring(list, frame, frame_radius, t.border, t.accent);
        }

        append_focus_ring(list, frame, frame_radius);
    }

    bool focusable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (!is_enabled() || button != 0) return false;
        input.dragging = true;
        update_from_pos(pos);
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (!input.dragging) return false;
        update_from_pos(pos);
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        if (!input.dragging) return false;
        input.dragging = false;
        return true;
    }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (!is_enabled()) return false;
        const float range = std::fabs(max_value_ - min_value_);
        const float step = step_ > 0.0f ? step_ : std::max(1.0e-4f, range * 0.01f);
        const float page = step_ > 0.0f ? step_ * 10.0f : range * 0.1f;

        switch (key) {
            case event::KeyCode::Left:
            case event::KeyCode::Down:
                nudge(value_ - step);
                return true;
            case event::KeyCode::Right:
            case event::KeyCode::Up:
                nudge(value_ + step);
                return true;
            case event::KeyCode::PageDown:
                nudge(value_ - page);
                return true;
            case event::KeyCode::PageUp:
                nudge(value_ + page);
                return true;
            case event::KeyCode::Home:
                nudge(min_value_);
                return true;
            case event::KeyCode::End:
                nudge(max_value_);
                return true;
            default:
                return false;
        }
    }

    void on_focus_lost() override
    {
        input.dragging = false;
        Node::on_focus_lost();
    }

    // 显示用的数值文本
    std::string display_text() const
    {
        if (!format_.empty()) {
            try {
                return std::vformat(format_, std::make_format_args(value_));
            } catch (const std::format_error&) {
                // 用户给了非法格式：退回自动格式 不要让绘制抛异常
            }
        }
        return step_ >= 1.0f ? std::format("{:.0f}", value_) : std::format("{:.2f}", value_);
    }

private:
    struct StateColors
    {
        glm::vec4 frame_fill;
        glm::vec4 frame_border;
        glm::vec4 text;
    };

    StateColors colors_for(const Theme& t) const
    {
        Interaction frame_input = input;
        frame_input.dragging = false;
        const ControlState state = frame_input.state();
        const BoxStyle style = visual_style(StyleRole::Input, state);
        return {style.fill, style.border, style.text};
    }

    float range() const { return max_value_ - min_value_; }

    float normalized() const
    {
        const float span = range();
        if (std::fabs(span) < 1e-6f) return 0.0f;
        return std::clamp((value_ - min_value_) / span, 0.0f, 1.0f);
    }

    // 水平内边距：与上下边框内缩同源 四边视觉等距
    // grab 贴到框边缘时看起来像“贴死”了 留出 margin 才有呼吸
    float grab_margin(const Theme& t) const { return std::max(1.0f, t.border + 1.0f); }

    // 反解与绘制必须共用同一套映射（框边 ↔ 值的行程） 否则点哪儿 grab 不在哪儿
    struct Track
    {
        float start = 0.0f;  // grab 中心在值 0 处的位置
        float travel = 1.0f; // 值 0→1 中心可移动的距离
    };

    Track track(const Theme& t) const
    {
        const float width = grab_width(t);
        const float margin = grab_margin(t);
        // 窄控件下 2*margin + width 可能超过宽度：行程至少保留 1px 防除零
        const float travel = std::max(1.0f, bounds_.size.x - margin * 2.0f - width);
        return {bounds_.pos.x + margin + width * 0.5f, travel};
    }

    Rect grab_rect() const
    {
        const auto& t = ui_theme();
        const float width = grab_width(t);
        const float inset = std::max(1.0f, t.border + 1.0f);
        const float height = std::max(1.0f, bounds_.size.y - inset * 2.0f);
        const Track space = track(t);
        const float center = space.start + space.travel * normalized();
        return {{center - width * 0.5f, bounds_.pos.y + inset}, {width, height}};
    }

    // grab 宽度：ImGui 的 grab 宽度约为框高的 0.35（取主题可派生的量）
    // 上限要减去两侧 margin 否则窄控件里会溢到框外
    float grab_width(const Theme& t) const
    {
        const float margin = grab_margin(t);
        const float usable = std::max(1.0f, bounds_.size.x - margin * 2.0f);
        return std::clamp(t.control_height * 0.35f, 1.0f, usable);
    }

    void paint_value(graphics::DrawList& list, const Theme& t, const StateColors& colors) const
    {
        if (!show_value_) return;
        auto* atlas = font_atlas();
        if (atlas == nullptr) return;

        const std::string text = display_text();
        if (text.empty()) return;

        const float size = t.text_size;
        const glm::vec2 extent = atlas->measure(text, size);
        const float pad = std::max(2.0f, t.padding * 0.5f);
        const float x = bounds_.pos.x + (bounds_.size.x - extent.x) * 0.5f;
        const float y = bounds_.pos.y + (bounds_.size.y - atlas->line_height(size)) * 0.5f;

        // const glm::vec4 halo = glm::vec4{colors.frame_fill.r, colors.frame_fill.g,
        //                                  colors.frame_fill.b, 1.0f};
        // list.push_clip({bounds_.pos.x + pad, bounds_.pos.y,
        //                 std::max(0.0f, bounds_.size.x - pad * 2.0f), bounds_.size.y});
        // constexpr float kHalo = 1.0f;
        // for (const glm::vec2 offset : {glm::vec2{-kHalo, 0.0f}, glm::vec2{kHalo, 0.0f},
        //                                glm::vec2{0.0f, -kHalo}, glm::vec2{0.0f, kHalo}}) {
        //     atlas->append_text(list, x + offset.x, y + offset.y, size, text, halo);
        // }
        atlas->append_text(list, x, y, size, text, colors.text);
        list.pop_clip();
    }

    void update_from_pos(glm::vec2 pos)
    {
        // 与 grab_rect 共用同一份映射：点到 grab 中心就得到对应值
        const Track space = track(ui_theme());
        const float norm = std::clamp((pos.x - space.start) / space.travel, 0.0f, 1.0f);
        nudge(min_value_ + norm * range());
    }

    // 只在值真的变化时通知
    void nudge(float target)
    {
        const float before = value_;
        set_value(target);
        if (std::fabs(before - value_) <= 1.0e-6f) return;
        if (handler_) handler_(value_);
    }

    float preferred_width_ = 180.0f;
    float min_value_ = 0.0f;
    float max_value_ = 1.0f;
    float value_ = 0.0f;
    float step_ = 0.0f;
    bool show_value_ = true;
    std::string format_;
    std::function<void(float)> handler_;
};
} // namespace xel::ui
