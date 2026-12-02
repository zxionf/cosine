#pragma once

#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/geom/rect.hpp"
#include "ui/style/theme.hpp"

#include <glm/glm.hpp>

namespace xel::ui
{
// 绘制阶段上下文：一次绘制需要的外部依赖，聚成一个可传递的值。
//
// 为什么要有它：append_to(const DrawList&) 的老签名让每个控件自己去找主题、
// 字体图集与焦点可见性（`ui_theme()` / `font_atlas()` / `focus_visible()` 三处内部查）。
// 传递式的 PaintContext 让「一份状态 → 一次绘制」变成显式参数，
// 绘制函数不再读全局回退主题，也不再往控件里写状态。
//
// 注意：DrawList 仍由调用方持有（列表生命周期长于一次绘制），这里只存引用。
struct PaintContext
{
    graphics::DrawList& list;
    const Theme& theme;
    graphics::FontAtlas* atlas = nullptr;
    // 本次绘制的控件是否显示焦点环（由 Node::focus_visible() 在进入绘制前算好）。
    bool focus_visible = false;
    // 物理像素对齐开关（主题级）。
    bool snap = true;

    // 主题里解析出来的派生值，集中算一次，避免每个控件重复查表。
    float transition_seconds() const { return theme.transition_ms > 0.0f ? theme.transition_ms / 1000.0f : 0.0f; }
};
} // namespace xel::ui
