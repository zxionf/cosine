// 新物理像素对齐契约（替代旧 snap_rect 契约）
//
// 契约：
//   1. 位置与尺寸分别吸附到整数物理像素（snap_pixel_rect）
//   2. 已对齐到物理网格的相邻矩形共享边界
//   3. ShapeStyle::snap_physical=false 保留浮点几何
//   4. 裁剪与图元使用同一物理吸附

#include "graphics/drawable.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace
{
using xel::graphics::DrawList;

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

DrawList make_list(float pixel_scale = 1.0f)
{
    DrawList list;
    list.set_full_clip({0.0f, 0.0f, 1000.0f, 1000.0f});
    list.set_pixel_scale(pixel_scale);
    return list;
}

bool physical_int(float value, float scale)
{
    const float px = value * scale;
    return std::fabs(px - std::round(px)) < 1e-2f;
}

// 1) 位置与尺寸分别吸附
void test_snap_pixel_rect_math()
{
    for (const float scale : {1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(scale);
        const glm::vec4 raw{10.37f, 20.61f, 30.25f, 40.13f};
        const glm::vec4 snapped = xel::graphics::snap_pixel_rect(list, raw);
        assert(physical_int(snapped.x, scale));
        assert(physical_int(snapped.y, scale));
        assert(physical_int(snapped.z, scale));
        assert(physical_int(snapped.w, scale));
        assert(std::fabs(snapped.x - raw.x) <= 0.5f / scale + 1e-4f);
        assert(std::fabs((snapped.x + snapped.z) - (raw.x + raw.z)) <= 1.0f / scale + 1e-4f);
        // 极小尺寸至少 1 物理像素
        const glm::vec4 tiny = xel::graphics::snap_pixel_rect(list, {0.2f, 0.2f, 0.0f, 0.0f});
        assert(near(tiny.z * scale, 1.0f, 1e-3f));
        assert(near(tiny.w * scale, 1.0f, 1e-3f));
    }
}

// 2) 已落在物理网格上的相邻单元格共享边界
void test_adjacent_cells_share_edges()
{
    for (const float scale : {0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        const auto list = make_list(scale);
        const int cell = std::max(1, static_cast<int>(std::lround(16.0f * scale)));
        const float x0 = static_cast<float>(cell) / scale;
        const float size = static_cast<float>(cell) / scale;
        const glm::vec4 a = xel::graphics::snap_pixel_rect(list, {x0, 0.0f, size, size});
        const glm::vec4 b = xel::graphics::snap_pixel_rect(list, {x0 + size, 0.0f, size, size});
        assert(near(a.x + a.z, b.x, 1e-3f));
    }
}

// 3) 公共图元提交后的坐标在物理网格上
void test_draw_primitives_are_snapped()
{
    for (const float scale : {0.5f, 1.0f, 1.5f, 2.0f, 4.0f}) {
        auto list = make_list(scale);
        xel::graphics::draw_rect(list, {10.37f, 20.61f, 30.25f, 40.13f},
                                 {1.0f, 1.0f, 1.0f, 1.0f});
        assert(!list.batches().empty());
        for (const auto& vertex : list.batches().front().vertices) {
            assert(physical_int(vertex.pos.x, scale));
            assert(physical_int(vertex.pos.y, scale));
        }

        auto rounded = make_list(scale);
        xel::graphics::ShapeStyle style = xel::graphics::smooth_style();
        style.snap_physical = true;
        style.fill = {1.0f, 1.0f, 1.0f, 1.0f};
        style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
        style.stroke_width = 0.0f;
        xel::graphics::draw_rounded_rect(rounded, {10.0f, 20.0f, 30.0f, 40.0f}, 6.0f, style);
        assert(rounded.batches().size() == 1);
        assert(rounded.batches().front().vertices[0].kind ==
               static_cast<std::uint32_t>(xel::graphics::VertexKind::Rect));

        auto frame = make_list(scale);
        xel::graphics::ShapeStyle frame_style = xel::graphics::pixel_style();
        frame_style.stroke = {1.0f, 1.0f, 1.0f, 0.5f};
        frame_style.stroke_width = 1.0f;
        xel::graphics::draw_frame(frame, {10.0f, 20.0f, 30.0f, 40.0f}, 0.0f, frame_style);
        assert(!frame.batches().empty());
        for (const auto& vertex : frame.batches().front().vertices) {
            assert(physical_int(vertex.pos.x, scale));
            assert(physical_int(vertex.pos.y, scale));
            assert(near(vertex.color.a, 0.5f, 1e-3f));
        }

        auto line = make_list(scale);
        xel::graphics::draw_line(line, {10.0f, 20.0f}, {50.0f, 40.0f},
                                 {1.0f, 1.0f, 1.0f, 1.0f}, 1.0f);
        assert(!line.batches().empty());
        for (const auto& vertex : line.batches().front().vertices) {
            assert(physical_int(vertex.pos.x, scale));
            assert(physical_int(vertex.pos.y, scale));
        }
    }
}

// 4) snap_physical=false 保留浮点几何
void test_snap_disabled_keeps_float()
{
    auto list = make_list(2.0f);
    xel::graphics::ShapeStyle style = xel::graphics::smooth_style();
    style.snap_physical = false;
    style.fill = {1.0f, 1.0f, 1.0f, 1.0f};
    style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke_width = 0.0f;
    xel::graphics::draw_rounded_rect(list, {10.37f, 20.61f, 30.25f, 40.13f}, 4.0f, style);
    const auto& batch = list.batches().front();
    const float center_x = 10.37f + 30.25f * 0.5f;
    const float center_y = 20.61f + 40.13f * 0.5f;
    float min_x = 1.0e9f;
    float min_y = 1.0e9f;
    for (const auto& v : batch.vertices) {
        min_x = std::min(min_x, v.pos.x);
        min_y = std::min(min_y, v.pos.y);
    }
    assert(near(min_x, center_x - 30.25f * 0.5f, 1e-3f));
    assert(near(min_y, center_y - 40.13f * 0.5f, 1e-3f));
}

// 5) 裁剪与图元使用同一物理吸附
void test_clip_matches_primitives()
{
    auto list = make_list(1.5f);
    const glm::vec4 raw{10.37f, 20.61f, 100.49f, 40.13f};
    xel::graphics::push_pixel_clip(list, raw);
    const glm::vec4 clip = list.current_clip();
    const glm::vec4 snapped = xel::graphics::snap_pixel_rect(list, raw);
    assert(near(clip.x, snapped.x) && near(clip.y, snapped.y));
    assert(near(clip.z, snapped.z) && near(clip.w, snapped.w));

    // Smooth 裁剪外扩至少 1px 余量 避免切掉 AA 边缘
    auto smooth = make_list(2.0f);
    xel::graphics::push_smooth_clip(smooth, raw, 1.0f);
    const glm::vec4 expanded = smooth.current_clip();
    assert(expanded.x <= raw.x + 1e-3f);
    assert(expanded.y <= raw.y + 1e-3f);
    assert(expanded.x + expanded.z >= raw.x + raw.z - 1e-3f);
}

// 6) 文字原点按显式策略对齐物理像素
void test_text_origin_snap_modes()
{
    DrawList list = make_list(1.5f);
    xel::graphics::FontAtlas atlas;
    (void)atlas;
    const glm::vec2 snapped = list.snap({100.4f, 50.7f});
    assert(physical_int(snapped.x, 1.5f));
    assert(physical_int(snapped.y, 1.5f));

    DrawList raw = make_list(1.5f);
    raw.set_snap(false);
    const glm::vec2 free_pos = raw.snap({100.4f, 50.7f});
    assert(near(free_pos.x, 100.4f));
    assert(near(free_pos.y, 50.7f));
}

// 7) 不同 pixel_scale 下逻辑布局误差不超过半个物理像素
void test_consistency_across_scales()
{
    const glm::vec4 rect{22.0f, 417.2f, 1316.0f, 131.0f};
    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
        const auto list = make_list(scale);
        const glm::vec4 r = xel::graphics::snap_pixel_rect(list, rect);
        assert(physical_int(r.x, scale));
        assert(physical_int(r.y, scale));
        assert(physical_int(r.z, scale));
        assert(physical_int(r.w, scale));
        assert(std::fabs(r.x - rect.x) <= 0.5f / scale + 1e-4f);
        assert(std::fabs(r.y - rect.y) <= 0.5f / scale + 1e-4f);
    }
}
} // namespace

int main()
{
    test_snap_pixel_rect_math();
    test_adjacent_cells_share_edges();
    test_draw_primitives_are_snapped();
    test_snap_disabled_keeps_float();
    test_clip_matches_primitives();
    test_text_origin_snap_modes();
    test_consistency_across_scales();
    std::cout << "pixel grid tests passed\n";
    return 0;
}
