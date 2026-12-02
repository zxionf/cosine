#pragma once

#include "ui/element/node.hpp"

#include <glm/glm.hpp>

namespace xel::ui::layout
{
// 容器测量子项的唯一入口（唯一实现）。
//
// constraints 是父级内容区可用尺寸（已扣 padding、**未扣 margin**）；
// 结果带 (constraints, 布局轮次) 缓存，同轮内重复询问不会重算。
//
// 这里集中了「子项尺寸协商」的全部规则：
//   margin 先从可用尺寸里扣掉 → fill / percent 覆写主轴 → measure → clamp → aspect 回算。
// 容器不该各自重写这套（历史上 Grid/Wrap/LinearLayout 各抄过一遍）。
glm::vec2 measure_child(Node& child, glm::vec2 constraints);
} // namespace xel::ui::layout
