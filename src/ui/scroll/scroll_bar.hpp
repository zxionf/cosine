#pragma once

#include "ui/geom/rect.hpp"

#include <glm/glm.hpp>

namespace xel::ui
{
enum class ScrollbarVisibility
{
    Auto,
    OnFocus,
    Always,
    Never,
};

enum class ScrollbarPlacement
{
    Overlay,
    Reserve,
};

// 滚动条几何：纯值 不含状态、不认识树与主题
// 主题参数由调用方显式传入 所以它可以在 UI 之外被单测
struct ScrollBarStyle
{
    float width = 8.0f;       // 轨道粗细
    float min_thumb = 20.0f;  // 滑块最小长度
    float margin = 0.0f;      // 与容器边缘的间距 默认 0 紧贴边缘
    float hit_width = 12.0f;  // 鼠标命中区域宽度 可大于视觉宽度
};

struct ScrollBarGeometry
{
    Rect track{};
    Rect thumb{};
    Rect hit_track{};

    // bounds     容器矩形（滚动条贴在它的右/下边）
    // viewport   可视区尺寸；content 内容尺寸（都按轴取值）
    // offset     当前滚动位置；max_scroll 可滚动上限
    // vertical   true = 右侧竖条 false = 底部横条
    // has_other  另一轴是否也显示滚动条（要给它让位）
    static ScrollBarGeometry resolve(Rect bounds, float viewport, float content, float offset,
                                     float max_scroll, bool vertical, bool has_other,
                                     const ScrollBarStyle& style);
};

// 拖动状态机：记下按下滑块时的位置与滚动量 移动时换算成新的偏移
class ScrollBarDrag
{
public:
    enum class Axis
    {
        None,
        Vertical,
        Horizontal,
    };

    void begin(Axis axis, float pointer, float offset);
    void end() { axis_ = Axis::None; }
    bool active() const { return axis_ != Axis::None; }
    Axis axis() const { return axis_; }

    // 按指针位移算出新偏移（已 clamp 到 [0, max_scroll]）
    float update(float pointer, float max_scroll, const ScrollBarGeometry& geometry) const;

private:
    Axis axis_ = Axis::None;
    float start_pointer_ = 0.0f;
    float start_offset_ = 0.0f;
};
} // namespace xel::ui
