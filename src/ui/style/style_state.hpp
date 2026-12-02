#pragma once

#include "ui/style/style.hpp"       // lerp_style / ease_out_quad / Theme::style（含 theme.hpp）
#include "ui/style/widget_style.hpp" // StyleTransition / StyleSlot

#include <cstdint>

namespace xel::ui
{
// 样式过渡部件：一个控件各角色的 from/to/progress + 过渡推进逻辑。
//
// 渲染期只读（visual_style），推进由 advance() 显式调用；槽为 mutable 以兼容
// const 渲染路径（visual_style 是 const，但首次请求要写槽）。
// 主题 revision 变化时整组槽重建：换主题/密度/过渡时长不做淡入。
class StyleState
{
public:
    // 渲染期入口：把 (role, state) 解析成最终外观（含过渡插值）。
    BoxStyle visual_style(const Theme& theme, std::uint64_t theme_revision, StyleRole role,
                          ControlState state, float transition_seconds) const;
    bool transition_active() const { return transition_.any_active(); }

    // 推进所有槽的过渡进度（每帧由宿主调用一次）。
    void advance(float dt, float transition_seconds);

private:
    mutable StyleTransition transition_;
};
} // namespace xel::ui
