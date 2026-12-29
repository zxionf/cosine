#pragma once

#include "ui/geom/layout_metrics.hpp"
#include "ui/node.hpp"

#include <algorithm>

namespace xel::ui::layout
{
// 内容区（扣掉 padding）——只此一份 别在容器里重算
inline Rect content_rect(const Node& widget, Rect slot)
{
    const float pad_l = widget.padding_left();
    const float pad_t = widget.padding_top();
    return {
        {slot.pos.x + pad_l, slot.pos.y + pad_t},
        {std::max(0.0f, slot.size.x - pad_l - widget.padding_right()),
         std::max(0.0f, slot.size.y - pad_t - widget.padding_bottom())}
    };
}

inline bool same_rect(Rect a, Rect b)
{
    return a.pos == b.pos && a.size == b.size;
}

// 局部布局早退：子树不脏且 slot 未变时不重复向下 arrange
inline void arrange_child_if_needed(Node& child, Rect slot)
{
    if (!child.layout_dirty() && same_rect(child.bounds(), slot)) return;
    child.arrange(slot);
}

// 摆放 Positioned（absolute）子项：相对内容区原点 尺寸走 measure_child 的统一规则
inline void place_positioned_children(Node& parent, Rect content, glm::vec2 constraints)
{
    parent.for_each_child([&](Node& child) {
        if (child.display() != Node::Display::Positioned) return;
        const glm::vec2 size = Node::measure_child(child, constraints);
        arrange_child_if_needed(child, {{content.pos.x + child.absolute_pos().x,
                                         content.pos.y + child.absolute_pos().y},
                                        size});
    });
}
} // namespace xel::ui::layout
