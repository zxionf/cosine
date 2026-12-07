#pragma once

#include "ui/style/theme.hpp"
#include "ui/node.hpp"
#include "ui/layout/scroll_mode.hpp"
#include "ui/layout/scroll_state.hpp"
#include "ui/scroll/scroll_bar.hpp"
#include "ui/scroll/scroll_bar_style.hpp"

#include <vector>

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
    void set_content(std::unique_ptr<Node> content);

    glm::vec2 content_size() const { return content_size_; }
    // 可滚动区域（已扣除可见滚动条占用的空间）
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
    // 平滑时间常数（秒）；0 = 立即到位
    void set_scroll_smoothing(float seconds)
    {
        smoothing_ = seconds > 0.0f ? seconds : 0.0f;
        scroll_.set_smoothing(smoothing_);
        scroll_x_.set_smoothing(smoothing_);
    }
    float scroll_smoothing() const { return smoothing_; }
    // Smooth 模式每格滚轮的像素步长
    void set_scroll_speed(float pixels_per_step)
    {
        scroll_speed_ = pixels_per_step;
        scroll_speed_override_ = true;
        scroll_.set_steps(scroll_speed_, scroll_.line_step());
        scroll_x_.set_steps(scroll_speed_, scroll_x_.line_step());
    }
    float scroll_speed() const { return scroll_speed_; }
    // Line 模式每格滚轮的像素步长
    void set_scroll_line_step(float pixels_per_line)
    {
        line_step_ = pixels_per_line;
        line_step_override_ = true;
        scroll_.set_steps(scroll_.speed(), line_step_);
        scroll_x_.set_steps(scroll_x_.speed(), line_step_);
    }
    float scroll_line_step() const { return line_step_; }
    // 目标偏移（Smooth 模式下 offset 会向它收敛）
    glm::vec2 scroll_target() const { return {scroll_x_.target(), scroll_.target()}; }

    // 滚动条可见性与几何 供测试与命中使用
    bool scrollbar_visible(bool vertical) const;
    Rect scrollbar_track_rect(bool vertical) const;
    Rect scrollbar_thumb_rect(bool vertical) const;

    glm::vec2 measure(glm::vec2 constraints) override;
    void      arrange(Rect slot) override;

    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    void on_mouse_leave() override;
    void on_update(float dt) override;

    bool hit_testable() const override { return true; }
    Overflow overflow() const override { return Overflow::Scroll; }


    void paint(PaintContext& ctx) const override;

private:
    glm::vec2 content_constraints(glm::vec2 constraints) const;
    float max_scroll(bool vertical) const;
    ScrollBarStyle scrollbar_style() const;
    ScrollBarGeometry scrollbar_geometry(bool vertical) const;
    // 计算 content_size_ / viewport_ / 滚动条可见性
    void update_metrics(glm::vec2 outer);
    void place_content();
    // 主题回读：未显式覆盖的档位跟随主题
    void sync_theme();

    // children_ 持有内容 content_ 是非拥有别名 供布局与绘制使用
    Node*   content_ = nullptr;
    glm::vec2 content_size_{};
    glm::vec2 viewport_{};
    // 两轴各一份单轴状态：平滑算法只存在于 ScrollState
    ScrollState scroll_;   // 纵轴
    ScrollState scroll_x_; // 横轴
    ScrollMode scroll_mode_ = ScrollMode::Smooth;
    bool scroll_mode_override_ = false;
    float smoothing_ = 0.12f;
    float scroll_speed_ = 40.0f;
    float line_step_ = 40.0f;
    bool scroll_speed_override_ = false;
    bool line_step_override_ = false;
    Axis      axis_ = Axis::Vertical;
    bool      show_v_ = false;
    bool      show_h_ = false;
    bool      stable_gutter_ = false;

    ScrollBarDrag drag_;
    bool scrollbar_hovered_ = false;
};
} // namespace xel::ui
