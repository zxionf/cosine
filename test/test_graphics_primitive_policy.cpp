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
    test_tiny_crisp_frame_degrades_to_fill();
    test_smooth_clip_padding();
    test_smooth_ring_min_visible_width();
    test_pixel_clip_matches_rect();
    std::printf("graphics primitive policy tests passed\n");
    return 0;
}
