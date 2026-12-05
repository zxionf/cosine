#pragma once

#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/geom/rect.hpp"
#include "ui/style/theme.hpp"

#include <glm/glm.hpp>

namespace xel::ui
{
struct PaintContext
{
    graphics::DrawList& list;
    const Theme& theme;
    graphics::FontAtlas* atlas = nullptr;
    // 本次绘制的控件是否显示焦点环（由 Node::focus_visible() 在进入绘制前算好）
    bool focus_visible = false;
    // 物理像素对齐开关（主题级）
    bool snap = true;

    // 主题里解析出来的派生值，集中算一次，避免每个控件重复查表
    float transition_seconds() const { return theme.transition_ms > 0.0f ? theme.transition_ms / 1000.0f : 0.0f; }
};
} // namespace xel::ui
