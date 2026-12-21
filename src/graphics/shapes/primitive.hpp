// 图元像素对齐与缩放策略：Crisp / Smooth / FixedPhysical
#pragma once

#include "graphics/drawable.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>

namespace xel::graphics
{
enum class LineWidthMode
{
    Crisp,
    Smooth,
    FixedPhysical,
};

struct PrimitivePolicy
{
    LineWidthMode line_mode = LineWidthMode::Crisp;
    bool snap_physical = true;
    float min_physical_px = 1.0f;
    float fixed_physical_px = 1.0f;
};

// 像素对齐矩形：位置与尺寸分别吸附到整数物理像素
inline glm::vec4 snap_pixel_rect(const DrawList& list, glm::vec4 rect)
{
    const float s = list.pixel_scale();
    const float x = std::round(rect.x * s) / s;
    const float y = std::round(rect.y * s) / s;
    const float w = std::max(1.0f, std::round(rect.z * s)) / s;
    const float h = std::max(1.0f, std::round(rect.w * s)) / s;
    return {x, y, w, h};
}

// Crisp 线宽：物理像素整数阶梯 0.5 向下取整；1x=1px 1.5x=1px 2x=2px
inline float crisp_line_logical(const DrawList& list, float thickness_logical)
{
    const float s = list.pixel_scale();
    const float px = std::max(1.0f, std::floor(thickness_logical * s + 0.5f - 1.0e-4f));
    return px / s;
}

// FixedPhysical：始终固定物理像素宽度
inline float fixed_line_logical(const DrawList& list, float physical_px = 1.0f)
{
    return std::max(1.0f, physical_px) / list.pixel_scale();
}

// Crisp 实心矩形：无 AA 硬边
inline void append_pixel_rect(DrawList& list, glm::vec4 rect, glm::vec4 color)
{
    const glm::vec4 r = snap_pixel_rect(list, rect);
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
    batch.add_vertex({r.x, r.y}, premultiplied, kWhiteUv);
    batch.add_vertex({r.x + r.z, r.y}, premultiplied, kWhiteUv);
    batch.add_vertex({r.x + r.z, r.y + r.w}, premultiplied, kWhiteUv);
    batch.add_vertex({r.x, r.y + r.w}, premultiplied, kWhiteUv);
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base,
                                               base + 2, base + 3});
}

// Crisp 边框：单次生成四条不重叠像素带 避免半透明角部叠色
inline void append_crisp_frame(DrawList& list, glm::vec4 rect, float thickness_logical,
                               glm::vec4 color)
{
    if (rect.z <= 0.0f || rect.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec4 outer = snap_pixel_rect(list, rect);
    const float s = list.pixel_scale();
    const int w_px = std::max(1, static_cast<int>(std::lround(outer.z * s)));
    const int h_px = std::max(1, static_cast<int>(std::lround(outer.w * s)));
    const int t_px = std::max(
        1, static_cast<int>(std::floor(thickness_logical * s + 0.5f - 1.0e-4f)));
    if (t_px * 2 >= w_px || t_px * 2 >= h_px) {
        append_pixel_rect(list, outer, color);
        return;
    }
    const float t = static_cast<float>(t_px) / s;
    const float w = outer.z;
    const float h = outer.w;
    append_pixel_rect(list, {outer.x, outer.y, w, t}, color);
    append_pixel_rect(list, {outer.x, outer.y + h - t, w, t}, color);
    append_pixel_rect(list, {outer.x, outer.y + t, t, h - t * 2.0f}, color);
    append_pixel_rect(list, {outer.x + w - t, outer.y + t, t, h - t * 2.0f}, color);
}

// FixedPhysical 水平/垂直线
inline void append_fixed_hline(DrawList& list, float x, float y, float w,
                               glm::vec4 color, float physical_px = 1.0f)
{
    const float t = fixed_line_logical(list, physical_px);
    append_pixel_rect(list, {x, y, w, t}, color);
}

inline void append_fixed_vline(DrawList& list, float x, float y, float h,
                               glm::vec4 color, float physical_px = 1.0f)
{
    const float t = fixed_line_logical(list, physical_px);
    append_pixel_rect(list, {x, y, t, h}, color);
}

// FixedPhysical 边框
inline void append_fixed_frame(DrawList& list, glm::vec4 rect, glm::vec4 color,
                               float physical_px = 1.0f)
{
    const glm::vec4 outer = snap_pixel_rect(list, rect);
    const float s = list.pixel_scale();
    const int w_px = std::max(1, static_cast<int>(std::lround(outer.z * s)));
    const int h_px = std::max(1, static_cast<int>(std::lround(outer.w * s)));
    const int t_px = std::max(1, static_cast<int>(std::lround(physical_px)));
    if (t_px * 2 >= w_px || t_px * 2 >= h_px) {
        append_pixel_rect(list, outer, color);
        return;
    }
    const float t = static_cast<float>(t_px) / s;
    const float w = outer.z;
    const float h = outer.w;
    append_pixel_rect(list, {outer.x, outer.y, w, t}, color);
    append_pixel_rect(list, {outer.x, outer.y + h - t, w, t}, color);
    append_pixel_rect(list, {outer.x, outer.y + t, t, h - t * 2.0f}, color);
    append_pixel_rect(list, {outer.x + w - t, outer.y + t, t, h - t * 2.0f}, color);
}

// Smooth 图元：关闭 snap 保留浮点几何与 SDF AA
inline void append_smooth_rounded_rect(DrawList& list, glm::vec4 rect, float radius,
                                       glm::vec4 color)
{
    const bool old = list.snap_enabled();
    list.set_snap(false);
    append_sdf_rect(list, rect, radius, color);
    list.set_snap(old);
}

inline void append_smooth_ring(DrawList& list, glm::vec4 rect, float radius,
                               float thickness, glm::vec4 color, float min_physical_px = 0.75f)
{
    const float min_thickness = std::max(0.0f, min_physical_px) / list.pixel_scale();
    thickness = std::max(thickness, min_thickness);
    const bool old = list.snap_enabled();
    list.set_snap(false);
    append_sdf_ring(list, rect, radius, thickness, color);
    list.set_snap(old);
}

// 物理像素对齐的裁剪框（与 Crisp 矩形共享同一尺寸吸附规则）
inline void push_pixel_clip(DrawList& list, glm::vec4 rect)
{
    list.push_clip(snap_pixel_rect(list, rect));
}

// 统一线宽计算：根据策略输出逻辑坐标厚度或宽度
inline float primitive_line_width(const DrawList& list, float thickness_logical,
                                  const PrimitivePolicy& policy)
{
    const float s = list.pixel_scale();
    const float min_px = std::max(0.0f, policy.min_physical_px);
    switch (policy.line_mode) {
        case LineWidthMode::Smooth:
            return std::max(thickness_logical, min_px / s);
        case LineWidthMode::FixedPhysical:
            return std::max(1.0f, policy.fixed_physical_px) / s;
        case LineWidthMode::Crisp:
        default: {
            const float quantized =
                std::floor(thickness_logical * s + 0.5f - 1.0e-4f);
            return std::max({1.0f, min_px, quantized}) / s;
        }
    }
}

inline void append_styled_frame(DrawList& list, glm::vec4 rect, float radius,
                                float thickness_logical, glm::vec4 color,
                                const PrimitivePolicy& policy)
{
    switch (policy.line_mode) {
        case LineWidthMode::Smooth:
            append_smooth_ring(list, rect, radius, thickness_logical, color,
                               policy.min_physical_px);
            break;
        case LineWidthMode::FixedPhysical:
            append_fixed_frame(list, rect, color, policy.fixed_physical_px);
            break;
        case LineWidthMode::Crisp:
        default:
            append_crisp_frame(list, rect, thickness_logical, color);
            break;
    }
}

// Smooth 图元裁剪：外扩 1 物理像素余量 避免切掉抗锯齿边缘
inline void push_smooth_clip(DrawList& list, glm::vec4 rect, float padding_px = 1.0f)
{
    const float p = std::max(0.0f, padding_px) / list.pixel_scale();
    list.push_clip({rect.x - p, rect.y - p, rect.z + p * 2.0f, rect.w + p * 2.0f});
}
} // namespace xel::graphics
