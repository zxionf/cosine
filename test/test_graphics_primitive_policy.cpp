#include "graphics/drawable.hpp"
#include "graphics/shapes/primitive.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace xel;

namespace
{
bool near(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

graphics::DrawList make_list(float pixel_scale)
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 1000.0f, 1000.0f});
    list.set_pixel_scale(pixel_scale);
    return list;
}

void test_crisp_line_quantization()
{
    for (const float s : {0.25f, 0.5f, 1.0f, 1.25f, 1.49f, 1.5f, 1.9f, 2.0f, 2.5f, 3.0f, 4.0f}) {
        const auto list = make_list(s);
        const float logical = graphics::crisp_line_logical(list, 1.0f);
        const float px = logical * s;
        assert(px >= 1.0f - 1e-3f);
        assert(std::fabs(px - std::round(px)) < 1e-3f);
        const float expected = std::max(1.0f, std::floor(s + 0.5f - 1.0e-4f));
        assert(near(px, expected, 1e-3f));
    }
    const auto s1 = make_list(1.0f);
    assert(near(graphics::crisp_line_logical(s1, 1.0f), 1.0f));
    const auto s15 = make_list(1.5f);
    assert(near(graphics::crisp_line_logical(s15, 1.0f) * 1.5f, 1.0f));
    const auto s2 = make_list(2.0f);
    assert(near(graphics::crisp_line_logical(s2, 1.0f) * 2.0f, 2.0f));
    // 1.6 逻辑线宽更接近 2 物理像素
    assert(near(graphics::crisp_line_logical(s1, 1.6f) * 1.0f, 2.0f));
}

void test_policy_line_widths()
{
    for (const float s : {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(s);
        graphics::PrimitivePolicy p;
        p.line_mode = graphics::LineWidthMode::Crisp;
        const float crisp = graphics::primitive_line_width(list, 1.0f, p) * s;
        assert(near(crisp, std::max(1.0f, std::floor(s + 0.5f - 1.0e-4f)), 1e-3f));
        p.line_mode = graphics::LineWidthMode::Smooth;
        p.min_physical_px = 0.75f;
        assert(near(graphics::primitive_line_width(list, 1.0f, p) * s,
                    std::max(1.0f * s, 0.75f), 1e-3f));
        p.line_mode = graphics::LineWidthMode::FixedPhysical;
        p.fixed_physical_px = 1.0f;
        assert(near(graphics::primitive_line_width(list, 1.0f, p) * s, 1.0f, 1e-3f));
    }
}

void test_scale_matrix_grid_and_frame()
{
    for (const float s : {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(s);
        const int cpx = std::max(1, static_cast<int>(std::lround(16.0f * s)));
        const int origin = static_cast<int>(std::lround(10.3f * s));
        const float x0 = static_cast<float>(origin) / s;
        const float size = static_cast<float>(cpx) / s;
        const glm::vec4 a = graphics::snap_pixel_rect(list, {x0, x0, size, size});
        const glm::vec4 b = graphics::snap_pixel_rect(list, {x0 + size, x0, size, size});
        assert(near(a.x + a.z, b.x, 1e-3f));
        assert(near(a.z, size, 1e-3f));
        assert(std::fabs(a.x * s - std::round(a.x * s)) < 1e-3f);
        assert(std::fabs(a.z * s - std::round(a.z * s)) < 1e-3f);
        auto framed = make_list(s);
        graphics::append_crisp_frame(framed, {x0, x0, size * 4.0f, size * 4.0f}, 1.0f,
                                     {1.0f, 1.0f, 1.0f, 0.5f});
        for (const auto& v : framed.batches().front().vertices) {
            assert(std::fabs(v.pos.x * s - std::round(v.pos.x * s)) < 1e-3f);
            assert(std::fabs(v.pos.y * s - std::round(v.pos.y * s)) < 1e-3f);
        }
    }
}

void test_fixed_physical_line()
{
    for (const float s : {0.25f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(s);
        const float logical = graphics::fixed_line_logical(list, 1.0f);
        assert(near(logical * s, 1.0f, 1e-3f));
    }
}

void test_snap_pixel_rect_size()
{
    for (const float s : {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(s);
        const glm::vec4 r = graphics::snap_pixel_rect(list, {10.3f, 20.7f, 1.0f, 1.0f});
        assert(std::fabs(r.x * s - std::round(r.x * s)) < 1e-3f);
        assert(std::fabs(r.y * s - std::round(r.y * s)) < 1e-3f);
        assert(std::fabs(r.z * s - std::round(r.z * s)) < 1e-3f);
        assert(std::fabs(r.w * s - std::round(r.w * s)) < 1e-3f);
        assert(r.z * s >= 1.0f - 1e-3f);
        assert(r.w * s >= 1.0f - 1e-3f);
    }
    const auto list = make_list(1.0f);
    const glm::vec4 tiny = graphics::snap_pixel_rect(list, {0.2f, 0.2f, 0.1f, 0.1f});
    assert(near(tiny.z, 1.0f));
    assert(near(tiny.w, 1.0f));
}

void test_crisp_frame_strips_do_not_overlap()
{
    const auto list = make_list(1.5f);
    graphics::DrawList target = make_list(1.5f);
    graphics::append_crisp_frame(target, {10.3f, 20.2f, 100.0f, 60.0f}, 1.0f,
                                 {0.5f, 0.5f, 0.5f, 0.5f});
    assert(!target.batches().empty());
    const auto& batch = target.batches().front();
    // 4 条独立矩形带 = 16 顶点 24 索引
    assert(batch.vertices.size() == 16);
    // 半透明颜色不能叠角：每个顶点 alpha 已经是预乘后的单层值
    for (const auto& v : batch.vertices) {
        assert(near(v.color.a, 0.5f, 1e-3f));
        // 所有坐标必须落在物理像素边界上
        assert(std::fabs(v.pos.x * 1.5f - std::round(v.pos.x * 1.5f)) < 1e-3f);
        assert(std::fabs(v.pos.y * 1.5f - std::round(v.pos.y * 1.5f)) < 1e-3f);
    }
    // 4 条带的矩形几何不应互相重叠
    std::vector<glm::vec4> rects;
    for (std::size_t i = 0; i < batch.vertices.size(); i += 4) {
        const glm::vec2 p0 = batch.vertices[i].pos;
        const glm::vec2 p2 = batch.vertices[i + 2].pos;
        rects.push_back({p0.x, p0.y, p2.x - p0.x, p2.y - p0.y});
    }
    for (std::size_t i = 0; i < rects.size(); ++i) {
        for (std::size_t j = i + 1; j < rects.size(); ++j) {
            const float ox = std::min(rects[i].x + rects[i].z, rects[j].x + rects[j].z) -
                             std::max(rects[i].x, rects[j].x);
            const float oy = std::min(rects[i].y + rects[i].w, rects[j].y + rects[j].w) -
                             std::max(rects[i].y, rects[j].y);
            assert(!(ox > 1e-3f && oy > 1e-3f));
        }
    }
}

void test_unified_primitive_dispatch()
{
    auto crisp = make_list(1.5f);
    graphics::Primitive rect;
    rect.shape = graphics::PrimitiveShape::Rect;
    rect.rect = {10.3f, 20.2f, 60.0f, 40.0f};
    rect.style.fill = {0.2f, 0.4f, 0.6f, 1.0f};
    rect.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    rect.style.stroke_width = 1.0f;
    rect.style.raster = graphics::RasterMode::Crisp;
    rect.style.width_mode = graphics::WidthScaleMode::Quantized;
    rect.style.stroke_align = graphics::StrokeAlign::Outside;
    graphics::draw_primitive(crisp, rect);
    assert(!crisp.batches().empty());
    for (const auto& v : crisp.batches().front().vertices) {
        assert(std::fabs(v.pos.x * 1.5f - std::round(v.pos.x * 1.5f)) < 1e-3f);
        assert(std::fabs(v.pos.y * 1.5f - std::round(v.pos.y * 1.5f)) < 1e-3f);
    }

    auto smooth = make_list(1.0f);
    graphics::Primitive seg;
    seg.shape = graphics::PrimitiveShape::Segment;
    seg.a = {10.0f, 10.0f};
    seg.b = {60.0f, 30.0f};
    seg.style.raster = graphics::RasterMode::Smooth;
    seg.style.width_mode = graphics::WidthScaleMode::Continuous;
    seg.style.min_physical_px = 0.75f;
    seg.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    seg.style.stroke_width = 2.0f;
    seg.style.snap_physical = false;
    seg.style.cap = graphics::LineCap::Round;
    graphics::draw_primitive(smooth, seg);
    assert(!smooth.batches().empty());
    assert(!smooth.batches().front().vertices.empty());

    // 各种形状都能通过统一入口绘制
    auto shapes = make_list(1.0f);
    graphics::Primitive circle;
    circle.shape = graphics::PrimitiveShape::Circle;
    circle.center = {30.0f, 30.0f};
    circle.radius = 12.0f;
    circle.style.fill = {0.5f, 0.8f, 0.5f, 1.0f};
    circle.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    circle.style.stroke_width = 2.0f;
    graphics::draw_primitive(shapes, circle);
    graphics::Primitive ring = circle;
    ring.shape = graphics::PrimitiveShape::Ring;
    ring.style.fill.a = 0.0f;
    graphics::draw_primitive(shapes, ring);
    graphics::Primitive ellipse;
    ellipse.shape = graphics::PrimitiveShape::Ellipse;
    ellipse.center = {70.0f, 30.0f};
    ellipse.rx = 16.0f;
    ellipse.ry = 8.0f;
    ellipse.style.raster = graphics::RasterMode::Smooth;
    ellipse.style.width_mode = graphics::WidthScaleMode::Continuous;
    ellipse.style.snap_physical = false;
    ellipse.style.fill = {0.7f, 0.6f, 0.9f, 1.0f};
    ellipse.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    graphics::draw_primitive(shapes, ellipse);
    graphics::Primitive arc;
    arc.shape = graphics::PrimitiveShape::Arc;
    arc.center = {100.0f, 30.0f};
    arc.radius = 12.0f;
    arc.start_rad = 0.0f;
    arc.end_rad = 3.14f;
    arc.style.raster = graphics::RasterMode::Crisp;
    arc.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    arc.style.stroke_width = 1.0f;
    graphics::draw_primitive(shapes, arc);
    graphics::Primitive tri;
    tri.shape = graphics::PrimitiveShape::Triangle;
    tri.a = {10.0f, 80.0f};
    tri.b = {50.0f, 80.0f};
    tri.c = {30.0f, 50.0f};
    tri.style.fill = {0.9f, 0.5f, 0.3f, 1.0f};
    tri.style.raster = graphics::RasterMode::Crisp;
    graphics::draw_primitive(shapes, tri);
    graphics::Primitive poly;
    poly.shape = graphics::PrimitiveShape::Polyline;
    poly.points = {{10.0f, 120.0f}, {40.0f, 100.0f}, {70.0f, 120.0f}};
    poly.style.stroke = {0.8f, 0.9f, 1.0f, 1.0f};
    poly.style.stroke_width = 2.0f;
    poly.style.raster = graphics::RasterMode::Smooth;
    poly.style.snap_physical = false;
    graphics::draw_primitive(shapes, poly);
    assert(!shapes.batches().empty());

    // 宽度策略
    const auto l = make_list(1.5f);
    graphics::PrimitiveStyle st;
    st.width_mode = graphics::WidthScaleMode::Quantized;
    assert(near(graphics::primitive_style_width(l, 1.0f, st) * 1.5f, 1.0f, 1e-3f));
    st.width_mode = graphics::WidthScaleMode::FixedPhysical;
    assert(near(graphics::primitive_style_width(l, 4.0f, st) * 1.5f, 1.0f, 1e-3f));
    st.width_mode = graphics::WidthScaleMode::Continuous;
    st.min_physical_px = 0.75f;
    assert(near(graphics::primitive_style_width(l, 2.0f, st) * 1.5f, 3.0f, 1e-3f));
}

void test_crisp_line_horizontal_and_polyline()
{
    auto list = make_list(1.0f);
    graphics::append_crisp_line(list, {2.0f, 3.0f}, {5.0f, 3.0f}, 1.0f,
                                {1.0f, 1.0f, 1.0f, 0.5f});
    assert(list.batches().size() == 1);
    const auto& b = list.batches().front();
    assert(b.vertices.size() == 4);
    assert(near(b.vertices[0].pos.x, 2.0f) && near(b.vertices[0].pos.y, 3.0f));
    assert(near(b.vertices[2].pos.x, 6.0f) && near(b.vertices[2].pos.y, 4.0f));
    assert(near(b.vertices[0].color.a, 0.5f, 1e-3f));

    auto plist = make_list(1.0f);
    const glm::vec2 pts[3] = {{2.0f, 2.0f}, {6.0f, 6.0f}, {10.0f, 2.0f}};
    graphics::append_crisp_polyline(plist, pts, 3, 1.0f, {1.0f, 1.0f, 1.0f, 0.5f});
    assert(!plist.batches().empty());
    const auto& pb = plist.batches().front();
    assert(pb.vertices.size() >= 8);
    for (std::size_t i = 0; i < pb.vertices.size(); ++i) {
        const auto& v = pb.vertices[i];
        assert(near(v.pos.x - std::round(v.pos.x), 0.0f, 1e-3f));
        assert(near(v.pos.y - std::round(v.pos.y), 0.0f, 1e-3f));
        assert(near(v.color.a, 0.5f, 1e-3f));
    }
    std::vector<glm::vec4> rects;
    for (std::size_t i = 0; i < pb.vertices.size(); i += 4) {
        const glm::vec2 p0 = pb.vertices[i].pos;
        const glm::vec2 p2 = pb.vertices[i + 2].pos;
        rects.push_back({p0.x, p0.y, p2.x - p0.x, p2.y - p0.y});
    }
    for (std::size_t i = 0; i < rects.size(); ++i) {
        for (std::size_t j = i + 1; j < rects.size(); ++j) {
            const float ox = std::min(rects[i].x + rects[i].z, rects[j].x + rects[j].z) -
                             std::max(rects[i].x, rects[j].x);
            const float oy = std::min(rects[i].y + rects[i].w, rects[j].y + rects[j].w) -
                             std::max(rects[i].y, rects[j].y);
            assert(!(ox > 1e-3f && oy > 1e-3f));
        }
    }
}

void test_crisp_line_scaled_width()
{
    auto list15 = make_list(1.5f);
    graphics::append_crisp_line(list15, {2.0f, 2.0f}, {6.0f, 2.0f}, 1.0f,
                                {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& b15 = list15.batches().front();
    for (std::size_t i = 0; i < b15.vertices.size(); i += 4) {
        const float h_px = (b15.vertices[i + 2].pos.y - b15.vertices[i].pos.y) * 1.5f;
        assert(near(h_px, 1.0f, 1e-3f));
    }
    auto list2 = make_list(2.0f);
    graphics::append_crisp_line(list2, {2.0f, 2.0f}, {6.0f, 2.0f}, 1.0f,
                                {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& b2 = list2.batches().front();
    assert(b2.vertices.size() / 4 == 2);
    for (std::size_t i = 0; i < b2.vertices.size(); i += 4) {
        const float h_px = (b2.vertices[i + 2].pos.y - b2.vertices[i].pos.y) * 2.0f;
        assert(near(h_px, 1.0f, 1e-3f));
    }
}

void test_crisp_circle_and_arc()
{
    for (const float s : {0.25f, 1.0f, 1.5f, 2.0f}) {
        auto list = make_list(s);
        graphics::append_crisp_disk(list, {20.0f, 20.0f}, 8.0f, {1.0f, 1.0f, 1.0f, 0.5f});
        assert(!list.batches().empty());
        const auto& b = list.batches().front();
        assert(!b.vertices.empty() && b.vertices.size() % 4 == 0);
        for (const auto& v : b.vertices) {
            assert(std::fabs(v.pos.x * s - std::round(v.pos.x * s)) < 1e-3f);
            assert(std::fabs(v.pos.y * s - std::round(v.pos.y * s)) < 1e-3f);
            assert(near(v.color.a, 0.5f, 1e-3f));
        }

        auto ring = make_list(s);
        graphics::append_crisp_circle(ring, {20.0f, 20.0f}, 8.0f, 1.0f,
                                      {1.0f, 1.0f, 1.0f, 1.0f});
        assert(!ring.batches().empty());
        assert(ring.batches().front().vertices.size() % 4 == 0);

        auto arc = make_list(s);
        graphics::append_crisp_arc(arc, {20.0f, 20.0f}, 8.0f, 1.0f, 0.0f, 1.5708f,
                                   {1.0f, 1.0f, 1.0f, 1.0f});
        assert(!arc.batches().empty());
        assert(arc.batches().front().vertices.size() <= ring.batches().front().vertices.size());
    }
    // 极小圆在低缩放下仍至少输出 1 物理像素
    auto tiny = make_list(0.25f);
    graphics::append_crisp_disk(tiny, {10.0f, 10.0f}, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    assert(tiny.batches().front().vertices.size() == 4);
}

void test_smooth_line_caps_and_circle()
{
    auto list = make_list(1.5f);
    graphics::append_smooth_line(list, {10.0f, 10.0f}, {40.0f, 20.0f}, 1.5f,
                                 {1.0f, 1.0f, 1.0f, 0.8f}, graphics::LineCap::Round);
    assert(!list.batches().empty());
    const auto& batch = list.batches().front();
    assert(batch.vertices.size() == 4);
    assert(batch.vertices[0].kind == static_cast<uint32_t>(graphics::VertexKind::Capsule));
    assert(near(batch.vertices[0].extra.x, 0.75f, 1e-3f));
    assert(near(batch.vertices[0].half.x, std::sqrt(1000.0f) * 0.5f, 1e-3f));

    auto butt = make_list(1.0f);
    graphics::append_smooth_line(butt, {10.0f, 10.0f}, {30.0f, 10.0f}, 2.0f,
                                 {1.0f, 1.0f, 1.0f, 1.0f}, graphics::LineCap::Butt);
    assert(butt.batches().front().vertices[0].kind ==
           static_cast<uint32_t>(graphics::VertexKind::Rect));
    assert(near(butt.batches().front().vertices[0].half.x, 10.0f, 1e-3f));

    auto square = make_list(1.0f);
    graphics::append_smooth_line(square, {10.0f, 10.0f}, {30.0f, 10.0f}, 2.0f,
                                 {1.0f, 1.0f, 1.0f, 1.0f}, graphics::LineCap::Square);
    assert(near(square.batches().front().vertices[0].half.x, 11.0f, 1e-3f));

    auto circle = make_list(2.0f);
    graphics::append_smooth_circle(circle, {20.0f, 20.0f}, 8.0f,
                                   {1.0f, 1.0f, 1.0f, 0.5f});
    assert(circle.batches().front().vertices.size() == 4);
    assert(near(circle.batches().front().vertices[0].extra.x, 8.0f, 1e-3f));
    // 低缩放下 Smooth 线宽不低于最小物理宽度
    auto thin = make_list(0.25f);
    graphics::append_smooth_line(thin, {0.0f, 0.0f}, {10.0f, 0.0f}, 0.1f,
                                 {1.0f, 1.0f, 1.0f, 1.0f}, graphics::LineCap::Round, 0.75f);
    assert(near(thin.batches().front().vertices[0].extra.x * 0.25f, 0.375f, 1e-3f));
}

void test_smooth_polyline_caps_and_joins()
{
    const glm::vec2 pts[3] = {{10.0f, 40.0f}, {40.0f, 10.0f}, {70.0f, 40.0f}};
    auto miter = make_list(1.5f);
    graphics::append_smooth_polyline(miter, pts, 3, 4.0f, {1.0f, 1.0f, 1.0f, 0.9f},
                                     graphics::LineCap::Square, graphics::LineJoin::Miter);
    assert(!miter.batches().empty());
    bool has_triangle = false;
    for (const auto& v : miter.batches().front().vertices) {
        if (v.kind == static_cast<std::uint32_t>(graphics::VertexKind::Triangle))
            has_triangle = true;
    }
    assert(has_triangle);

    auto bevel = make_list(1.0f);
    graphics::append_smooth_polyline(bevel, pts, 3, 4.0f, {1.0f, 1.0f, 1.0f, 1.0f},
                                     graphics::LineCap::Butt, graphics::LineJoin::Bevel);
    has_triangle = false;
    for (const auto& v : bevel.batches().front().vertices) {
        if (v.kind == static_cast<std::uint32_t>(graphics::VertexKind::Triangle))
            has_triangle = true;
    }
    assert(has_triangle);

    auto round = make_list(2.0f);
    graphics::append_smooth_polyline(round, pts, 3, 4.0f, {1.0f, 1.0f, 1.0f, 1.0f},
                                     graphics::LineCap::Round, graphics::LineJoin::Round);
    assert(!round.batches().empty());
    for (const auto& v : round.batches().front().vertices) {
        assert(v.kind != static_cast<std::uint32_t>(graphics::VertexKind::Triangle));
    }

    auto one = make_list(1.0f);
    const glm::vec2 single[1] = {{15.0f, 15.0f}};
    graphics::append_smooth_polyline(one, single, 1, 4.0f, {1.0f, 1.0f, 1.0f, 1.0f},
                                     graphics::LineCap::Round, graphics::LineJoin::Round);
    assert(one.batches().front().vertices.size() == 4);
}

void test_smooth_ellipse_and_arc()
{
    auto ellipse = make_list(1.5f);
    graphics::append_smooth_ellipse(ellipse, {30.0f, 20.0f}, 12.0f, 7.0f,
                                   {1.0f, 1.0f, 1.0f, 0.7f});
    assert(ellipse.batches().size() == 1);
    const auto& eb = ellipse.batches().front();
    assert(eb.vertices.size() == 4);
    assert(eb.vertices[0].kind == static_cast<std::uint32_t>(graphics::VertexKind::Ellipse));
    assert(near(eb.vertices[0].half.x, 12.0f) && near(eb.vertices[0].half.y, 7.0f));
    assert(near(eb.vertices[0].extra.y, 0.0f));

    auto ring = make_list(0.25f);
    graphics::append_smooth_ellipse_ring(ring, {30.0f, 20.0f}, 12.0f, 7.0f, 0.5f,
                                         {1.0f, 1.0f, 1.0f, 1.0f});
    assert(near(ring.batches().front().vertices[0].extra.y, 3.0f, 1e-3f));

    auto arc = make_list(2.0f);
    graphics::append_smooth_arc(arc, {40.0f, 40.0f}, 20.0f, 2.0f, 0.5f, 2.5f,
                                {1.0f, 1.0f, 1.0f, 1.0f});
    assert(arc.batches().size() == 1);
    const auto& ab = arc.batches().front();
    assert(ab.vertices.size() == 4);
    assert(ab.vertices[0].kind == static_cast<std::uint32_t>(graphics::VertexKind::Arc));
    assert(near(ab.vertices[0].half.x, 20.0f) && near(ab.vertices[0].half.y, 2.0f));
    assert(near(ab.vertices[0].extra.x, 0.5f) && near(ab.vertices[0].extra.y, 2.5f));
    auto wrap = make_list(1.0f);
    graphics::append_smooth_arc(wrap, {0.0f, 0.0f}, 10.0f, 1.0f, 5.0f, 0.5f,
                                {1.0f, 1.0f, 1.0f, 1.0f});
    assert(wrap.batches().front().vertices[0].extra.y > 5.0f);
}

void test_stroke_alignment()
{
    for (const float s : {1.0f, 1.5f, 2.0f}) {
        const glm::vec4 rect{10.0f, 10.0f, 20.0f, 20.0f};
        auto inside = make_list(s);
        auto center = make_list(s);
        auto outside = make_list(s);
        graphics::PrimitivePolicy p;
        p.line_mode = graphics::LineWidthMode::Smooth;
        p.min_physical_px = 0.75f;
        p.stroke_align = graphics::StrokeAlign::Inside;
        graphics::append_styled_frame(inside, rect, 0.0f, 2.0f, {1, 1, 1, 1}, p);
        p.stroke_align = graphics::StrokeAlign::Center;
        graphics::append_styled_frame(center, rect, 0.0f, 2.0f, {1, 1, 1, 1}, p);
        p.stroke_align = graphics::StrokeAlign::Outside;
        graphics::append_styled_frame(outside, rect, 0.0f, 2.0f, {1, 1, 1, 1}, p);
        auto extent = [](const graphics::DrawList& list) {
            float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
            for (const auto& v : list.batches().front().vertices) {
                minx = std::min(minx, v.pos.x);
                miny = std::min(miny, v.pos.y);
                maxx = std::max(maxx, v.pos.x);
                maxy = std::max(maxy, v.pos.y);
            }
            return glm::vec4{minx, miny, maxx, maxy};
        };
        const glm::vec4 a = extent(inside);
        const glm::vec4 b = extent(center);
        const glm::vec4 c = extent(outside);
        assert(a.x >= rect.x - 1e-3f && a.z <= rect.x + rect.z + 1e-3f);
        assert(b.x < a.x && b.z > a.z);
        assert(c.x < b.x && c.z > b.z);
        assert(near((a.x - b.x) * s, 1.0f * s, 1e-3f));
        assert(near((b.x - c.x) * s, 1.0f * s, 1e-3f));
    }
}

void test_tiny_crisp_frame_degrades_to_fill()
{
    auto list = make_list(2.0f);
    graphics::append_crisp_frame(list, {10.0f, 10.0f, 1.0f, 1.0f}, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    assert(list.batches().size() == 1);
    assert(list.batches().front().vertices.size() == 4);
}

void test_smooth_ring_min_visible_width()
{
    const auto list = make_list(0.25f);
    graphics::DrawList target = make_list(0.25f);
    graphics::append_smooth_ring(target, {10.0f, 10.0f, 80.0f, 40.0f}, 12.0f, 1.0f,
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    assert(!target.batches().empty());
    const auto& batch = target.batches().front();
    assert(batch.vertices.size() == 4);
    const float thickness_logical = batch.vertices[0].extra.y;
    assert(near(thickness_logical * 0.25f, 0.75f, 1e-3f));
    // Smooth 不吸附 顶点保留浮点几何
    assert(near(batch.vertices[0].pos.x, 10.0f, 1e-3f));
}

void test_smooth_clip_padding()
{
    auto list = make_list(2.0f);
    const glm::vec4 rect{10.0f, 20.0f, 30.0f, 40.0f};
    graphics::push_smooth_clip(list, rect, 1.0f);
    const glm::vec4 clip = list.current_clip();
    assert(clip.x <= rect.x + 1e-3f);
    assert(clip.y <= rect.y + 1e-3f);
    assert(clip.x + clip.z >= rect.x + rect.z - 1e-3f);
    assert(clip.y + clip.w >= rect.y + rect.w - 1e-3f);
}

void test_rounded_clip_stack()
{
    auto list = make_list(2.0f);
    list.push_rounded_clip({10.0f, 20.0f, 100.0f, 80.0f}, 12.0f);
    graphics::append_pixel_rect(list, {0.0f, 0.0f, 200.0f, 200.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    assert(list.batches().size() == 1);
    const auto& b = list.batches().front();
    assert(b.clip_count == 1);
    assert(near(b.clip_rects[0].x, 10.0f) && near(b.clip_rects[0].y, 20.0f));
    assert(near(b.clip_radii[0], 12.0f));

    list.push_rounded_clip({40.0f, 30.0f, 40.0f, 40.0f}, 8.0f);
    graphics::append_pixel_rect(list, {0.0f, 0.0f, 200.0f, 200.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& b2 = list.batches().back();
    assert(b2.clip_count == 2);
    assert(near(b2.clip_rects[1].x, 40.0f));
    assert(near(b2.scissor.x, 40.0f) && near(b2.scissor.z, 40.0f));
    list.pop_clip();
    graphics::append_pixel_rect(list, {0.0f, 0.0f, 10.0f, 10.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    assert(list.batches().back().clip_count == 1);

    auto smooth = make_list(2.0f);
    graphics::push_smooth_rounded_clip(smooth, {20.0f, 30.0f, 100.0f, 50.0f}, 10.0f, 1.0f);
    graphics::append_pixel_rect(smooth, {0.0f, 0.0f, 200.0f, 200.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& sb = smooth.batches().front();
    assert(near(sb.clip_rects[0].x, 19.5f) && near(sb.clip_rects[0].z, 101.0f));
    assert(near(sb.clip_radii[0], 10.5f));

    auto crisp = make_list(1.5f);
    graphics::push_crisp_rounded_clip(crisp, {20.3f, 30.2f, 100.0f, 50.0f}, 10.0f);
    graphics::append_pixel_rect(crisp, {0.0f, 0.0f, 200.0f, 200.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& cb = crisp.batches().front();
    assert(near(cb.clip_rects[0].x * 1.5f - std::round(cb.clip_rects[0].x * 1.5f), 0.0f,
                1e-3f));
    assert(near(cb.clip_radii[0] * 1.5f, 15.0f, 1e-3f));
}

void test_texture_usage_and_image_primitive()
{
    assert(graphics::texture_filter_for(graphics::TextureUsage::PixelArt) ==
           graphics::TextureFilter::Nearest);
    assert(graphics::texture_filter_for(graphics::TextureUsage::Picture) ==
           graphics::TextureFilter::Linear);

    auto pixel = make_list(2.0f);
    graphics::ImagePrimitive img;
    img.texture = graphics::image_handle(0);
    img.rect = {10.3f, 20.7f, 30.2f, 20.1f};
    img.uv = {0.1f, 0.2f, 0.9f, 0.8f};
    img.tint = {1.0f, 0.5f, 0.25f, 0.5f};
    img.usage = graphics::TextureUsage::PixelArt;
    graphics::append_image(pixel, img);
    assert(pixel.batches().size() == 1);
    const auto& pb = pixel.batches().front();
    assert(pb.texture == graphics::image_handle(0));
    assert(pb.vertices.size() == 4);
    for (const auto& v : pb.vertices) {
        assert(near(v.pos.x * 2.0f - std::round(v.pos.x * 2.0f), 0.0f, 1e-3f));
        assert(near(v.pos.y * 2.0f - std::round(v.pos.y * 2.0f), 0.0f, 1e-3f));
        assert(near(v.color.r, 0.5f) && near(v.color.g, 0.25f) && near(v.color.a, 0.5f));
    }

    auto picture = make_list(2.0f);
    img.rect = {10.3f, 20.7f, 30.2f, 20.1f};
    img.usage = graphics::TextureUsage::Picture;
    graphics::append_image(picture, img);
    const auto& qb = picture.batches().front();
    assert(near(qb.vertices[0].pos.x, 10.3f) && near(qb.vertices[0].pos.y, 20.7f));
    assert(near(qb.vertices[2].pos.x, 40.5f) && near(qb.vertices[2].pos.y, 40.8f, 1e-3f));

    auto faded = make_list(2.0f);
    faded.push_opacity(0.5f);
    img.tint = {1.0f, 0.5f, 0.25f, 1.0f};
    graphics::append_image(faded, img);
    const auto& fv = faded.batches().front().vertices.front();
    assert(near(fv.color.r, 0.5f) && near(fv.color.g, 0.25f) && near(fv.color.a, 0.5f));

    auto invalid = make_list(1.0f);
    img.texture = graphics::kNoTexture;
    graphics::append_image(invalid, img);
    assert(invalid.batches().empty());
}

void test_shared_boundaries_and_corners()
{
    for (const float s : {0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(s);
        const int origin = static_cast<int>(std::lround(10.3f * s));
        const int cell = std::max(1, static_cast<int>(std::lround(16.0f * s)));
        const float x0 = static_cast<float>(origin) / s;
        const float size = static_cast<float>(cell) / s;
        const glm::vec4 a = graphics::snap_pixel_rect(list, {x0, 0.0f, size, size});
        const glm::vec4 b = graphics::snap_pixel_rect(list, {x0 + size, 0.0f, size, size});
        assert(near(a.x + a.z, b.x, 1e-3f));

        auto framed = make_list(s);
        const glm::vec4 outer{10.3f, 20.2f, 100.0f, 60.0f};
        graphics::append_crisp_frame(framed, outer, 1.0f, {1.0f, 1.0f, 1.0f, 0.5f});
        const auto& fv = framed.batches().front().vertices;
        assert(fv.size() == 16);
        std::vector<glm::vec4> strips;
        for (std::size_t i = 0; i < fv.size(); i += 4) {
            strips.push_back({fv[i].pos.x, fv[i].pos.y, fv[i + 2].pos.x - fv[i].pos.x,
                              fv[i + 2].pos.y - fv[i].pos.y});
        }
        assert(strips.size() == 4);
        const glm::vec4 top = strips[0];
        const glm::vec4 bottom = strips[1];
        const glm::vec4 left = strips[2];
        const glm::vec4 right = strips[3];
        assert(near(top.y + top.w, left.y, 1e-3f));
        assert(near(left.y + left.w, bottom.y, 1e-3f));
        assert(near(left.x, top.x, 1e-3f));
        assert(near(right.x + right.z, top.x + top.z, 1e-3f));
        assert(near(top.x, bottom.x, 1e-3f));
        assert(near(left.y, right.y, 1e-3f));

        // 圆角矩形角点：在圆弧外、中心内
        const glm::vec4 rr{10.0f, 10.0f, 40.0f, 20.0f};
        const float radius = 6.0f;
        assert(graphics::inside_rounded_rect({30.0f, 20.0f}, rr, radius));
        assert(!graphics::inside_rounded_rect({10.1f, 10.1f}, rr, radius));
        assert(graphics::inside_rounded_rect({10.0f + radius, 10.0f + radius}, rr, radius));
        assert(!graphics::inside_rounded_ring({30.0f, 20.0f}, rr, radius, 4.0f));
        assert(graphics::inside_rounded_ring({10.0f, 20.0f}, rr, radius, 4.0f));
        assert(graphics::inside_ellipse({30.0f, 20.0f}, {30.0f, 20.0f}, 10.0f, 5.0f));
        assert(!graphics::inside_ellipse({30.1f, 25.0f}, {30.0f, 20.0f}, 10.0f, 5.0f));
        assert(graphics::inside_triangle({20.0f, 20.0f}, {10.0f, 10.0f},
                                     {30.0f, 10.0f}, {20.0f, 30.0f}));
        assert(!graphics::inside_triangle({10.0f, 30.0f}, {10.0f, 10.0f},
                                      {30.0f, 10.0f}, {20.0f, 30.0f}));
    }
}

void test_crisp_rasterization_cells()
{
    std::vector<std::pair<int, int>> cells;
    graphics::rasterize_crisp_segment(cells, 2, 0, 0, 3, 0);
    assert(!cells.empty());
    int row_min = 9999;
    int row_max = -9999;
    int count_minus = 0;
    int count_zero = 0;
    for (const auto& [x, y] : cells) {
        (void)x;
        row_min = std::min(row_min, y);
        row_max = std::max(row_max, y);
        if (y == -1) ++count_minus;
        if (y == 0) ++count_zero;
    }
    assert(row_max - row_min == 1);
    assert(count_minus == count_zero && count_minus > 0);

    auto list = make_list(1.0f);
    std::vector<std::pair<int, int>> dup{{0, 0}, {0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 1}};
    graphics::emit_crisp_cells(list, dup, {1.0f, 1.0f, 1.0f, 0.5f});
    const auto& b = list.batches().front();
    // 去重后每行一条水平带 共 2 条
    assert(b.vertices.size() == 8);
    assert(near(b.vertices[0].pos.x, 0.0f) && near(b.vertices[2].pos.x, 2.0f));
    assert(near(b.vertices[2].pos.y - b.vertices[0].pos.y, 1.0f));
    assert(near(b.vertices[4].pos.y, 1.0f));

    auto disk = make_list(1.0f);
    graphics::append_crisp_disk(disk, {20.0f, 20.0f}, 5.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    const auto& db = disk.batches().front();
    assert(!db.vertices.empty() && db.vertices.size() % 4 == 0);
    int last_y = -100000;
    for (std::size_t i = 0; i < db.vertices.size(); i += 4) {
        const auto& v0 = db.vertices[i];
        const auto& v2 = db.vertices[i + 2];
        assert(near(v0.pos.y, db.vertices[i + 1].pos.y));
        assert(near(v2.pos.y, db.vertices[i + 3].pos.y));
        assert(near(v2.pos.y - v0.pos.y, 1.0f));
        assert(v2.pos.x > v0.pos.x);
        assert(static_cast<int>(std::lround(v0.pos.y)) > last_y);
        last_y = static_cast<int>(std::lround(v0.pos.y));
        assert(near(v0.pos.x * 1.0f - std::round(v0.pos.x), 0.0f, 1e-3f));
    }
}

void test_sdf_clamp_and_corner_math()
{
    const glm::vec2 half{10.0f, 5.0f};
    assert(near(graphics::sd_rounded_box_cpu({0.0f, 0.0f}, half, 0.0f), -5.0f, 1e-4f));
    assert(near(graphics::sd_rounded_box_cpu({10.0f, 0.0f}, half, 0.0f), 0.0f, 1e-4f));
    assert(near(graphics::sd_rounded_box_cpu({15.0f, 0.0f}, half, 0.0f), 5.0f, 1e-4f));
    // 圆角半径 2：角心 (8,3) 距离边界 -2 角区外为正
    assert(near(graphics::sd_rounded_box_cpu({8.0f, 3.0f}, half, 2.0f), -2.0f, 1e-4f));
    assert(graphics::sd_rounded_box_cpu({10.0f, 5.0f}, half, 2.0f) > 0.0f);

    auto rounded = make_list(2.0f);
    graphics::Primitive rr;
    rr.shape = graphics::PrimitiveShape::RoundedRect;
    rr.rect = {0.0f, 0.0f, 20.0f, 10.0f};
    rr.radius = 999.0f;
    rr.style.raster = graphics::RasterMode::Smooth;
    rr.style.fill = {1.0f, 1.0f, 1.0f, 1.0f};
    rr.style.stroke = {0, 0, 0, 0};
    rr.style.stroke_width = 0.0f;
    rr.style.snap_physical = false;
    graphics::draw_primitive(rounded, rr);
    const auto& rv = rounded.batches().front().vertices.front();
    assert(near(rv.half.x, 10.0f) && near(rv.half.y, 5.0f));
    assert(near(rv.extra.x, 5.0f));

    auto ring = make_list(2.0f);
    graphics::Primitive rp;
    rp.shape = graphics::PrimitiveShape::Ring;
    rp.center = {30.0f, 30.0f};
    rp.radius = 6.0f;
    rp.style.raster = graphics::RasterMode::Smooth;
    rp.style.fill = {0, 0, 0, 0};
    rp.style.stroke = {1.0f, 1.0f, 1.0f, 1.0f};
    rp.style.stroke_width = 999.0f;
    rp.style.snap_physical = false;
    graphics::draw_primitive(ring, rp);
    const auto& rv_ring = ring.batches().front().vertices.front();
    assert(near(rv_ring.extra.y, 6.0f));
}

void test_pixel_clip_matches_rect()
{
    auto list = make_list(1.5f);
    const glm::vec4 rect{10.3f, 20.7f, 33.2f, 21.9f};
    graphics::push_pixel_clip(list, rect);
    const glm::vec4 clip = list.current_clip();
    const glm::vec4 snapped = graphics::snap_pixel_rect(list, rect);
    assert(near(clip.x, snapped.x) && near(clip.y, snapped.y));
    assert(near(clip.z, snapped.z) && near(clip.w, snapped.w));
}
} // namespace

int main()
{
    test_crisp_line_quantization();
    test_policy_line_widths();
    test_scale_matrix_grid_and_frame();
    test_fixed_physical_line();
    test_snap_pixel_rect_size();
    test_crisp_frame_strips_do_not_overlap();
    test_crisp_line_horizontal_and_polyline();
    test_unified_primitive_dispatch();
    test_crisp_line_scaled_width();
    test_crisp_circle_and_arc();
    test_smooth_line_caps_and_circle();
    test_smooth_polyline_caps_and_joins();
    test_smooth_ellipse_and_arc();
    test_stroke_alignment();
    test_tiny_crisp_frame_degrades_to_fill();
    test_smooth_clip_padding();
    test_smooth_ring_min_visible_width();
    test_rounded_clip_stack();
    test_texture_usage_and_image_primitive();
    test_shared_boundaries_and_corners();
    test_crisp_rasterization_cells();
    test_sdf_clamp_and_corner_math();
    test_pixel_clip_matches_rect();
    std::printf("graphics primitive policy tests passed\n");
    return 0;
}
