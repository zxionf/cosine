// 图元像素对齐与缩放策略：Crisp / Smooth / FixedPhysical
#pragma once

#include "graphics/drawable.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace xel::graphics
{
enum class LineWidthMode
{
    Crisp,
    Smooth,
    FixedPhysical,
};

enum class StrokeAlign
{
    Inside,
    Center,
    Outside,
};

enum class LineCap
{
    Butt,
    Square,
    Round,
};

enum class LineJoin
{
    Miter,
    Bevel,
    Round,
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

inline void rasterize_crisp_segment(std::vector<std::pair<int, int>>& cells, int width_px,
                                    int x0, int y0, int x1, int y1)
{
    const int start = -(width_px / 2);
    const int end = start + width_px;
    const int dx = std::abs(x1 - x0);
    const int sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0);
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int oy = start; oy < end; ++oy) {
            for (int ox = start; ox < end; ++ox) cells.emplace_back(x0 + ox, y0 + oy);
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

inline void emit_crisp_cells(DrawList& list, std::vector<std::pair<int, int>>& cells,
                             glm::vec4 color)
{
    if (cells.empty()) return;
    std::sort(cells.begin(), cells.end(), [](const std::pair<int, int>& a,
                                               const std::pair<int, int>& b) {
        return a.second != b.second ? a.second < b.second : a.first < b.first;
    });
    cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
    const float s = list.pixel_scale();
    std::size_t i = 0;
    while (i < cells.size()) {
        const int y = cells[i].second;
        int x0 = cells[i].first;
        int x1 = x0;
        std::size_t j = i + 1;
        while (j < cells.size() && cells[j].second == y && cells[j].first == x1 + 1) {
            x1 = cells[j].first;
            ++j;
        }
        append_pixel_rect(list, {static_cast<float>(x0) / s, static_cast<float>(y) / s,
                                 static_cast<float>(x1 - x0 + 1) / s, 1.0f / s},
                          color);
        i = j;
    }
}

// Crisp 任意角度线段：像素级栅格化 合并为不重叠水平像素带
inline void append_crisp_line(DrawList& list, glm::vec2 a, glm::vec2 b,
                              float thickness_logical, glm::vec4 color,
                              const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const int width_px = crisp_line_px(list, thickness_logical, policy);
    std::vector<std::pair<int, int>> cells;
    rasterize_crisp_segment(cells, width_px, static_cast<int>(std::lround(a.x * s)),
                            static_cast<int>(std::lround(a.y * s)),
                            static_cast<int>(std::lround(b.x * s)),
                            static_cast<int>(std::lround(b.y * s)));
    emit_crisp_cells(list, cells, color);
}

// 扫描圆/圆弧物理像素中心 收集像素单元
inline void rasterize_crisp_circle_cells(std::vector<std::pair<int, int>>& cells, double cx,
                                         double cy, double r_px, int width_px, bool arc,
                                         double start_rad, double end_rad)
{
    if (r_px <= 0.0) {
        cells.emplace_back(static_cast<int>(std::floor(cx)),
                           static_cast<int>(std::floor(cy)));
        return;
    }
    const double half = std::max(0.75, width_px * 0.5);
    const double outer = r_px + half + 1.0;
    const int x0 = static_cast<int>(std::floor(cx - outer));
    const int y0 = static_cast<int>(std::floor(cy - outer));
    const int x1 = static_cast<int>(std::ceil(cx + outer));
    const int y1 = static_cast<int>(std::ceil(cy + outer));
    double a0 = start_rad;
    double a1 = end_rad;
    if (arc) {
        while (a0 < 0.0) a0 += 6.283185307179586;
        while (a0 >= 6.283185307179586) a0 -= 6.283185307179586;
        while (a1 < a0) a1 += 6.283185307179586;
        if (a1 - a0 >= 6.283185307179586) arc = false;
    }
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const double dx = (static_cast<double>(x) + 0.5) - cx;
            const double dy = (static_cast<double>(y) + 0.5) - cy;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (std::fabs(d - r_px) > half) continue;
            if (arc) {
                double a = std::atan2(dy, dx);
                if (a < 0.0) a += 6.283185307179586;
                if (a < a0) a += 6.283185307179586;
                if (a > a1 + 1.0e-6) continue;
            }
            cells.emplace_back(x, y);
        }
    }
    if (cells.empty()) {
        cells.emplace_back(static_cast<int>(std::floor(cx)),
                           static_cast<int>(std::floor(cy)));
    }
}

// Crisp 实心圆盘
inline void append_crisp_disk(DrawList& list, glm::vec2 center, float radius_logical,
                              glm::vec4 color)
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    const double cx = static_cast<double>(center.x) * s;
    const double cy = static_cast<double>(center.y) * s;
    const double r_px = static_cast<double>(radius_logical) * s;
    std::vector<std::pair<int, int>> cells;
    const double outer = std::max(r_px, 0.5) + 1.0;
    const int x0 = static_cast<int>(std::floor(cx - outer));
    const int y0 = static_cast<int>(std::floor(cy - outer));
    const int x1 = static_cast<int>(std::ceil(cx + outer));
    const int y1 = static_cast<int>(std::ceil(cy + outer));
    if (r_px <= 0.5) {
        cells.emplace_back(static_cast<int>(std::floor(cx)),
                           static_cast<int>(std::floor(cy)));
    } else {
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const double dx = (static_cast<double>(x) + 0.5) - cx;
                const double dy = (static_cast<double>(y) + 0.5) - cy;
                if (dx * dx + dy * dy <= r_px * r_px) cells.emplace_back(x, y);
            }
        }
        if (cells.empty()) {
            cells.emplace_back(static_cast<int>(std::floor(cx)),
                               static_cast<int>(std::floor(cy)));
        }
    }
    emit_crisp_cells(list, cells, color);
}

// Crisp 圆环
inline void append_crisp_circle(DrawList& list, glm::vec2 center, float radius_logical,
                                float thickness_logical, glm::vec4 color,
                                const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    std::vector<std::pair<int, int>> cells;
    rasterize_crisp_circle_cells(cells, static_cast<double>(center.x) * s,
                                 static_cast<double>(center.y) * s,
                                 static_cast<double>(radius_logical) * s,
                                 crisp_line_px(list, thickness_logical, policy), false, 0.0,
                                 6.283185307179586);
    emit_crisp_cells(list, cells, color);
}

// Crisp 圆弧（角度为弧度 逆时针 从 start 到 end）
inline void append_crisp_arc(DrawList& list, glm::vec2 center, float radius_logical,
                             float thickness_logical, float start_rad, float end_rad,
                             glm::vec4 color, const PrimitivePolicy& policy = {})
{
    if (color.a <= 0.0f || radius_logical <= 0.0f) return;
    const float s = list.pixel_scale();
    std::vector<std::pair<int, int>> cells;
    rasterize_crisp_circle_cells(cells, static_cast<double>(center.x) * s,
                                 static_cast<double>(center.y) * s,
                                 static_cast<double>(radius_logical) * s,
                                 crisp_line_px(list, thickness_logical, policy), true,
                                 start_rad, end_rad);
    emit_crisp_cells(list, cells, color);
}

// Crisp 折线：所有段合并去重 连接处不会重复覆盖半透明色
inline void append_crisp_polyline(DrawList& list, const glm::vec2* points, std::size_t count,
                                  float thickness_logical, glm::vec4 color,
                                  const PrimitivePolicy& policy = {})
{
    if (points == nullptr || count == 0 || color.a <= 0.0f) return;
    const float s = list.pixel_scale();
    const int width_px = crisp_line_px(list, thickness_logical, policy);
    std::vector<std::pair<int, int>> cells;
    if (count == 1) {
        rasterize_crisp_segment(cells, width_px,
                                static_cast<int>(std::lround(points[0].x * s)),
                                static_cast<int>(std::lround(points[0].y * s)),
                                static_cast<int>(std::lround(points[0].x * s)),
                                static_cast<int>(std::lround(points[0].y * s)));
    } else {
        for (std::size_t i = 0; i + 1 < count; ++i) {
            rasterize_crisp_segment(cells, width_px,
                                    static_cast<int>(std::lround(points[i].x * s)),
                                    static_cast<int>(std::lround(points[i].y * s)),
                                    static_cast<int>(std::lround(points[i + 1].x * s)),
                                    static_cast<int>(std::lround(points[i + 1].y * s)));
        }
    }
    emit_crisp_cells(list, cells, color);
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
enum class RasterMode
{
    Crisp,
    Smooth,
};

enum class WidthScaleMode
{
    Quantized,
    Continuous,
    FixedPhysical,
};

enum class PrimitiveShape
{
    Rect,
    RoundedRect,
    Segment,
    Polyline,
    Circle,
    Ring,
    Ellipse,
    EllipseRing,
    Arc,
    Triangle,
};

struct PrimitiveStyle
{
    glm::vec4 fill{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 stroke{1.0f, 1.0f, 1.0f, 1.0f};
    float stroke_width = 1.0f;
    RasterMode raster = RasterMode::Crisp;
    WidthScaleMode width_mode = WidthScaleMode::Quantized;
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
    PrimitiveStyle style{};
};

inline float primitive_style_width(const DrawList& list, float thickness_logical,
                                   const PrimitiveStyle& style)
{
    const float s = list.pixel_scale();
    switch (style.width_mode) {
        case WidthScaleMode::Continuous:
            return std::max(thickness_logical, std::max(0.0f, style.min_physical_px) / s);
        case WidthScaleMode::FixedPhysical:
            return std::max(1.0f, style.fixed_physical_px) / s;
        case WidthScaleMode::Quantized:
        default: {
            const float px = std::floor(thickness_logical * s + 0.5f - 1.0e-4f);
            return std::max({1.0f, style.min_physical_px, px}) / s;
        }
    }
}

inline glm::vec4 snap_style_rect(const DrawList& list, glm::vec4 rect, const PrimitiveStyle& style)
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

template <typename F>
inline void append_crisp_shape_cells(DrawList& list, glm::vec4 bbox, F&& inside,
                                     glm::vec4 color, glm::vec2 fallback_point)
{
    if (color.a <= 0.0f || bbox.z <= 0.0f || bbox.w <= 0.0f) return;
    const float s = list.pixel_scale();
    const int x0 = static_cast<int>(std::floor(bbox.x * s));
    const int y0 = static_cast<int>(std::floor(bbox.y * s));
    const int x1 = static_cast<int>(std::ceil((bbox.x + bbox.z) * s)) - 1;
    const int y1 = static_cast<int>(std::ceil((bbox.y + bbox.w) * s)) - 1;
    std::vector<std::pair<int, int>> cells;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const glm::vec2 p{(static_cast<float>(x) + 0.5f) / s,
                              (static_cast<float>(y) + 0.5f) / s};
            if (inside(p)) cells.emplace_back(x, y);
        }
    }
    if (cells.empty()) {
        cells.emplace_back(static_cast<int>(std::floor(fallback_point.x * s)),
                           static_cast<int>(std::floor(fallback_point.y * s)));
    }
    emit_crisp_cells(list, cells, color);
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
    const PrimitiveStyle& style = prim.style;
    const float width = primitive_style_width(list, style.stroke_width, style);
    const bool has_fill = style.fill.a > 0.0f;
    const bool has_stroke = style.stroke.a > 0.0f && style.stroke_width > 0.0f;

    switch (prim.shape) {
        case PrimitiveShape::Rect:
        case PrimitiveShape::RoundedRect: {
            const float radius = prim.shape == PrimitiveShape::RoundedRect ? prim.radius : 0.0f;
            const glm::vec4 rect = snap_style_rect(list, prim.rect, style);
            if (rect.z <= 0.0f || rect.w <= 0.0f) return;
            const float r = std::clamp(radius, 0.0f, std::min(rect.z, rect.w) * 0.5f);
            if (has_fill) {
                if (style.raster == RasterMode::Crisp) {
                    append_crisp_shape_cells(
                        list, rect,
                        [&](glm::vec2 p) { return inside_rounded_rect(p, rect, r); }, style.fill,
                        {rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f});
                } else {
                    append_smooth_rounded_rect(list, rect, r, style.fill);
                }
            }
            if (has_stroke) {
                const AlignedOuter outer = aligned_outer_rect(rect, r, width, style.stroke_align);
                if (style.raster == RasterMode::Crisp) {
                    append_crisp_shape_cells(
                        list, outer.rect,
                        [&](glm::vec2 p) {
                            return inside_rounded_ring(p, outer.rect, outer.radius, width);
                        },
                        style.stroke,
                        {outer.rect.x + outer.rect.z * 0.5f, outer.rect.y + outer.rect.w * 0.5f});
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
            if (prim.points.empty()) return;
            std::vector<glm::vec2> pts = prim.points;
            if (style.snap_physical) {
                for (auto& p : pts) p = list.snap(p);
            }
            if (style.raster == RasterMode::Crisp) {
                PrimitivePolicy p;
                p.line_mode = LineWidthMode::Crisp;
                p.min_physical_px = std::max(1.0f, style.min_physical_px);
                append_crisp_polyline(list, pts.data(), pts.size(), width, style.stroke, p);
            } else {
                append_smooth_polyline(list, pts.data(), pts.size(), width, style.stroke,
                                       style.cap, style.join, 0.0f, style.miter_limit);
            }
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
                    const float s = list.pixel_scale();
                    const float outer_r =
                        radius + (style.stroke_align == StrokeAlign::Inside
                                      ? 0.0f
                                      : (style.stroke_align == StrokeAlign::Center ? width * 0.5f
                                                                                           : width));
                    const float inner_r = std::max(0.0f, outer_r - width);
                    const int x0 =
                        static_cast<int>(std::floor((prim.center.x - outer_r) * s));
                    const int y0 =
                        static_cast<int>(std::floor((prim.center.y - outer_r) * s));
                    const int x1 =
                        static_cast<int>(std::ceil((prim.center.x + outer_r) * s));
                    const int y1 =
                        static_cast<int>(std::ceil((prim.center.y + outer_r) * s));
                    std::vector<std::pair<int, int>> cells;
                    for (int y = y0; y <= y1; ++y) {
                        for (int x = x0; x <= x1; ++x) {
                            const glm::vec2 p{(x + 0.5f) / s, (y + 0.5f) / s};
                            const float dx = p.x - prim.center.x;
                            const float dy = p.y - prim.center.y;
                            const float d = std::sqrt(dx * dx + dy * dy);
                            if (d <= outer_r && d >= inner_r) cells.emplace_back(x, y);
                        }
                    }
                    if (!cells.empty()) {
                        emit_crisp_cells(list, cells, style.stroke);
                    } else {
                        append_crisp_disk(list, prim.center, std::max(0.5f, width * 0.5f),
                                          style.stroke);
                    }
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
            const float rx = prim.rx;
            const float ry = prim.ry;
            if (rx <= 0.0f || ry <= 0.0f) return;
            const bool only_ring = prim.shape == PrimitiveShape::EllipseRing;
            if (!only_ring && has_fill) {
                if (style.raster == RasterMode::Crisp) {
                    const glm::vec4 bbox{prim.center.x - rx, prim.center.y - ry, rx * 2.0f,
                                         ry * 2.0f};
                    append_crisp_shape_cells(
                        list, bbox,
                        [&](glm::vec2 p) { return inside_ellipse(p, prim.center, rx, ry); },
                        style.fill, prim.center);
                } else {
                    append_smooth_ellipse(list, prim.center, rx, ry, style.fill);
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
                    const float inner_rx = std::max(0.0f, outer_rx - width);
                    const float inner_ry = std::max(0.0f, outer_ry - width);
                    const glm::vec4 bbox{prim.center.x - outer_rx, prim.center.y - outer_ry,
                                         outer_rx * 2.0f, outer_ry * 2.0f};
                    append_crisp_shape_cells(
                        list, bbox,
                        [&](glm::vec2 p) {
                            return inside_ellipse(p, prim.center, outer_rx, outer_ry) &&
                                   !inside_ellipse(p, prim.center, inner_rx, inner_ry);
                        },
                        style.stroke, prim.center);
                } else {
                    append_smooth_ellipse_ring(list, prim.center, outer_rx, outer_ry, width,
                                               style.stroke, 0.0f);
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
                const float min_x = std::min({prim.a.x, prim.b.x, prim.c.x});
                const float min_y = std::min({prim.a.y, prim.b.y, prim.c.y});
                const float max_x = std::max({prim.a.x, prim.b.x, prim.c.x});
                const float max_y = std::max({prim.a.y, prim.b.y, prim.c.y});
                const glm::vec4 bbox{min_x, min_y, max_x - min_x, max_y - min_y};
                const glm::vec2 mid{(prim.a.x + prim.b.x + prim.c.x) / 3.0f,
                                    (prim.a.y + prim.b.y + prim.c.y) / 3.0f};
                append_crisp_shape_cells(
                    list, bbox,
                    [&](glm::vec2 p) { return inside_triangle(p, prim.a, prim.b, prim.c); },
                    style.fill, mid);
            } else {
                append_smooth_triangle(list, prim.a, prim.b, prim.c, style.fill);
            }
            break;
        }
    }
}

} // namespace xel::graphics
