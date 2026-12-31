#pragma once

#include "graphics/shapes.hpp"

#include "events/event.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/scroll/scroll_bar.hpp"
#include "ui/scroll/scroll_bar_style.hpp"
#include "ui/style/style.hpp"
#include "ui/style/theme.hpp"
#include "ui/node.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <utility>

namespace xel::ui
{
// 行列表的行为基元：滚动、选中、键盘、可见行计算
// 子类只实现「有多少行」和「怎么画一行」 多列/缩进/文件系统语义都留在子类
class ListView : public Node
{
public:
    // 语义：列表类（Table / TreeView 会覆写为更具体的 role）
    NodeRole semantics_role() const override { return NodeRole::List; }
    void set_row_height(float height)
    {
        row_height_ = std::max(12.0f, height);
        mark_layout_dirty();
    }
    float row_height() const { return row_height_; }

    // 始终预留滚动条宽度 避免滚动条出现/消失时列宽跳动
    void set_stable_gutter(bool enabled)
    {
        if (stable_gutter_ == enabled) return;
        stable_gutter_ = enabled;
        mark_layout_dirty();
    }
    bool stable_gutter() const { return stable_gutter_; }

    int selected() const { return selected_; }
    void set_selected(int index, bool notify = true)
    {
        const int count = static_cast<int>(item_count());
        if (count <= 0) {
            selected_ = -1;
            return;
        }
        const int clamped = std::clamp(index, 0, count - 1);
        if (clamped == selected_) return;
        selected_ = clamped;
        ensure_selected_visible();
        if (notify && on_select_) on_select_(selected_);
    }
    // 清空选中 set_selected(-1) 会按契约夹到第一行 不能用来清空
    void clear_selection(bool notify = true)
    {
        if (selected_ < 0) return;
        selected_ = -1;
        if (notify && on_select_) on_select_(-1);
    }
    void set_on_select(std::function<void(int)> handler) { on_select_ = std::move(handler); }

    void set_scroll_mode(ScrollMode mode) { scroll_.set_mode(mode); }
    ScrollMode scroll_mode() const { return scroll_.mode(); }
    void set_scroll_smoothing(float seconds) { scroll_.set_smoothing(seconds); }
    float scroll_smoothing() const { return scroll_.smoothing(); }
    // 滚轮步长：默认跟随主题 未显式设置时每帧从主题回读
    void set_scroll_speed(float pixels) { scroll_.set_speed(pixels); speed_override_ = true; }
    float scroll_target() const { return scroll_.target(); }
    float scroll_offset() const { return scroll_.offset(); }
    // 程序化恢复滚动位置 结构重建后使用
    // 注意：jump_to 会同时把 target 同步到同位置 平滑动画只能重新开始
    void set_scroll_offset(float offset)
    {
        sync_scroll_range();
        scroll_.jump_to(offset);
    }
    // 结构重建后恢复滚动：offset 与 target 分开写
    // 只用 set_scroll_offset 会把正在进行的平滑滚动“吃掉”（target 被拉回当前位置）
    void restore_scroll(float offset, float target)
    {
        sync_scroll_range();
        scroll_.jump_to(offset);
        scroll_.scroll_by(target - offset, false);
    }

    // 子类实现：条目总数与单行绘制（背景/斑马纹由子类决定 基类不介入）
    virtual std::size_t item_count() const = 0;
    virtual void draw_row(graphics::DrawList& list, std::size_t index, Rect row,
                          bool selected) const = 0;

    bool focusable() const override { return true; }

    // 视口高度：默认整块控件高度；带表头的子类（Table）覆写为内容区高度
    virtual float viewport_height() const { return bounds_.size.y; }

    // 基类不直接绘制：子类在 append_to 里用 draw_row 画自己的行
    // （Node 继承自 Drawable append_to 是纯虚 这里必须给一个空实现）
    void paint(PaintContext&) const override {}

    // 子类决定尺寸来源（Table 用 min_size TreeView 用 min/max）
    // 默认（首选尺寸 + clamp）由 Node 提供

    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override
    {
        if (!bounds_.contains(pos)) return false;
        if (!scrollable()) return false;
        sync_scroll_range();
        // 步长与平滑都交给 ScrollState（与 ScrollView 同一实现）
        return scroll_.wheel(-delta.y);
    }

    bool on_update(float dt) override { return scroll_.update(dt); }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (item_count() == 0) return false;
        switch (key) {
        case event::KeyCode::Up:
            set_selected(selected_ < 0 ? 0 : selected_ - 1);
            return true;
        case event::KeyCode::Down:
            set_selected(selected_ + 1);
            return true;
        case event::KeyCode::Home:
            set_selected(0);
            return true;
        case event::KeyCode::End:
            set_selected(static_cast<int>(item_count()) - 1);
            return true;
        default:
            return false;
        }
    }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (button != 0 || !scrollbar_contains(pos)) return false;
        scrollbar_hovered_ = true;
        sync_scroll_range();
        const ScrollBarGeometry geometry = scrollbar_geometry();
        const Rect& thumb = geometry.thumb;
        const bool on_thumb = pos.x >= geometry.hit_track.pos.x
            && pos.x <= geometry.hit_track.pos.x + geometry.hit_track.size.x
            && pos.y >= thumb.pos.y && pos.y <= thumb.pos.y + thumb.size.y;
        if (on_thumb) {
            drag_.begin(ScrollBarDrag::Axis::Vertical, pos.y, scroll_.offset());
        } else {
            const float page = std::max(1.0f, viewport_height()) * 0.9f;
            scroll_.scroll_by(pos.y < thumb.pos.y ? -page : page, true);
        }
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        scrollbar_hovered_ = scrollbar_contains(pos);
        if (!drag_.active()) return false;
        const ScrollBarGeometry geometry = scrollbar_geometry();
        scroll_.jump_to(drag_.update(pos.y, scroll_.max_offset(), geometry));
        return true;
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        if (!drag_.active()) return false;
        drag_.end();
        return true;
    }

    void on_mouse_leave() override { scrollbar_hovered_ = false; }

    // ── 右键上报 ──
    // UI 层不认识 MenuItem（它在 widgets/composites）也不该知道菜单内容：
    // 只上报「哪一行 + 在哪」，内容由产品层组装（ContextMenuBuilder）
    // 行号 -1 表示空行/表头/滚动条区域
    void set_on_context_menu(std::function<void(int row, glm::vec2 pos)> handler)
    {
        on_context_menu_ = std::move(handler);
    }

    bool on_right_click(glm::vec2 pos) override
    {
        if (!on_context_menu_) return false;
        // 右键先改选中：菜单动作必须有明确对象（与桌面惯例一致）
        const int row = row_at_pos(pos);
        if (row >= 0) set_selected(row);
        on_context_menu_(row, pos);
        return true;
    }

protected:
    // 右键命中行：基类不定义（body 顶部由子类决定）子类按需覆写
    virtual int row_at_pos(glm::vec2) const { return -1; }
    // 列表可绘制/可滚动区域 Table 会覆写为表头下方
    virtual Rect list_body() const { return {bounds_.pos, bounds_.size}; }

    float scrollbar_width() const
    {
        const auto style = make_scrollbar_style(ui_theme());
        return (content_height() > list_body().size.y + 0.5f || stable_gutter_)
            ? style.width + style.margin
            : 0.0f;
    }
    bool scrollbar_visible() const { return content_height() > list_body().size.y + 0.5f; }

    ScrollBarGeometry scrollbar_geometry() const
    {
        const Rect body = list_body();
        const float content = content_height();
        const float max_scroll = std::max(0.0f, content - body.size.y);
        return ScrollBarGeometry::resolve(body, body.size.y, content, scroll_.offset(),
                                          max_scroll, true, false, make_scrollbar_style(ui_theme()));
    }
    Rect scrollbar_track() const { return scrollbar_geometry().track; }
    Rect scrollbar_thumb() const { return scrollbar_geometry().thumb; }
    Rect scrollbar_hit_rect() const { return scrollbar_geometry().hit_track; }
    bool scrollbar_contains(glm::vec2 pos) const
    {
        return scrollbar_visible() && scrollbar_hit_rect().contains(pos);
    }
    float content_height() const
    {
        return static_cast<float>(item_count()) * row_height_;
    }
    bool scrollable() const { return content_height() > viewport_height(); }

    void sync_scroll_range()
    {
        if (!speed_override_) scroll_.set_steps(ui_theme().wheel_step, ui_theme().wheel_step);
        scroll_.set_range(viewport_height(), content_height());
    }

    // 像素对齐的滚动偏移：行绘制与命中都用它 避免行停在半像素上多出一条溢出像素
    float snapped_offset() const { return std::round(scroll_.offset()); }

    // 第一行可见行号（基于 snapped_offset 与绘制一致）
    std::size_t first_visible_row() const
    {
        if (row_height_ <= 0.0f) return 0;
        const float snap = snapped_offset();
        return static_cast<std::size_t>(std::max(0.0f, snap) / row_height_);
    }
    // 可见行数（多算一行 避免底部露出半行）
    std::size_t visible_row_count() const
    {
        if (row_height_ <= 0.0f) return 0;
        return static_cast<std::size_t>(viewport_height() / row_height_) + 1;
    }
    // 第 index 行的顶部 y（相对 body_top） 与 first_visible_row 共用同一 snap
    float row_y(std::size_t index, float body_top) const
    {
        return body_top + static_cast<float>(index) * row_height_ - snapped_offset();
    }
    // 命中测试：给定 body_top 与逻辑 y 返回行号（越界 -1） 与绘制共用同一 snap
    int row_at(float y, float body_top) const
    {
        if (row_height_ <= 0.0f) return -1;
        const float local = y - body_top + snapped_offset();
        const int row = static_cast<int>(std::floor(local / row_height_));
        if (row < 0 || row >= static_cast<int>(item_count())) return -1;
        return row;
    }

    // 统一行绘制循环：子类在 append_to 里画完表头/背景后调用
    // 循环、可见窗口、像素对齐、越界裁剪都在基类 子类只填 draw_row
    void append_rows(graphics::DrawList& list, Rect body) const
    {
        for (std::size_t row = first_visible_row(); row < item_count(); ++row) {
            const float y = row_y(row, body.pos.y);
            if (y + row_height_ < body.pos.y) continue;
            if (y > body.pos.y + body.size.y) break;
            draw_row(list, row, Rect{{body.pos.x, y}, {body.size.x, row_height_}},
                     static_cast<int>(row) == selected_);
        }
    }

    void ensure_selected_visible()
    {
        if (selected_ < 0) return;
        if (viewport_height() <= 0.0f) {
            scroll_.jump_to(0.0f);
            return;
        }
        sync_scroll_range();
        const float top = static_cast<float>(selected_) * row_height_;
        const float bottom = top + row_height_;
        float target = scroll_.offset();
        if (top < target) target = top;
        else if (bottom > target + viewport_height()) target = bottom - viewport_height();
        scroll_.jump_to(target);
    }

    // 垂直滚动条：Table/TreeView 共用同一份几何与状态
    void draw_scrollbar(graphics::DrawList& list) const
    {
        if (!scrollbar_visible()) return;
        const auto& t = ui_theme();
        const ScrollBarGeometry geometry = scrollbar_geometry();
        const float bar_radius = corner_radius(t.radius_pill);
        const BoxStyle track_style = t.style(
            StyleRole::Track,
            scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal);
        graphics::draw_rounded_rect(list, {geometry.track.pos.x, geometry.track.pos.y,
                                             geometry.track.size.x, geometry.track.size.y},
                                      bar_radius, track_style.fill);

        const BoxStyle thumb_style = visual_style(
            StyleRole::Thumb,
            drag_.active() ? ControlState::Pressed
                           : (scrollbar_hovered_ ? ControlState::Hovered : ControlState::Normal));
        graphics::draw_rounded_rect(list, {geometry.thumb.pos.x, geometry.thumb.pos.y,
                                             geometry.thumb.size.x, geometry.thumb.size.y},
                                      bar_radius, thumb_style.fill);
    }

    ScrollState scroll_;
    ScrollBarDrag drag_;
    bool stable_gutter_ = false;
    mutable bool scrollbar_hovered_ = false;
    int selected_ = -1;
    float row_height_ = 32.0f;
    bool speed_override_ = false;
    std::function<void(int)> on_select_;
    std::function<void(int, glm::vec2)> on_context_menu_;
};
} // namespace xel::ui
