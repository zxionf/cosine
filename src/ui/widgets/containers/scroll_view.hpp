#pragma once

#include "ui/node.hpp"
#include "ui/layout/scroll_mode.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/scroll/scroll_bar.hpp"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

namespace xel::ui
{
class ScrollView : public Node {
public:
    NodeRole semantics_role() const override { return NodeRole::ScrollView; }
    enum class Axis { Vertical, Horizontal, Both };

    ScrollView();
    ~ScrollView() override = default;

    void set_axis(Axis a)          { axis_ = a; mark_layout_dirty(); }
    // 始终预留滚动条宽度 避免滚动条出现/消失时内容宽度跳动
    void set_stable_gutter(bool enabled)
    {
        if (stable_gutter_ == enabled) return;
        stable_gutter_ = enabled;
        mark_layout_dirty();
    }
    bool stable_gutter() const { return stable_gutter_; }

    ScrollbarPlacement scrollbar_placement() const { return placement_; }
    void set_scrollbar_placement(ScrollbarPlacement placement)
    {
        if (placement_ == placement) return;
        placement_override_ = true;
        placement_ = placement;
        mark_layout_dirty();
    }

    ScrollbarVisibility scrollbar_visibility() const { return visibility_mode_; }
    void set_scrollbar_visibility(ScrollbarVisibility mode);

    void set_scrollbar_fade_duration(float seconds)
    {
        fade_override_ = true;
        fade_duration_ = std::max(0.0f, seconds);
    }
    float scrollbar_fade_duration() const { return fade_duration_; }
    void set_scrollbar_fade_delay(float seconds)
    {
        fade_override_ = true;
        fade_delay_ = std::max(0.0f, seconds);
    }
    float scrollbar_fade_delay() const { return fade_delay_; }
    float scrollbar_opacity() const { return scrollbar_alpha_; }

    void set_content(std::unique_ptr<Node> content);
    Node* content() const { return content_; }
    // 内容区按给定视口重新测量 返回 scrollbar 占宽后的 content_size_（供 ScrollPanel.measure 使用）
    glm::vec2 measure_content(glm::vec2 viewport);
    void set_content_observer(std::function<void(Node*)> observer)
    {
        content_observer_ = std::move(observer);
    }

    glm::vec2 content_size() const { return content_size_; }
    // 可滚动区域（Overlay 下等于完整 bounds；Reserve/gutter 下扣除预留滚动条）
    glm::vec2 viewport_size() const { return viewport_; }

    float scroll_offset()   const { return scroll_.offset(); }
    float scroll_offset_x() const { return scroll_x_.offset(); }
    glm::vec2 scroll_offset_vec() const { return {scroll_x_.offset(), scroll_.offset()}; }
    void set_scroll_offset(glm::vec2 offset);

    // 滚动模式：Smooth = 滚轮只改目标、实际位置平滑逼近；Line = 立即到位
    // 显式设置后会覆盖 theme.scroll_mode；未设置时跟随主题
    void set_scroll_mode(ScrollMode mode)
    {
        scroll_mode_ = mode;
        scroll_mode_override_ = true;
        scroll_.set_mode(mode);
        scroll_x_.set_mode(mode);
    }
    ScrollMode scroll_mode() const { return scroll_mode_; }
    void set_scroll_smoothing(float seconds)
    {
        smoothing_ = seconds > 0.0f ? seconds : 0.0f;
        scroll_.set_smoothing(smoothing_);
        scroll_x_.set_smoothing(smoothing_);
    }
    float scroll_smoothing() const { return smoothing_; }
    void set_scroll_speed(float pixels_per_step)
    {
        scroll_speed_ = pixels_per_step;
        scroll_speed_override_ = true;
        scroll_.set_steps(scroll_speed_, scroll_.line_step());
        scroll_x_.set_steps(scroll_speed_, scroll_x_.line_step());
    }
    float scroll_speed() const { return scroll_speed_; }
    void set_scroll_line_step(float pixels_per_line)
    {
        line_step_ = pixels_per_line;
        line_step_override_ = true;
        scroll_.set_steps(scroll_.speed(), line_step_);
        scroll_x_.set_steps(scroll_x_.speed(), line_step_);
    }
    float scroll_line_step() const { return line_step_; }
    glm::vec2 scroll_target() const { return {scroll_x_.target(), scroll_.target()}; }

    // 滚动条逻辑需要/视觉可见/几何 供测试与命中使用
    bool scrollbar_needed(bool vertical) const;
    bool scrollbar_visible(bool vertical) const;
    Rect scrollbar_track_rect(bool vertical) const;
    Rect scrollbar_thumb_rect(bool vertical) const;
    Rect scrollbar_hit_rect(bool vertical) const;
    float reserved_scrollbar_extent(bool vertical) const;

    glm::vec2 measure(glm::vec2 constraints) override;
    void      arrange(Rect slot) override;

    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    void on_mouse_leave() override;
    bool on_key_down(event::KeyCode key, event::Modifier mods) override;
    void on_focus_gained() override;
    void on_focus_lost() override;
    bool on_update(float dt) override;

    bool hit_testable() const override { return true; }
    bool hit_test_priority(glm::vec2 pos) const override;
    bool focusable() const override { return true; }
    Overflow overflow() const override { return Overflow::Scroll; }

    void paint(PaintContext& ctx) const override;

private:
    glm::vec2 content_constraints(glm::vec2 constraints) const;
    float max_scroll(bool vertical) const;
    ScrollBarStyle scrollbar_style() const;
    ScrollBarGeometry scrollbar_geometry(bool vertical) const;
    bool scrollbar_hit_allowed() const;
    bool scrollbar_interactive(bool vertical) const;
    bool thumb_hit(const ScrollBarGeometry& geometry, bool vertical, glm::vec2 pos) const;
    void update_metrics(glm::vec2 outer);
    void place_content();
    void sync_theme();
    void note_scroll_activity();
    bool update_scrollbar_fade(float dt);
    bool target_visible() const;

    Node*   content_ = nullptr;
    glm::vec2 content_size_{};
    glm::vec2 viewport_{};
    ScrollState scroll_;
    ScrollState scroll_x_;
    ScrollMode scroll_mode_ = ScrollMode::Smooth;
    bool scroll_mode_override_ = false;
    float smoothing_ = 0.12f;
    float scroll_speed_ = 40.0f;
    float line_step_ = 40.0f;
    bool scroll_speed_override_ = false;
    bool line_step_override_ = false;
    Axis axis_ = Axis::Vertical;
    bool needed_v_ = false;
    bool needed_h_ = false;
    bool stable_gutter_ = false;
    ScrollbarPlacement placement_ = ScrollbarPlacement::Overlay;
    ScrollbarVisibility visibility_mode_ = ScrollbarVisibility::Auto;
    float fade_delay_ = 0.5f;
    float fade_duration_ = 0.2f;
    float scrollbar_alpha_ = 1.0f;
    float scrollbar_idle_ = 0.0f;
    bool scrollbar_timer_started_ = false;
    bool visibility_override_ = false;
    bool placement_override_ = false;
    bool fade_override_ = false;

    ScrollBarDrag drag_;
    bool scrollbar_hovered_ = false;
    std::function<void(Node*)> content_observer_;
};
} // namespace xel::ui
