#pragma once

#include "graphics/shapes.hpp"

#include "ui/geom/layout_metrics.hpp"
#include "ui/layout/layout_utils.hpp"
#include "ui/style/theme.hpp"
#include "ui/style/style.hpp"
#include "ui/node.hpp"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace xel::ui
{
// 可拖动分栏：两侧 pane + 中间手柄
//
// 不变量：两侧尺寸只有 solve() 一个解算入口
//   paint / handle_rect / cursor_at / 拖动 / arrange 全部读它
// 否则会出现「手柄画在一处、内容在另一处」：只用 ratio 或 fixed 像素算出来的位置
// 并不知道子项 min_size 的约束，而 arrange 里必须尊重 min_size
class Splitter : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Splitter; }
    enum class Orientation { Horizontal, Vertical };

    Splitter(float width, float height, Orientation orientation = Orientation::Horizontal)
        : orientation_{orientation}, preferred_width_{width}, preferred_height_{height}
    {}

    void set_panes(std::unique_ptr<Node> first, std::unique_ptr<Node> second)
    {
        clear_children();
        if (first) adopt(std::move(first));
        if (second) adopt(std::move(second));
        mark_layout_dirty();
    }

    bool hit_testable() const override { return true; }
    Overflow overflow() const override { return Overflow::Clip; }

    // 意图（不是解算结果）：窗口临时缩小导致不可行时这里保持原值
    // 这样恢复窗口后用户拖好的比例不会被永久改掉
    // 夹取只用常量护栏 不依赖当前 bounds_：否则构造期与运行期会得到不同结果
    void set_ratio(float ratio)
    {
        ratio_ = std::clamp(ratio, kMinRatio, kMaxRatio);
        fixed_first_ = -1.0f;
        fixed_second_ = -1.0f;
        mark_layout_dirty();
    }

    // 固定一侧的像素宽度（另一侧弹性） 传入非负值启用 -1 回到比例模式
    // 两者互斥：设一个会清掉另一个
    void set_fixed_first(float pixels)
    {
        fixed_first_ = pixels >= 0.0f ? pixels : -1.0f;
        fixed_second_ = -1.0f;
        mark_layout_dirty();
    }
    void set_fixed_second(float pixels)
    {
        fixed_second_ = pixels >= 0.0f ? pixels : -1.0f;
        fixed_first_ = -1.0f;
        mark_layout_dirty();
    }
    bool fixed_mode() const { return fixed_first_ >= 0.0f || fixed_second_ >= 0.0f; }
    float fixed_first() const { return fixed_first_; }
    float fixed_second() const { return fixed_second_; }
    float ratio() const { return ratio_; }

    // 当前解算出的第一块像素尺寸（已含 min_size 校正）
    // 外部要「所见即所得」的布局数值时读它 不要自己乘 ratio
    float solved_first() const { return solve(main_extent()).first; }

    // 当前尺寸下可用的比例区间（由两个子项的 min_size 推导）
    std::pair<float, float> ratio_limits() const
    {
        const float usable = usable_extent(main_extent());
        if (usable <= 0.0f) return {0.0f, 1.0f};
        const auto limits = feasible_first(usable);
        return {limits.first / usable, limits.second / usable};
    }

    void set_orientation(Orientation orientation)
    {
        if (orientation_ == orientation) return;
        orientation_ = orientation;
        mark_layout_dirty();
    }
    Orientation orientation() const { return orientation_; }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        if (child_count() == 0) return {preferred_width_, preferred_height_};

        const float handle = handle_size();
        const bool horizontal = orientation_ == Orientation::Horizontal;
        // 主轴约束按同一套解算分摊：两个 pane 不该各自拿到全量约束
        // （否则自然尺寸 = 两侧最大宽之和 父级会在 Hbox 里出现宽度震荡）
        const float extent = horizontal ? constraints.x : constraints.y;
        glm::vec2 first_limits{constraints};
        glm::vec2 second_limits{constraints};
        if (is_bounded(extent)) {
            const Pair pair = solve(extent);
            if (horizontal) {
                first_limits.x = pair.first;
                second_limits.x = pair.second;
            } else {
                first_limits.y = pair.first;
                second_limits.y = pair.second;
            }
        }

        float first = 0.0f;
        float second = 0.0f;
        float cross = 0.0f;
        if (child_count() >= 1) {
            const glm::vec2 cs = Node::measure_child(*child_at(0), first_limits);
            first = horizontal ? cs.x : cs.y;
            cross = std::max(cross, horizontal ? cs.y : cs.x);
        }
        if (child_count() >= 2) {
            const glm::vec2 cs = Node::measure_child(*child_at(1), second_limits);
            second = horizontal ? cs.x : cs.y;
            cross = std::max(cross, horizontal ? cs.y : cs.x);
        }
        const glm::vec2 natural = horizontal
            ? glm::vec2{first + second + handle, cross}
            : glm::vec2{cross, first + second + handle};
        return clamp_size(natural);
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);

        const bool horizontal = orientation_ == Orientation::Horizontal;
        const Pair pair = solve(horizontal ? slot.size.x : slot.size.y);
        const float handle = pair.handle;

        if (child_count() == 0) return;

        if (child_count() == 1) {
            // 单 pane 独占整块（不含手柄） 也就没有可拖的分界
            Node::measure_child(*child_at(0), slot.size);
            layout::arrange_child_if_needed(*child_at(0), slot);
            set_content_extent(slot.size);
            return;
        }

        // 先测量（子项要靠它更新内部度量，例如 ScrollView 的视口）再按 pane 几何安排
        if (horizontal) {
            const Rect first_slot{{slot.pos.x, slot.pos.y}, {pair.first, slot.size.y}};
            const Rect second_slot{{slot.pos.x + pair.first + handle, slot.pos.y},
                                   {pair.second, slot.size.y}};
            Node::measure_child(*child_at(0), first_slot.size);
            Node::measure_child(*child_at(1), second_slot.size);
            layout::arrange_child_if_needed(*child_at(0), first_slot);
            layout::arrange_child_if_needed(*child_at(1), second_slot);
        } else {
            const Rect first_slot{{slot.pos.x, slot.pos.y}, {slot.size.x, pair.first}};
            const Rect second_slot{{slot.pos.x, slot.pos.y + pair.first + handle},
                                   {slot.size.x, pair.second}};
            Node::measure_child(*child_at(0), first_slot.size);
            Node::measure_child(*child_at(1), second_slot.size);
            layout::arrange_child_if_needed(*child_at(0), first_slot);
            layout::arrange_child_if_needed(*child_at(1), second_slot);
        }
        set_content_extent(slot.size);
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        const auto& t = ui_theme();

        // 手柄几何与命中几何同源：都来自 solve()
        if (child_count() >= 2) {
            const Rect bar = handle_rect();
            const ControlState bar_state = Interaction{true, is_hovered(), input.dragging}.state();
            const BoxStyle bar_style = visual_style(StyleRole::Control, bar_state);
            glm::vec4 bar_color = t.splitter;
            if (bar_state == ControlState::Pressed) {
                bar_color = with_alpha(t.accent, 0.28f);
            } else if (bar_state == ControlState::Hovered) {
                bar_color = bar_style.fill;
            }
            const float bar_radius = corner_radius(t.radius_small);
            graphics::draw_rounded_rect(list, {bar.pos.x, bar.pos.y, bar.size.x, bar.size.y},
                                          bar_radius, bar_color);
            // 拖动反馈：描边强调色细环
            if (input.dragging) {
                graphics::draw_frame(list, {bar.pos.x, bar.pos.y, bar.size.x, bar.size.y},
                                              bar_radius, 1.0f, t.accent);
            }
        }

        // 裁剪与命中同口径：都按自身 bounds_
        const glm::vec4 clip{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        list.push_clip(clip);
        for (const auto& child : children()) {
            if (child->visible()) child->append_to(list);
        }
        list.pop_clip();
    }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (!is_enabled() || button != 0) return false;
        if (child_count() < 2 || !handle_hit_rect().contains(pos)) return false;
        input.dragging = true;
        return true;
    }

    CursorShape cursor_at(glm::vec2 pos) const override
    {
        if (!is_enabled() || child_count() < 2) return CursorShape::Arrow;
        if (!handle_hit_rect().contains(pos)) return CursorShape::Arrow;
        return orientation_ == Orientation::Horizontal ? CursorShape::ResizeEW
                                                       : CursorShape::ResizeNS;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (!input.dragging) return false;
        if (!is_enabled()) {
            input.dragging = false;
            return false;
        }
        const bool horizontal = orientation_ == Orientation::Horizontal;
        const float extent = main_extent();
        apply_drag(horizontal ? pos.x - bounds_.pos.x : pos.y - bounds_.pos.y, extent);
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        // 没在拖动就不要吞掉抬起：上层容器的点击语义不能被切断
        if (!input.dragging) return false;
        input.dragging = false;
        return true;
    }

    void on_focus_lost() override
    {
        Node::on_focus_lost();
        // 拖动中被打断（模态/移除焦点）必须复位 否则绘制一直停在拖动态
        input.dragging = false;
    }

private:
    struct Pair
    {
        float first = 0.0f;
        float second = 0.0f;
        float handle = 0.0f;
    };

    bool horizontal() const { return orientation_ == Orientation::Horizontal; }

    float main_extent() const { return horizontal() ? bounds_.size.x : bounds_.size.y; }

    // 手柄厚度来自主题：density 变化时跟着缩放
    float handle_size() const { return std::max(1.0f, ui_theme().splitter_handle); }

    // 手柄命中加宽：6px 的手柄很难点中 视觉宽度不变 只扩大热区
    Rect handle_hit_rect() const
    {
        Rect bar = handle_rect();
        const float slack = std::max(0.0f, (kMinHitThickness - (horizontal() ? bar.size.x
                                                                          : bar.size.y))
                                               * 0.5f);
        if (slack <= 0.0f) return bar;
        if (horizontal()) {
            bar.pos.x -= slack;
            bar.size.x += slack * 2.0f;
        } else {
            bar.pos.y -= slack;
            bar.size.y += slack * 2.0f;
        }
        return bar;
    }

    float usable_extent(float extent) const
    {
        return std::max(0.0f, extent - handle_size());
    }

    // 第一块的可行像素区间：min_size 与「不得塔缩」护栏的交集
    // 两侧最小值都放不下时按比例缩到可用长度（总和恒等于 usable 不出现负数）
    std::pair<float, float> feasible_first(float usable) const
    {
        if (usable <= 0.0f) return {0.0f, 0.0f};
        float first_min = 0.0f;
        float second_min = 0.0f;
        if (child_count() >= 1) {
            const glm::vec2 m = child_at(0)->min_size();
            first_min = horizontal() ? m.x : m.y;
        }
        if (child_count() >= 2) {
            const glm::vec2 m = child_at(1)->min_size();
            second_min = horizontal() ? m.x : m.y;
        }
        first_min = std::clamp(first_min, 0.0f, usable);
        second_min = std::clamp(second_min, 0.0f, usable);

        // 不能把一侧拖成 0：护栏比例保证两边总有一丝可见 / 可抓
        const float guard_lo = usable * kMinRatio;
        const float guard_hi = usable * kMaxRatio;

        if (first_min + second_min > usable) {
            // 两侧最小值已经放不下：按比例缩（保留相对需求 不把一侧挤成负数）
            const float total = first_min + second_min;
            const float scaled = usable * (first_min / total);
            return {scaled, scaled};
        }

        const float lower = std::clamp(std::max(guard_lo, first_min), 0.0f, usable);
        const float upper = std::clamp(std::min(guard_hi, usable - second_min), 0.0f, usable);
        return {lower, std::max(lower, upper)};
    }

    // 唯一解算入口
    Pair solve(float extent) const
    {
        Pair out;
        out.handle = handle_size();
        const float length = std::max(0.0f, extent);
        if (child_count() == 0) return out;
        if (child_count() == 1) {
            // 单 pane 独占整块 手柄不存在
            out.first = length;
            out.handle = 0.0f;
            return out;
        }

        const float usable = std::max(0.0f, length - out.handle);
        const auto limits = feasible_first(usable);

        float desired = usable * ratio_;
        if (fixed_first_ >= 0.0f) desired = fixed_first_;
        else if (fixed_second_ >= 0.0f) desired = usable - fixed_second_;

        out.first = std::clamp(desired, limits.first, limits.second);
        out.second = usable - out.first;
        return out;
    }

    // 拖动：先按可行区间夹取再写回 保证「状态 == 解算结果」
    // （只写意图不夹取会让手柄停在指针处而内容停在上限 两者永久错位）
    void apply_drag(float relative, float extent)
    {
        const float usable = usable_extent(extent);
        if (usable <= 0.0f) return;
        const auto limits = feasible_first(usable);
        const float first = std::clamp(relative, limits.first, limits.second);

        if (fixed_first_ >= 0.0f) {
            fixed_first_ = first;
        } else if (fixed_second_ >= 0.0f) {
            fixed_second_ = usable - first;
        } else {
            ratio_ = first / usable;
        }
        mark_layout_dirty();
    }

    // 视觉手柄矩形（不含扩展热区）
    Rect handle_rect() const
    {
        const Pair pair = solve(main_extent());
        if (horizontal()) {
            return {{bounds_.pos.x + pair.first, bounds_.pos.y},
                    {pair.handle, bounds_.size.y}};
        }
        return {{bounds_.pos.x, bounds_.pos.y + pair.first},
                {bounds_.size.x, pair.handle}};
    }

    static constexpr float kMinHitThickness = 12.0f;
    // 比例护栏：任一侧不得小于/大于这两个比例（防塔缩）
    static constexpr float kMinRatio = 0.1f;
    static constexpr float kMaxRatio = 0.9f;

    Orientation orientation_ = Orientation::Horizontal;
    // 意图状态：ratio 与两个 fixed 互斥
    float ratio_ = 0.5f;
    float fixed_first_ = -1.0f;
    float fixed_second_ = -1.0f;
    float preferred_width_ = 400.0f;
    float preferred_height_ = 300.0f;
};
} // namespace xel::ui
