// 公共图元 API：直觉几何名称 + 显式 ShapeStyle
// 内部由 primitive.hpp 的 Crisp/Smooth/FixedPhysical 引擎实现
#pragma once

#include "graphics/shapes/primitive.hpp"
#include <algorithm>
#include <cstddef>

namespace xel::graphics
{
// 常用策略预设
inline ShapeStyle pixel_style()
{
    ShapeStyle s;
    s.raster = RasterMode::Crisp;
    s.width_mode = WidthMode::Quantized;
    s.snap_physical = true;
    s.min_physical_px = 1.0f;
    s.stroke_align = StrokeAlign::Inside;
    s.cap = LineCap::Butt;
    s.join = LineJoin::Miter;
    return s;
}

inline ShapeStyle smooth_style()
{
    ShapeStyle s;
    s.raster = RasterMode::Smooth;
    s.width_mode = WidthMode::Continuous;
    s.snap_physical = false;
    s.min_physical_px = 0.75f;
    s.stroke_align = StrokeAlign::Inside;
    s.cap = LineCap::Round;
    s.join = LineJoin::Round;
    return s;
}

inline ShapeStyle fixed_style(float physical_px = 1.0f)
{
    ShapeStyle s;
    s.raster = RasterMode::Crisp;
    s.width_mode = WidthMode::FixedPhysical;
    s.snap_physical = true;
    s.fixed_physical_px = physical_px;
    s.min_physical_px = 1.0f;
    s.stroke_align = StrokeAlign::Inside;
    s.cap = LineCap::Butt;
    s.join = LineJoin::Miter;
    return s;
}

inline void draw_rect(DrawList& list, glm::vec4 rect, const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Rect;
    prim.rect = rect;
    prim.style = style;
    draw_primitive(list, prim);
}

// 简单纯色矩形快捷入口：Crisp + 量化 + 吸附
inline void draw_rect(DrawList& list, glm::vec4 rect, glm::vec4 fill)
{
    ShapeStyle style = pixel_style();
    style.fill = fill;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    draw_rect(list, rect, style);
}

inline void draw_rounded_rect(DrawList& list, glm::vec4 rect, float radius,
                              const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::RoundedRect;
    prim.rect = rect;
    prim.radius = radius;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_rounded_rect(DrawList& list, glm::vec4 rect, float radius, glm::vec4 fill)
{
    ShapeStyle style = smooth_style();
    style.snap_physical = true;
    style.fill = fill;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    draw_rounded_rect(list, rect, radius, style);
}

// 只画边框：清空 fill
inline void draw_frame(DrawList& list, glm::vec4 rect, float radius, const ShapeStyle& style)
{
    ShapeStyle border = style;
    border.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    draw_rounded_rect(list, rect, radius, border);
}

inline void draw_frame(DrawList& list, glm::vec4 rect, float radius, float thickness,
                       glm::vec4 stroke)
{
    ShapeStyle style = smooth_style();
    style.snap_physical = true;
    style.stroke = stroke;
    style.stroke_width = thickness;
    style.stroke_align = StrokeAlign::Inside;
    draw_frame(list, rect, radius, style);
}

inline void draw_line(DrawList& list, glm::vec2 a, glm::vec2 b, const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Segment;
    prim.a = a;
    prim.b = b;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_line(DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec4 color,
                      float thickness = 1.0f)
{
    ShapeStyle style = pixel_style();
    style.stroke = color;
    style.stroke_width = thickness;
    draw_line(list, a, b, style);
}

inline void draw_polyline(DrawList& list, const glm::vec2* points, std::size_t count,
                          const ShapeStyle& style)
{
    draw_polyline_style(list, points, count, style);
}

inline void draw_polyline(DrawList& list, const glm::vec2* points, std::size_t count,
                          glm::vec4 color, float thickness = 1.0f)
{
    ShapeStyle style = pixel_style();
    style.stroke = color;
    style.stroke_width = thickness;
    draw_polyline(list, points, count, style);
}

inline void draw_circle(DrawList& list, glm::vec2 center, float radius, const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Circle;
    prim.center = center;
    prim.radius = radius;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_circle(DrawList& list, glm::vec2 center, float radius, glm::vec4 fill)
{
    ShapeStyle style = pixel_style();
    style.fill = fill;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    draw_circle(list, center, radius, style);
}

inline void draw_ring(DrawList& list, glm::vec2 center, float radius, const ShapeStyle& style)
{
    ShapeStyle ring = style;
    ring.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    Primitive prim;
    prim.shape = PrimitiveShape::Ring;
    prim.center = center;
    prim.radius = radius;
    prim.style = ring;
    draw_primitive(list, prim);
}

inline void draw_ring(DrawList& list, glm::vec2 center, float radius, glm::vec4 stroke,
                      float thickness = 1.0f)
{
    ShapeStyle style = pixel_style();
    style.stroke = stroke;
    style.stroke_width = thickness;
    draw_ring(list, center, radius, style);
}

inline void draw_ellipse(DrawList& list, glm::vec2 center, float rx, float ry,
                         const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Ellipse;
    prim.center = center;
    prim.rx = rx;
    prim.ry = ry;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_ellipse_ring(DrawList& list, glm::vec2 center, float rx, float ry,
                              const ShapeStyle& style)
{
    ShapeStyle ring = style;
    ring.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    Primitive prim;
    prim.shape = PrimitiveShape::EllipseRing;
    prim.center = center;
    prim.rx = rx;
    prim.ry = ry;
    prim.style = ring;
    draw_primitive(list, prim);
}

inline void draw_arc(DrawList& list, glm::vec2 center, float radius, float start_rad,
                     float end_rad, const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Arc;
    prim.center = center;
    prim.radius = radius;
    prim.start_rad = start_rad;
    prim.end_rad = end_rad;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_triangle(DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec2 c,
                          const ShapeStyle& style)
{
    Primitive prim;
    prim.shape = PrimitiveShape::Triangle;
    prim.a = a;
    prim.b = b;
    prim.c = c;
    prim.style = style;
    draw_primitive(list, prim);
}

inline void draw_triangle(DrawList& list, glm::vec2 a, glm::vec2 b, glm::vec2 c,
                          glm::vec4 fill)
{
    ShapeStyle style = pixel_style();
    style.fill = fill;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    draw_triangle(list, a, b, c, style);
}

inline void draw_diamond(DrawList& list, glm::vec2 center, float radius,
                         const ShapeStyle& style)
{
    if (style.fill.a <= 0.0f) return;
    const bool crisp = style.raster == RasterMode::Crisp;
    const uint32_t kind = crisp ? crisp_kind(VertexKind::Rect)
                                : static_cast<uint32_t>(VertexKind::Rect);
    emit_diamond_quad(list, center, radius, style.fill, kind, crisp && style.snap_physical);
}

inline void draw_diamond(DrawList& list, glm::vec2 center, float radius, glm::vec4 fill)
{
    ShapeStyle style = smooth_style();
    style.fill = fill;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    draw_diamond(list, center, radius, style);
}

// 图片：像素图（PixelArt，Nearest + 物理吸附）/ 普通图片（Picture，Linear + 保留浮点）
inline void draw_sprite(DrawList& list, TextureHandle texture, glm::vec4 rect,
                        glm::vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f},
                        glm::vec4 uv = {0.0f, 0.0f, 1.0f, 1.0f},
                        TextureUsage usage = TextureUsage::Picture)
{
    ImagePrimitive image;
    image.texture = texture;
    image.rect = rect;
    image.uv = uv;
    image.tint = tint;
    image.usage = usage;
    append_image(list, image);
}

// MTSDF 图标图集
struct IconPrimitive
{
    TextureHandle texture = kNoTexture;
    glm::vec4 rect{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 uv{0.0f, 0.0f, 1.0f, 1.0f};
    glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float px_range = 0.0f;
    float outline_px = 0.0f;
    bool snap_physical = true;
};

inline void draw_icon(DrawList& list, const IconPrimitive& icon)
{
    const glm::vec4 rect = icon.snap_physical ? snap_pixel_rect(list, icon.rect) : icon.rect;
    emit_icon(list, icon.texture, icon.uv, rect, icon.color, icon.px_range, icon.outline_px);
}

inline void draw_inset_shadow(DrawList& list, glm::vec4 rect, float radius, float size,
                              glm::vec4 color)
{
    if (size <= 0.0f || color.a <= 0.0f || rect.z <= 0.0f || rect.w <= 0.0f) return;
    constexpr int layers = 4;
    ShapeStyle style = smooth_style();
    style.fill = color;
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    for (int i = 0; i < layers; ++i) {
        const float k = static_cast<float>(i + 1) / static_cast<float>(layers);
        const float height = std::min(rect.w, size * k);
        draw_rounded_rect(list, {rect.x, rect.y, rect.z, height}, radius, style);
    }
}
} // namespace xel::graphics
