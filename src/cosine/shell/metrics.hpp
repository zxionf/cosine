#pragma once

namespace xel::editor::metrics
{
// 外壳与面板的固定度量 P5 会把它们变成可持久化的布局状态
inline constexpr float kMenuHeight = 28.0f;
inline constexpr float kToolbarHeight = 32.0f;
inline constexpr float kStatusHeight = 24.0f;
inline constexpr float kTreeWidth = 280.0f;
inline constexpr float kPropertyWidth = 380.0f;
inline constexpr float kTimelineRatio = 0.28f;
inline constexpr float kPanelHeaderHeight = 30.0f;
constexpr float kPreviewRulerHeight = 28.0f;
// 属性行可用宽（扣除面板内边距）
inline constexpr float kPropertyRowWidth = kPropertyWidth - 36.0f;
} // namespace xel::editor::metrics
