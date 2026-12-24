#pragma once

#include "graphics/drawable.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace xel::graphics
{
// 旧低层线段/边框 API 的宽度策略 仅内部几何辅助保留
enum class LineWidthMode
{
    Crisp,          // 物理像素量化宽度
    Smooth,         // 连续逻辑宽度 不低于最小物理宽度
    FixedPhysical,  // 固定物理像素宽度
};

// 描边相对几何轮廓的对齐方式
enum class StrokeAlign
{
    Inside,   // 描边完全在轮廓内
    Center,   // 以轮廓为中线向两侧各扩展一半
    Outside,  // 描边完全在轮廓外
};

// 开放线段端点样式
enum class LineCap
{
    Butt,    // 平头 端点不额外延伸
    Square,  // 方头 沿线段方向延伸半个线宽
    Round,   // 圆头 端点补半圆
};

// 折线拐角连接样式
enum class LineJoin
{
    Miter,  // 尖角连接 超过 miter_limit 时退化
    Bevel,  // 倒角连接 截平尖角
    Round,  // 圆角连接
};

struct PrimitivePolicy
{
    LineWidthMode line_mode = LineWidthMode::Crisp;
    bool snap_physical = true;
    float min_physical_px = 1.0f;
    float fixed_physical_px = 1.0f;
    StrokeAlign stroke_align = StrokeAlign::Inside;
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

// 内部圆角盒/环 quad 发射：不吸附 由调用方决定几何策略
inline void emit_rounded_box(DrawList& list, glm::vec4 rect, float radius, float thickness,
                             glm::vec4 color, uint32_t kind)
{
    if (rect.z <= 0.0f || rect.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const float t = std::clamp(thickness, 0.0f, std::min(half.x, half.y));
    if (kind == static_cast<uint32_t>(VertexKind::Ring) || ((kind & kVertexKindCrispBit) != 0u && thickness > 0.0f)) {
        if (t <= 0.0f) return;
    }
    list.set_texture(TextureSlot::White);
    const glm::vec4 premultiplied = premultiply_color(color);
    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));
    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 corners[4] = {{-half.x, -half.y}, {half.x, -half.y}, {half.x, half.y}, {-half.x, half.y}};
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(center + corner, premultiplied, corner, half, {r, t}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

inline void emit_sdf_rect(DrawList& list, glm::vec4 rect, float radius, glm::vec4 color)
{
    emit_rounded_box(list, rect, radius, 0.0f, color, static_cast<uint32_t>(VertexKind::Rect));
}

inline void emit_sdf_ring(DrawList& list, glm::vec4 rect, float radius, float thickness,
                          glm::vec4 color)
{
    if (rect.z <= 0.0f || rect.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const float t = std::clamp(thickness, 0.0f, std::min(half.x, half.y));
    if (t <= 0.0f) return;
    emit_rounded_box(list, rect, radius, t, color, static_cast<uint32_t>(VertexKind::Ring));
}

inline void append_crisp_rounded_rect(DrawList& list, glm::vec4 rect, float radius,
                                      glm::vec4 color)
{
    emit_rounded_box(list, rect, radius, 0.0f, color, crisp_kind(VertexKind::Rect));
}

inline void append_crisp_rounded_ring(DrawList& list, glm::vec4 rect, float radius,
                                      float thickness, glm::vec4 color)
{
    if (rect.z <= 0.0f || rect.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const float t = std::clamp(thickness, 0.0f, std::min(half.x, half.y));
    if (t <= 0.0f) return;
    emit_rounded_box(list, rect, radius, t, color, crisp_kind(VertexKind::Ring));
}

inline void emit_icon(DrawList& list, TextureHandle texture, glm::vec4 uv, glm::vec4 rect,
                      glm::vec4 color, float px_range, float outline_px)
{
    if (!is_valid_texture_handle(texture) || rect.z <= 0.0f || rect.w <= 0.0f || color.a <= 0.0f) return;
    list.set_texture(texture);
    const glm::vec4 premultiplied = premultiply_color(color);
    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Atlas);
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const glm::vec2 extra{px_range, std::max(outline_px, 0.0f)};
    batch.add_vertex({rect.x, rect.y}, premultiplied, {uv.x, uv.y}, half, extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y}, premultiplied, {uv.z, uv.y}, half, extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y + rect.w}, premultiplied, {uv.z, uv.w}, half, extra, kind);
    batch.add_vertex({rect.x, rect.y + rect.w}, premultiplied, {uv.x, uv.w}, half, extra, kind);
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

// Smooth 图元：保留浮点几何与 SDF AA
inline void append_smooth_rounded_rect(DrawList& list, glm::vec4 rect, float radius,
                                       glm::vec4 color)
{
    emit_sdf_rect(list, rect, radius, color);
}

inline void append_smooth_ring(DrawList& list, glm::vec4 rect, float radius,
                               float thickness, glm::vec4 color, float min_physical_px = 0.75f)
{
    const float min_thickness = std::max(0.0f, min_physical_px) / list.pixel_scale();
    emit_sdf_ring(list, rect, radius, std::max(thickness, min_thickness), color);
}

inline float primitive_line_width(const DrawList& list, float thickness_logical,
                                  const PrimitivePolicy& policy);

// Crisp 线宽换算为整数物理像素
inline int crisp_line_px(const DrawList& list, float thickness_logical,
                         const PrimitivePolicy& policy = {})
{
    return std::max(1, static_cast<int>(std::lround(
                           primitive_line_width(list, thickness_logical, policy) *
                           list.pixel_scale())));
}

// Crisp 线段：CPU 只吸附端点与量化宽度 GPU 二值覆盖一个四边形
inline void append_crisp_line(DrawList& list, glm::vec2 a, glm::vec2 b,
                              float thickness_logical, glm::vec4 color,
                              const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const int width_px = crisp_line_px(list, thickness_logical, policy);
    const float w = static_cast<float>(width_px) / s;
    const float parity = (width_px & 1) ? 0.5f : 0.0f;
    const glm::vec2 sa{(std::round(a.x * s) + parity) / s,
                       (std::round(a.y * s) + parity) / s};
    const glm::vec2 sb{(std::round(b.x * s) + parity) / s,
                       (std::round(b.y * s) + parity) / s};
    const glm::vec2 delta = sb - sa;
    const float len = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    const glm::vec2 dir = len > 1.0e-6f ? delta / len : glm::vec2{1.0f, 0.0f};
    const glm::vec2 perp{-dir.y, dir.x};
    const float half_w = w * 0.5f;
    const float ext = len * 0.5f + half_w;
    const glm::vec2 mid = (sa + sb) * 0.5f;
    // 提交四边形是轴对齐物理像素包围盒 顶点全部吸附；局部坐标由逆变换插值得到
    const float min_x = mid.x - (std::fabs(dir.x) * ext + std::fabs(perp.x) * half_w);
    const float max_x = mid.x + (std::fabs(dir.x) * ext + std::fabs(perp.x) * half_w);
    const float min_y = mid.y - (std::fabs(dir.y) * ext + std::fabs(perp.y) * half_w);
    const float max_y = mid.y + (std::fabs(dir.y) * ext + std::fabs(perp.y) * half_w);
    const float sx0 = std::floor(min_x * s) / s;
    const float sy0 = std::floor(min_y * s) / s;
    const float sx1 = std::ceil(max_x * s) / s;
    const float sy1 = std::ceil(max_y * s) / s;
    const glm::vec2 worlds[4] = {{sx0, sy0}, {sx1, sy0}, {sx1, sy1}, {sx0, sy1}};
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const uint32_t kind = crisp_kind(VertexKind::Rect);
    for (const glm::vec2& world : worlds) {
        const glm::vec2 delta_local = world - mid;
        const glm::vec2 local{glm::dot(delta_local, dir), glm::dot(delta_local, perp)};
        batch.add_vertex(world, premultiplied, local, {ext, half_w}, {0.0f, 0.0f}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

// Crisp 实心圆盘：一个 quad GPU 二值覆盖
inline void append_crisp_disk(DrawList& list, glm::vec2 center, float radius_logical,
                              glm::vec4 color)
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const glm::vec4 rect = snap_pixel_rect(
        list, {center.x - radius_logical, center.y - radius_logical,
               radius_logical * 2.0f, radius_logical * 2.0f});
    append_crisp_rounded_rect(list, rect, rect.z * 0.5f, color);
}

// Crisp 圆环：一个 quad GPU 二值覆盖
inline void append_crisp_circle(DrawList& list, glm::vec2 center, float radius_logical,
                                float thickness_logical, glm::vec4 color,
                                const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    const float width = static_cast<float>(crisp_line_px(list, thickness_logical, policy)) / s;
    const float outer = radius_logical + width * 0.5f;
    const glm::vec4 rect = snap_pixel_rect(
        list, {center.x - outer, center.y - outer, outer * 2.0f, outer * 2.0f});
    append_crisp_rounded_ring(list, rect, rect.z * 0.5f, width, color);
}

// Crisp 圆弧：一个 quad GPU 二值覆盖
inline void append_crisp_arc(DrawList& list, glm::vec2 center, float radius_logical,
                             float thickness_logical, float start_rad, float end_rad,
                             glm::vec4 color, const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    const float width = static_cast<float>(crisp_line_px(list, thickness_logical, policy)) / s;
    float a1 = end_rad;
    while (a1 < start_rad) a1 += 6.283185307179586f;
    if (a1 - start_rad > 6.283185307179586f) a1 = start_rad + 6.283185307179586f;
    const float ext = radius_logical + width * 0.5f + 1.0f / s;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const uint32_t kind = crisp_kind(VertexKind::Arc);
    const float sx0 = std::floor((center.x - ext) * s) / s;
    const float sy0 = std::floor((center.y - ext) * s) / s;
    const float sx1 = std::ceil((center.x + ext) * s) / s;
    const float sy1 = std::ceil((center.y + ext) * s) / s;
    const glm::vec2 worlds[4] = {{sx0, sy0}, {sx1, sy0}, {sx1, sy1}, {sx0, sy1}};
    for (const glm::vec2& world : worlds) {
        batch.add_vertex(world, premultiplied, world - center, {radius_logical, width},
                         {start_rad, a1}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

// Crisp 折线：每段一个 quad O(控制点数) 不再 CPU 合并像素
inline void append_crisp_polyline(DrawList& list, const glm::vec2* points, std::size_t count,
                                  float thickness_logical, glm::vec4 color,
                                  const PrimitivePolicy& policy = {})
{
    if (points == nullptr || count == 0 || color.a <= 0.0f) return;
    if (count == 1) {
        append_crisp_line(list, points[0], points[0], thickness_logical, color, policy);
        return;
    }
    for (std::size_t i = 0; i + 1 < count; ++i) {
        append_crisp_line(list, points[i], points[i + 1], thickness_logical, color, policy);
    }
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
    const float width = primitive_line_width(list, thickness_logical, policy);
    glm::vec4 outer = rect;
    float outer_radius = radius;
    if (policy.stroke_align == StrokeAlign::Center) {
        const float p = width * 0.5f;
        outer = {outer.x - p, outer.y - p, outer.z + p * 2.0f, outer.w + p * 2.0f};
        outer_radius += p;
    } else if (policy.stroke_align == StrokeAlign::Outside) {
        outer = {outer.x - width, outer.y - width, outer.z + width * 2.0f,
                 outer.w + width * 2.0f};
        outer_radius += width;
    }
    switch (policy.line_mode) {
        case LineWidthMode::Smooth:
            append_smooth_ring(list, outer, outer_radius, width, color,
                               policy.min_physical_px);
            break;
        case LineWidthMode::FixedPhysical:
            append_fixed_frame(list, outer, color, policy.fixed_physical_px);
            break;
        case LineWidthMode::Crisp:
        default:
            append_crisp_frame(list, outer, width, color);
            break;
    }
}

// Smooth 圆/圆环
inline void append_smooth_circle(DrawList& list, glm::vec2 center, float radius,
                                 glm::vec4 color)
{
    if (radius <= 0.0f || color.a <= 0.0f) return;
    append_smooth_rounded_rect(list, {center.x - radius, center.y - radius, radius * 2.0f,
                                      radius * 2.0f},
                               radius, color);
}

inline void append_smooth_circle_ring(DrawList& list, glm::vec2 center, float radius,
                                      float thickness, glm::vec4 color,
                                      float min_physical_px = 0.75f)
{
    if (radius <= 0.0f || color.a <= 0.0f) return;
    append_smooth_ring(list, {center.x - radius, center.y - radius, radius * 2.0f,
                              radius * 2.0f},
                       radius, thickness, color, min_physical_px);
}

// Smooth 线段：Butt=平头 Square=方帽 Round=圆帽 宽度连续缩放
inline void append_smooth_line(DrawList& list, glm::vec2 a, glm::vec2 b,
                               float thickness_logical, glm::vec4 color,
                               LineCap cap = LineCap::Round, float min_physical_px = 0.75f)
{
    if (color.a <= 0.0f || thickness_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    const float min_width = std::max(0.0f, min_physical_px) / s;
    const float width = std::max(thickness_logical, min_width);
    const float r = width * 0.5f;
    const glm::vec2 delta = b - a;
    const float len = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    if (len < 1.0e-5f) {
        if (cap == LineCap::Round) {
            append_smooth_circle(list, a, r, color);
        } else {
            append_smooth_rounded_rect(list, {a.x - r, a.y - r, width, width}, 0.0f, color);
        }
        return;
    }
    const glm::vec2 dir = delta / len;
    const glm::vec2 perp{-dir.y, dir.x};
    const glm::vec2 mid = (a + b) * 0.5f;
    const float half_len = len * 0.5f;
    float ext = half_len;
    uint32_t kind = static_cast<uint32_t>(VertexKind::Rect);
    glm::vec2 sdf_half{half_len, r};
    glm::vec2 sdf_extra{0.0f, 0.0f};
    if (cap == LineCap::Square) {
        ext = half_len + r;
        sdf_half = {ext, r};
    } else if (cap == LineCap::Round) {
        ext = half_len + r;
        kind = static_cast<uint32_t>(VertexKind::Capsule);
        sdf_half = {half_len, r};
        sdf_extra = {r, 0.0f};
    } else {
        sdf_half = {ext, r};
    }
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 locals[4] = {{-ext, -r}, {ext, -r}, {ext, r}, {-ext, r}};
    for (const glm::vec2& local : locals) {
        const glm::vec2 world = mid + dir * local.x + perp * local.y;
        batch.add_vertex(world, premultiplied, local, sdf_half, sdf_extra, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base, base + 2,
                                               base + 3});
}

// Smooth 椭圆与椭圆环
inline void append_smooth_ellipse(DrawList& list, glm::vec2 center, float rx, float ry,
                                  glm::vec4 color)
{
    if (rx <= 0.0f || ry <= 0.0f || color.a <= 0.0f) return;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 locals[4] = {{-rx, -ry}, {rx, -ry}, {rx, ry}, {-rx, ry}};
    const uint32_t kind = static_cast<uint32_t>(VertexKind::Ellipse);
    for (const glm::vec2& p : locals) {
        batch.add_vertex(center + p, premultiplied, p, {rx, ry}, {0.0f, 0.0f}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base, base + 2,
                                               base + 3});
}

inline void append_smooth_ellipse_ring(DrawList& list, glm::vec2 center, float rx, float ry,
                                       float thickness_logical, glm::vec4 color,
                                       float min_physical_px = 0.75f)
{
    if (rx <= 0.0f || ry <= 0.0f || color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const float thickness = std::max(thickness_logical, std::max(0.0f, min_physical_px) / s);
    const float t = std::min({thickness, rx, ry});
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 locals[4] = {{-rx, -ry}, {rx, -ry}, {rx, ry}, {-rx, ry}};
    const uint32_t kind = static_cast<uint32_t>(VertexKind::Ellipse);
    for (const glm::vec2& p : locals) {
        batch.add_vertex(center + p, premultiplied, p, {rx, ry}, {0.0f, t}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base, base + 2,
                                               base + 3});
}

// Smooth 圆弧：角度为弧度 逆时针从 start_rad 到 end_rad
inline void append_smooth_arc(DrawList& list, glm::vec2 center, float radius,
                              float thickness_logical, float start_rad, float end_rad,
                              glm::vec4 color, float min_physical_px = 0.75f)
{
    if (radius <= 0.0f || color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const float thickness = std::max(thickness_logical, std::max(0.0f, min_physical_px) / s);
    float a1 = end_rad;
    while (a1 < start_rad) a1 += 6.283185307179586f;
    if (a1 - start_rad > 6.283185307179586f) a1 = start_rad + 6.283185307179586f;
    const float ext = radius + thickness * 0.5f + 1.0f / s;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 locals[4] = {{-ext, -ext}, {ext, -ext}, {ext, ext}, {-ext, ext}};
    const uint32_t kind = static_cast<uint32_t>(VertexKind::Arc);
    for (const glm::vec2& p : locals) {
        batch.add_vertex(center + p, premultiplied, p, {radius, thickness},
                         {start_rad, a1}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base, base + 2,
                                               base + 3});
}

// Smooth 三角形（用于 Miter / Bevel join 填充）
inline void append_smooth_triangle(DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec2 c,
                                   glm::vec4 color)
{
    if (color.a <= 0.0f) return;
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1.0e-5f) return;
    const float min_x = std::min({a.x, b.x, c.x});
    const float min_y = std::min({a.y, b.y, c.y});
    const float max_x = std::max({a.x, b.x, c.x});
    const float max_y = std::max({a.y, b.y, c.y});
    if (max_x - min_x <= 0.0f || max_y - min_y <= 0.0f) return;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 corners[4] = {{min_x, min_y}, {max_x, min_y}, {max_x, max_y},
                                  {min_x, max_y}};
    const glm::vec2 rel_b = b - a;
    const glm::vec2 rel_c = c - a;
    const uint32_t kind = static_cast<uint32_t>(VertexKind::Triangle);
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(corner, premultiplied, corner - a, rel_b, rel_c, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base, base + 2,
                                               base + 3});
}

inline void emit_ellipse_quad(DrawList& list, glm::vec2 center, float rx, float ry,
                              float thickness, glm::vec4 color, uint32_t kind)
{
    if (rx <= 0.0f || ry <= 0.0f || color.a <= 0.0f) return;
    const float t = std::min({std::max(thickness, 0.0f), rx, ry});
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 locals[4] = {{-rx, -ry}, {rx, -ry}, {rx, ry}, {-rx, ry}};
    for (const glm::vec2& p : locals) {
        batch.add_vertex(center + p, premultiplied, p, {rx, ry}, {0.0f, t}, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

inline void emit_triangle_quad(DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec2 c,
                               glm::vec4 color, uint32_t kind)
{
    if (color.a <= 0.0f) return;
    const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1.0e-5f) return;
    const float min_x = std::min({a.x, b.x, c.x});
    const float min_y = std::min({a.y, b.y, c.y});
    const float max_x = std::max({a.x, b.x, c.x});
    const float max_y = std::max({a.y, b.y, c.y});
    if (max_x - min_x <= 0.0f || max_y - min_y <= 0.0f) return;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 corners[4] = {{min_x, min_y}, {max_x, min_y}, {max_x, max_y}, {min_x, max_y}};
    const glm::vec2 rel_b = b - a;
    const glm::vec2 rel_c = c - a;
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(corner, premultiplied, corner - a, rel_b, rel_c, kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

// Smooth/Crisp 菱形：轴对齐包围 quad + 旋转 45 度的 Rect SDF 局部坐标
inline void emit_diamond_quad(DrawList& list, glm::vec2 center, float radius, glm::vec4 color,
                              uint32_t kind, bool snap_bbox)
{
    if (radius <= 0.0f || color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const float margin = 1.0f / s;
    const float extent = radius + margin;
    float x0 = center.x - extent;
    float y0 = center.y - extent;
    float x1 = center.x + extent;
    float y1 = center.y + extent;
    if (snap_bbox) {
        x0 = std::floor(x0 * s) / s;
        y0 = std::floor(y0 * s) / s;
        x1 = std::ceil(x1 * s) / s;
        y1 = std::ceil(y1 * s) / s;
    }
    const float inv_sqrt2 = 0.7071067811865475f;
    const float half_side = radius * inv_sqrt2;
    list.set_texture(TextureSlot::White);
    auto& batch = list.batch();
    const glm::vec4 premultiplied = premultiply_color(color);
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const glm::vec2 worlds[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    for (const glm::vec2& world : worlds) {
        const glm::vec2 rel = world - center;
        const glm::vec2 local{(rel.x + rel.y) * inv_sqrt2, (-rel.x + rel.y) * inv_sqrt2};
        batch.add_vertex(world, premultiplied, local, {half_side, half_side}, {0.0f, 0.0f},
                         kind);
    }
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
}

inline float smooth_polyline_cross(glm::vec2 a, glm::vec2 b)
{
    return a.x * b.y - a.y * b.x;
}

// Smooth 折线：内部 Butt 段 + 显式 join 填充 + 两端 cap
inline void append_smooth_polyline(DrawList& list, const glm::vec2* points, std::size_t count,
                                   float thickness_logical, glm::vec4 color,
                                   LineCap cap = LineCap::Round, LineJoin join = LineJoin::Round,
                                   float min_physical_px = 0.75f, float miter_limit = 4.0f)
{
    if (points == nullptr || count == 0 || color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const float thickness =
        std::max(thickness_logical, std::max(0.0f, min_physical_px) / s);
    const float r = thickness * 0.5f;
    if (count == 1) {
        if (cap == LineCap::Round) {
            append_smooth_circle(list, points[0], r, color);
        } else {
            append_smooth_rounded_rect(list,
                                       {points[0].x - r, points[0].y - r, thickness, thickness},
                                       0.0f, color);
        }
        return;
    }
    for (std::size_t i = 0; i + 1 < count; ++i) {
        append_smooth_line(list, points[i], points[i + 1], thickness, color, LineCap::Butt,
                           min_physical_px);
    }
    auto dir_of = [](glm::vec2 a, glm::vec2 b) {
        const glm::vec2 d = b - a;
        const float len = std::sqrt(d.x * d.x + d.y * d.y);
        return len > 1.0e-6f ? d / len : glm::vec2{0.0f, 0.0f};
    };
    const glm::vec2 d0 = dir_of(points[0], points[1]);
    const glm::vec2 d_last = dir_of(points[count - 2], points[count - 1]);
    // 端点 cap
    auto add_end_cap = [&](glm::vec2 v, glm::vec2 dir, bool start) {
        if (cap == LineCap::Round) {
            append_smooth_circle(list, v, r, color);
        } else if (cap == LineCap::Square) {
            const glm::vec2 ext = start ? -dir * r : dir * r;
            if (start) {
                append_smooth_line(list, v + ext, v, thickness, color, LineCap::Butt,
                                   min_physical_px);
            } else {
                append_smooth_line(list, v, v + ext, thickness, color, LineCap::Butt,
                                   min_physical_px);
            }
        }
    };
    add_end_cap(points[0], d0, true);
    add_end_cap(points[count - 1], d_last, false);

    // 内部 join
    for (std::size_t i = 1; i + 1 < count; ++i) {
        const glm::vec2 prev = points[i - 1];
        const glm::vec2 v = points[i];
        const glm::vec2 next = points[i + 1];
        const glm::vec2 d1 = dir_of(prev, v);
        const glm::vec2 d2 = dir_of(v, next);
        if (std::fabs(d1.x) + std::fabs(d1.y) < 1.0e-6f ||
            std::fabs(d2.x) + std::fabs(d2.y) < 1.0e-6f) {
            continue;
        }
        const float cr = smooth_polyline_cross(d1, d2);
        if (std::fabs(cr) < 1.0e-4f) continue;
        if (join == LineJoin::Round) {
            append_smooth_circle(list, v, r, color);
            continue;
        }
        const glm::vec2 n1{-d1.y, d1.x};
        const glm::vec2 n2{-d2.y, d2.x};
        const float side = cr > 0.0f ? -1.0f : 1.0f;
        const glm::vec2 p1 = v + n1 * (r * side);
        const glm::vec2 p2 = v + n2 * (r * side);
        if (join == LineJoin::Bevel) {
            append_smooth_triangle(list, v, p1, p2, color);
            continue;
        }
        // Miter：偏移线交点 超过 miter_limit 退化为 Bevel
        const float denom = cr;
        const float t = smooth_polyline_cross(p2 - p1, d2) / denom;
        const glm::vec2 m = p1 + d1 * t;
        const float miter_len = std::sqrt((m.x - v.x) * (m.x - v.x) +
                                          (m.y - v.y) * (m.y - v.y));
        if (miter_len > std::max(1.0f, miter_limit) * r) {
            append_smooth_triangle(list, v, p1, p2, color);
        } else {
            append_smooth_triangle(list, v, p1, m, color);
            append_smooth_triangle(list, v, m, p2, color);
        }
    }
}

// 图片图元：过滤归属纹理槽（Nearest=像素图 Linear=图片）
// 像素图矩形吸附物理像素 普通图片保留浮点几何
struct ImagePrimitive
{
    TextureHandle texture = kNoTexture;
    glm::vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 uv{0.0f, 0.0f, 1.0f, 1.0f};
    glm::vec4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    TextureUsage usage = TextureUsage::Picture;
};

inline glm::vec4 image_primitive_rect(const DrawList& list, const ImagePrimitive& image)
{
    if (image.usage == TextureUsage::PixelArt) return snap_pixel_rect(list, image.rect);
    return image.rect;
}

inline void append_image(DrawList& list, const ImagePrimitive& image)
{
    if (!is_valid_texture_handle(image.texture) || image.tint.a <= 0.0f) return;
    const glm::vec4 rect = image_primitive_rect(list, image);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    list.set_texture(image.texture);
    auto& batch = list.batch();
    const glm::vec4 color = premultiply_color(image.tint);
    const uint32_t base = static_cast<uint32_t>(batch.vertices.size());
    const float x0 = rect.x;
    const float y0 = rect.y;
    const float x1 = rect.x + rect.z;
    const float y1 = rect.y + rect.w;
    batch.add_vertex({x0, y0}, color, {image.uv.x, image.uv.y});
    batch.add_vertex({x1, y0}, color, {image.uv.z, image.uv.y});
    batch.add_vertex({x1, y1}, color, {image.uv.z, image.uv.w});
    batch.add_vertex({x0, y1}, color, {image.uv.x, image.uv.w});
    batch.indices.insert(batch.indices.end(), {base, base + 1, base + 2, base,
                                               base + 2, base + 3});
}

// Smooth 圆角裁剪：外扩物理像素余量并保留圆角 SDF
inline void push_smooth_rounded_clip(DrawList& list, glm::vec4 rect, float radius,
                                     float padding_px = 1.0f)
{
    const float p = std::max(0.0f, padding_px) / list.pixel_scale();
    list.push_rounded_clip({rect.x - p, rect.y - p, rect.z + p * 2.0f, rect.w + p * 2.0f},
                           std::max(0.0f, radius + p));
}

// Crisp 圆角裁剪：矩形边界与圆角半径吸附整数物理像素
inline void push_crisp_rounded_clip(DrawList& list, glm::vec4 rect, float radius)
{
    const float s = list.pixel_scale();
    const glm::vec4 snapped = snap_pixel_rect(list, rect);
    const float snapped_radius = std::max(0.0f, std::round(radius * s)) / s;
    list.push_rounded_clip(snapped, snapped_radius);
}

// Smooth 图元裁剪：外扩 1 物理像素余量 避免切掉抗锯齿边缘
inline void push_smooth_clip(DrawList& list, glm::vec4 rect, float padding_px = 1.0f)
{
    const float p = std::max(0.0f, padding_px) / list.pixel_scale();
    list.push_clip({rect.x - p, rect.y - p, rect.z + p * 2.0f, rect.w + p * 2.0f});
}
// ── 统一 Primitive 描述与策略 API ─────────────────────────────────────
// 光栅方式 Crisp 硬边物理像素覆盖 Smooth SDF 抗锯齿覆盖
enum class RasterMode
{
    Crisp,   // GPU 二值覆盖 无 AA 覆盖率只有 0/1
    Smooth,  // SDF 抗锯齿 支持亚像素和任意缩放
};

// 逻辑线宽换算为物理像素宽度的策略
enum class WidthMode
{
    Quantized,      // 量化到整数物理像素
    Continuous,     // 连续缩放 受 min_physical_px 约束
    FixedPhysical,  // 始终固定 physical_px 宽度
};

// 内部统一调度使用的几何形状类型
enum class PrimitiveShape
{
    Rect,          // 轴对齐矩形
    RoundedRect,   // 圆角矩形
    Segment,       // 单线段
    Polyline,      // 多点折线
    Circle,        // 实心圆
    Ring,          // 圆环
    Ellipse,       // 实心椭圆
    EllipseRing,   // 椭圆环
    Arc,           // 圆弧
    Triangle,      // 三角形
};

struct ShapeStyle
{
    glm::vec4 fill{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 stroke{1.0f, 1.0f, 1.0f, 1.0f};
    float stroke_width = 1.0f;
    RasterMode raster = RasterMode::Crisp;
    WidthMode width_mode = WidthMode::Quantized;
    bool snap_physical = true;
    float min_physical_px = 1.0f;
    float fixed_physical_px = 1.0f;
    StrokeAlign stroke_align = StrokeAlign::Inside;
    LineCap cap = LineCap::Round;
    LineJoin join = LineJoin::Round;
    float miter_limit = 4.0f;
};

struct Primitive
{
    PrimitiveShape shape = PrimitiveShape::Rect;
    glm::vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec2 a{0.0f, 0.0f};
    glm::vec2 b{0.0f, 0.0f};
    glm::vec2 c{0.0f, 0.0f};
    glm::vec2 center{0.0f, 0.0f};
    float radius = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
    float start_rad = 0.0f;
    float end_rad = 6.283185307179586f;
    std::vector<glm::vec2> points;
    ShapeStyle style{};
};

inline float primitive_style_width(const DrawList& list, float thickness_logical,
                                   const ShapeStyle& style)
{
    const float s = list.pixel_scale();
    switch (style.width_mode) {
        case WidthMode::Continuous:
            return std::max(thickness_logical, std::max(0.0f, style.min_physical_px) / s);
        case WidthMode::FixedPhysical:
            return std::max(1.0f, style.fixed_physical_px) / s;
        case WidthMode::Quantized:
        default: {
            const float px = std::floor(thickness_logical * s + 0.5f - 1.0e-4f);
            return std::max({1.0f, style.min_physical_px, px}) / s;
        }
    }
}

inline glm::vec4 snap_style_rect(const DrawList& list, glm::vec4 rect, const ShapeStyle& style)
{
    return style.snap_physical ? snap_pixel_rect(list, rect) : rect;
}

inline float sd_rounded_box_cpu(glm::vec2 p, glm::vec2 half, float radius)
{
    const glm::vec2 q{std::fabs(p.x) - half.x + radius, std::fabs(p.y) - half.y + radius};
    const glm::vec2 outside{std::max(q.x, 0.0f), std::max(q.y, 0.0f)};
    return std::sqrt(outside.x * outside.x + outside.y * outside.y) +
           std::min(std::max(q.x, q.y), 0.0f) - radius;
}

struct AlignedOuter
{
    glm::vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    float radius = 0.0f;
};

inline AlignedOuter aligned_outer_rect(glm::vec4 rect, float radius, float width,
                                       StrokeAlign align)
{
    AlignedOuter out{rect, radius};
    if (align == StrokeAlign::Center) {
        const float p = width * 0.5f;
        out.rect = {rect.x - p, rect.y - p, rect.z + width, rect.w + width};
        out.radius += p;
    } else if (align == StrokeAlign::Outside) {
        out.rect = {rect.x - width, rect.y - width, rect.z + width * 2.0f,
                    rect.w + width * 2.0f};
        out.radius += width;
    }
    return out;
}

inline void draw_polyline_style(DrawList& list, const glm::vec2* points, std::size_t count,
                                const ShapeStyle& style)
{
    if (points == nullptr || count == 0) return;
    const float width = primitive_style_width(list, style.stroke_width, style);
    if (style.raster == RasterMode::Crisp) {
        PrimitivePolicy p;
        p.line_mode = LineWidthMode::Crisp;
        p.min_physical_px = std::max(1.0f, style.min_physical_px);
        append_crisp_polyline(list, points, count, width, style.stroke, p);
    } else if (style.snap_physical) {
        std::vector<glm::vec2> snapped(points, points + count);
        for (auto& p : snapped) p = list.snap(p);
        append_smooth_polyline(list, snapped.data(), snapped.size(), width, style.stroke,
                               style.cap, style.join, 0.0f, style.miter_limit);
    } else {
        append_smooth_polyline(list, points, count, width, style.stroke, style.cap, style.join,
                               0.0f, style.miter_limit);
    }
}

inline bool inside_rounded_rect(glm::vec2 p, glm::vec4 rect, float radius)
{
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));
    return sd_rounded_box_cpu(p - center, half, r) <= 0.0f;
}

inline bool inside_rounded_ring(glm::vec2 p, glm::vec4 outer, float outer_radius, float thickness)
{
    const float t = std::min({thickness, outer.z * 0.5f, outer.w * 0.5f});
    if (t <= 0.0f || !inside_rounded_rect(p, outer, outer_radius)) return false;
    const glm::vec4 inner{outer.x + t, outer.y + t, outer.z - t * 2.0f, outer.w - t * 2.0f};
    if (inner.z <= 0.0f || inner.w <= 0.0f) return false;
    return !inside_rounded_rect(p, inner, std::max(0.0f, outer_radius - t));
}

inline bool inside_ellipse(glm::vec2 p, glm::vec2 center, float rx, float ry)
{
    if (rx <= 0.0f || ry <= 0.0f) return false;
    const float dx = (p.x - center.x) / rx;
    const float dy = (p.y - center.y) / ry;
    return dx * dx + dy * dy <= 1.0f;
}

inline bool inside_triangle(glm::vec2 p, glm::vec2 a, glm::vec2 b, glm::vec2 c)
{
    const auto cross = [](glm::vec2 u, glm::vec2 v) { return u.x * v.y - u.y * v.x; };
    const float ab = cross(b - a, p - a);
    const float bc = cross(c - b, p - b);
    const float ca = cross(a - c, p - c);
    const bool neg = ab < 0.0f || bc < 0.0f || ca < 0.0f;
    const bool pos = ab > 0.0f || bc > 0.0f || ca > 0.0f;
    return !(neg && pos);
}

inline void draw_primitive(DrawList& list, const Primitive& prim)
{
    const ShapeStyle& style = prim.style;
    const float width = primitive_style_width(list, style.stroke_width, style);
    const bool has_fill = style.fill.a > 0.0f;
    const bool has_stroke = style.stroke.a > 0.0f && style.stroke_width > 0.0f;

    switch (prim.shape) {
        case PrimitiveShape::Rect:
        case PrimitiveShape::RoundedRect: {
            const float radius = prim.shape == PrimitiveShape::RoundedRect ? prim.radius : 0.0f;
            if (prim.rect.z <= 0.0f || prim.rect.w <= 0.0f) return;
            const glm::vec4 rect = snap_style_rect(list, prim.rect, style);
            if (rect.z <= 0.0f || rect.w <= 0.0f) return;
            const float r = std::clamp(radius, 0.0f, std::min(rect.z, rect.w) * 0.5f);
            if (has_fill) {
                if (style.raster == RasterMode::Crisp) {
                    if (r <= 0.0f) {
                        append_pixel_rect(list, rect, style.fill);
                    } else {
                        append_crisp_rounded_rect(list, rect, r, style.fill);
                    }
                } else {
                    append_smooth_rounded_rect(list, rect, r, style.fill);
                }
            }
            if (has_stroke) {
                const AlignedOuter outer = aligned_outer_rect(rect, r, width, style.stroke_align);
                if (style.raster == RasterMode::Crisp) {
                    if (outer.radius <= 0.0f) {
                        append_crisp_frame(list, outer.rect, width, style.stroke);
                    } else {
                        append_crisp_rounded_ring(list, outer.rect, outer.radius, width,
                                                  style.stroke);
                    }
                } else {
                    append_smooth_ring(list, outer.rect, outer.radius, width, style.stroke, 0.0f);
                }
            }
            break;
        }
        case PrimitiveShape::Segment: {
            const glm::vec2 a = style.snap_physical ? list.snap(prim.a) : prim.a;
            const glm::vec2 b = style.snap_physical ? list.snap(prim.b) : prim.b;
            if (style.raster == RasterMode::Crisp) {
                PrimitivePolicy p;
                p.line_mode = LineWidthMode::Crisp;
                p.min_physical_px = std::max(1.0f, style.min_physical_px);
                append_crisp_line(list, a, b, width, style.stroke, p);
            } else {
                append_smooth_line(list, a, b, width, style.stroke, style.cap, 0.0f);
            }
            break;
        }
        case PrimitiveShape::Polyline: {
            draw_polyline_style(list, prim.points.data(), prim.points.size(), style);
            break;
        }
        case PrimitiveShape::Circle:
        case PrimitiveShape::Ring: {
            const float radius = prim.radius;
            if (radius <= 0.0f) return;
            if (prim.shape == PrimitiveShape::Circle && has_fill) {
                if (style.raster == RasterMode::Crisp) {
                    append_crisp_disk(list, prim.center, radius, style.fill);
                } else {
                    append_smooth_circle(list, prim.center, radius, style.fill);
                }
            }
            if (has_stroke || prim.shape == PrimitiveShape::Ring) {
                if (style.raster == RasterMode::Crisp) {
                    const float outer_r =
                        radius + (style.stroke_align == StrokeAlign::Inside
                                      ? 0.0f
                                      : (style.stroke_align == StrokeAlign::Center ? width * 0.5f
                                                                                           : width));
                    append_crisp_circle(list, prim.center, std::max(0.0f, outer_r - width * 0.5f),
                                        width, style.stroke);
                } else {
                    const float outer_r =
                        radius + (style.stroke_align == StrokeAlign::Inside
                                      ? 0.0f
                                      : (style.stroke_align == StrokeAlign::Center ? width * 0.5f
                                                                                           : width));
                    append_smooth_circle_ring(list, prim.center, outer_r, width, style.stroke,
                                              0.0f);
                }
            }
            break;
        }
        case PrimitiveShape::Ellipse:
        case PrimitiveShape::EllipseRing: {
            float rx = prim.rx;
            float ry = prim.ry;
            if (rx <= 0.0f || ry <= 0.0f) return;
            glm::vec2 center = prim.center;
            if (style.raster == RasterMode::Crisp && style.snap_physical) {
                const glm::vec4 rect = snap_pixel_rect(
                    list, {center.x - rx, center.y - ry, rx * 2.0f, ry * 2.0f});
                center = {rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f};
                rx = rect.z * 0.5f;
                ry = rect.w * 0.5f;
            }
            const bool only_ring = prim.shape == PrimitiveShape::EllipseRing;
            if (!only_ring && has_fill) {
                if (style.raster == RasterMode::Crisp) {
                    emit_ellipse_quad(list, center, rx, ry, 0.0f, style.fill,
                                      crisp_kind(VertexKind::Ellipse));
                } else {
                    append_smooth_ellipse(list, prim.center, prim.rx, prim.ry, style.fill);
                }
            }
            if (has_stroke || only_ring) {
                const float expand =
                    style.stroke_align == StrokeAlign::Inside
                        ? 0.0f
                        : (style.stroke_align == StrokeAlign::Center ? width * 0.5f : width);
                const float outer_rx = rx + expand;
                const float outer_ry = ry + expand;
                if (style.raster == RasterMode::Crisp) {
                    emit_ellipse_quad(list, center, outer_rx, outer_ry, width, style.stroke,
                                      crisp_kind(VertexKind::Ellipse));
                } else {
                    append_smooth_ellipse_ring(list, prim.center, prim.rx + expand,
                                               prim.ry + expand, width, style.stroke, 0.0f);
                }
            }
            break;
        }
        case PrimitiveShape::Arc: {
            if (prim.radius <= 0.0f) return;
            if (style.raster == RasterMode::Crisp) {
                PrimitivePolicy p;
                p.line_mode = LineWidthMode::Crisp;
                p.min_physical_px = std::max(1.0f, style.min_physical_px);
                append_crisp_arc(list, prim.center, prim.radius, width, prim.start_rad,
                                 prim.end_rad, style.stroke, p);
            } else {
                append_smooth_arc(list, prim.center, prim.radius, width, prim.start_rad,
                                  prim.end_rad, style.stroke, 0.0f);
            }
            break;
        }
        case PrimitiveShape::Triangle: {
            if (!has_fill) break;
            if (style.raster == RasterMode::Crisp) {
                glm::vec2 a = prim.a;
                glm::vec2 b = prim.b;
                glm::vec2 c = prim.c;
                if (style.snap_physical) {
                    a = list.snap(a);
                    b = list.snap(b);
                    c = list.snap(c);
                }
                emit_triangle_quad(list, a, b, c, style.fill,
                                   crisp_kind(VertexKind::Triangle));
            } else {
                append_smooth_triangle(list, prim.a, prim.b, prim.c, style.fill);
            }
            break;
        }
    }
}

} // namespace xel::graphics
