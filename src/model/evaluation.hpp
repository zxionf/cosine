#pragma once

#include "property.hpp"
#include "scene.hpp"
#include "timeline.hpp"

#include <optional>

namespace xel::model
{
// 动画求值：渲染预览 / 属性面板 / 导出共用这一份逻辑
// 基础场景保存作者值 时间轴只在派生场景上覆盖（不改 base）

bool property_animated(const Timeline& timeline, scene::NodeId node, PropertyId prop);

// 某属性在 time 处的最终值：有轨道时取采样结果 否则取场景基础值
std::optional<PropertyValue> evaluate_property(const scene::Scene& base, const Timeline& timeline,
                                               scene::NodeId node, PropertyId prop, float time);

// 基础场景副本 + 应用时间轴 得到 time 处的完整显示场景
scene::Scene evaluate_scene(const scene::Scene& base, const Timeline& timeline, float time);
} // namespace xel::model
