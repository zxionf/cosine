#pragma once

#include "ui/layout/scroll_mode.hpp"

#include <algorithm>
#include <cmath>

namespace xel::ui
{
// 单轴滚动状态：值 / 目标 / 可视与内容尺寸 / 平滑逼近 / 像素对齐
//
// 全仓唯一的滚动实现：ScrollView（两轴各一份）与 ListView（一轴）共用
// 平滑算法、Fast 收尾、snap 阈值、步长在这里只写一次——
// 两个容器各自再抄一遍会导致「同一个 Table 换宿主就换手感」
class ScrollState
{
public:
    void set_mode(ScrollMode mode) { mode_ = mode; }
    ScrollMode mode() const { return mode_; }

    void set_smoothing(float seconds) { smoothing_ = std::max(0.0f, seconds); }
    float smoothing() const { return smoothing_; }

    // 滚轮步长（像素/格）：Line 用 line_step，Smooth/Fast 用 speed
    // 未显式设置时由调用方从主题填（theme.wheel_step）
    void set_speed(float pixels) { speed_ = std::max(0.0f, pixels); }
    float speed() const { return speed_; }
    void set_line_step(float pixels) { line_step_ = std::max(0.0f, pixels); }
    float line_step() const { return line_step_; }
    // 一次设置两档（主题里两者同源，容器不必分别判断）
    void set_steps(float smooth_step, float line_step)
    {
        set_speed(smooth_step);
        set_line_step(line_step);
    }
    float step() const { return mode_ == ScrollMode::Line ? line_step_ : speed_; }

    // 视口/内容尺寸变了就重新夹取 避免窗口缩小后停在越界位置
    void set_range(float viewport, float content)
    {
        viewport_ = std::max(0.0f, viewport);
        content_ = std::max(0.0f, content);
        offset_ = clamp(offset_);
        target_ = clamp(target_);
    }
    float viewport() const { return viewport_; }
    float content() const { return content_; }
    float max_offset() const { return std::max(0.0f, content_ - viewport_); }
    bool scrollable() const { return max_offset() > 0.0f; }

    float offset() const { return offset_; }
    float target() const { return target_; }
    // 像素对齐：内容定位与行绘制用它 避免行停在半像素上多出一条溢出像素
    float snapped_offset() const { return std::round(offset_); }

    // 立即到位（键盘、程序化设置、结构变化）
    void jump_to(float value)
    {
        offset_ = clamp(value);
        target_ = offset_;
    }

    // 滚轮/翻页：immediate=true 时直接到位 否则只改目标由 update() 逼近
    // 返回值表示目标是否变化（false = 已在边界 让滚轮继续冒泡给外层容器）
    bool scroll_by(float delta, bool immediate)
    {
        if (immediate) {
            const float before = offset_;
            jump_to(offset_ + delta);
            return std::fabs(offset_ - before) > 0.001f;
        }
        const float before = target_;
        target_ = clamp(target_ + delta);
        idle_ = 0.0f;
        return std::fabs(target_ - before) > 0.001f;
    }

    // 滚轮格数 → 像素步长；Line 模式立即到位
    bool wheel(float steps)
    {
        const float before = target_;
        target_ = clamp(target_ + steps * step());
        idle_ = 0.0f;
        if (mode_ == ScrollMode::Line) offset_ = target_;
        return std::fabs(target_ - before) > 0.001f;
    }

    // 平滑逼近目标（指数衰减 + Fast 收尾 + snap 阈值）返回是否仍在动画中
    bool update(float dt)
    {
        if (mode_ == ScrollMode::Line || dt <= 0.0f) return false;
        if (!scrollable()) {
            offset_ = 0.0f;
            target_ = 0.0f;
            return false;
        }
        const float diff = target_ - offset_;
        if (std::fabs(diff) < 0.01f) {
            idle_ = 0.0f;
            return false;
        }
        idle_ += dt;

        // 帧率无关的指数逼近：同样的总时长 不同 dt 分割不影响收敛轨迹
        float tau = smoothing_;
        float snap = 0.25f;
        if (mode_ == ScrollMode::Fast) {
            // 基础时间常数更小；停止输入 0.1s 后再减半 做到「一停就定」
            tau = std::max(0.03f, smoothing_ * 0.4f);
            snap = 0.5f;
            if (idle_ > 0.1f) tau *= 0.5f;
        }

        const float k = tau > 0.0f ? (1.0f - std::exp(-dt / tau)) : 1.0f;
        offset_ = clamp(offset_ + diff * k);
        // 接近目标时吸附 避免无限逼近停在亚像素上
        if (std::fabs(target_ - offset_) < snap) offset_ = target_;
        return true;
    }

private:
    float clamp(float value) const { return std::clamp(value, 0.0f, max_offset()); }

    ScrollMode mode_ = ScrollMode::Smooth;
    float smoothing_ = 0.12f;
    float speed_ = 40.0f;
    float line_step_ = 40.0f;
    float viewport_ = 0.0f;
    float content_ = 0.0f;
    float offset_ = 0.0f;
    float target_ = 0.0f;
    float idle_ = 0.0f;
};
} // namespace xel::ui
