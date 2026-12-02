// 物理像素网格对齐契约。
//
// 背景：UI 布局用浮点逻辑坐标（跨 DPI 结构一致），但如果把浮点直接交给光栅化，
// 上层矩形的边缘像素覆盖率就不足 1 —— 下层内容会从这一列「漏」出来
// （叠加面板上那条会随移动跳变的亮边）。
//
// 契约：
//   1. 图元与裁剪在提交时按 snap(v) = round(v * pixel_scale) / pixel_scale 对齐；
//   2. 相邻图元共享同一逻辑边界时得到同一个整数值 → 既不留缝也不重叠；
//   3. 不同 pixel_scale 下**逻辑布局不变**，只有对齐网格变化。

#include "graphics/shapes/box.hpp"
#include "graphics/drawable.hpp"
#include "graphics/text/font_atlas.hpp"
#include "graphics/shapes/line.hpp"
#include "graphics/shapes/rectangle.hpp"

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

std::vector<xel::graphics::Vertex> vertices_of(const DrawList& list)
{
    std::vector<xel::graphics::Vertex> out;
    for (const auto& batch : list.batches()) {
        const std::size_t before = out.size();
        out.insert(out.end(), batch.vertices.begin(), batch.vertices.end());
        // 把索引画到顶点上是多余的：这里只关心坐标，保持顺序即可。
        (void)before;
    }
    return out;
}

// 1) snap 的数学：四舍五入到 1/ps 的整数倍。
void test_snap_math()
{
    DrawList list = make_list(1.0f);
    assert(near(list.snap(10.2f), 10.0f));
    assert(near(list.snap(10.5f), 11.0f));
    assert(near(list.snap(10.8f), 11.0f));
    assert(near(list.snap(-3.2f), -3.0f));

    // 1.5 倍的网格是 0.6667：对齐后的值必须满足 v*1.5 是整数。
    DrawList half = make_list(1.5f);
    for (const float v : {0.0f, 10.2f, 10.5f, 33.7f, -7.4f}) {
        const float snapped = half.snap(v);
        const float physical = snapped * 1.5f;
        assert(std::fabs(physical - std::round(physical)) < 1e-3f);
    }

    // 2 倍：网格 0.5。
    DrawList twice = make_list(2.0f);
    assert(near(twice.snap(10.3f), 10.5f));
    assert(near(twice.snap(10.2f), 10.0f));
}

// 2) 关闭 snap 时完全保留浮点（亚像素模式）。
void test_snap_disabled()
{
    DrawList list = make_list(1.0f);
    list.set_snap(false);
    assert(near(list.snap(10.37f), 10.37f));
    const glm::vec4 rect = list.snap_rect({10.37f, 20.61f, 30.25f, 40.13f});
    assert(near(rect.x, 10.37f) && near(rect.y, 20.61f));
    assert(near(rect.z, 30.25f) && near(rect.w, 40.13f));
}

// 3) snap_rect 对齐四条边，且相邻矩形共享边界。
void test_adjacent_rects_share_edges()
{
    for (const float ps : {1.0f, 1.5f, 2.0f}) {
        DrawList list = make_list(ps);
        // 三段均分 1360：每段 453.333，边界在 453.333 / 906.667
        const float w = 1360.0f / 3.0f;
        const glm::vec4 a = list.snap_rect({0.0f, 0.0f, w, 100.0f});
        const glm::vec4 b = list.snap_rect({w, 0.0f, w, 100.0f});
        const glm::vec4 c = list.snap_rect({w * 2.0f, 0.0f, w, 100.0f});

        assert(near(a.x + a.z, b.x));           // 无缝隙、无重叠
        assert(near(b.x + b.z, c.x));
        assert(near(a.x, 0.0f));                // 左端贴容器
        assert(near(c.x + c.z, 1360.0f));       // 右端贴容器
    }
}

// 4) 提交的图元顶点必须落在网格上（不是原始浮点）。
void test_primitives_are_snapped()
{
    const glm::vec4 rect{10.37f, 20.61f, 100.49f, 40.13f};

    // 圆角矩形（解析 SDF）
    DrawList sdf = make_list(1.0f);
    xel::graphics::append_rounded_rect(sdf, rect, 6.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    for (const auto& v : vertices_of(sdf)) {
        assert(near(v.pos.x, std::round(v.pos.x)));
        assert(near(v.pos.y, std::round(v.pos.y)));
    }

    // 圆角环
    DrawList ring = make_list(1.0f);
    xel::graphics::append_rounded_ring(ring, rect, 6.0f, 2.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    for (const auto& v : vertices_of(ring)) {
        assert(near(v.pos.x, std::round(v.pos.x)));
        assert(near(v.pos.y, std::round(v.pos.y)));
    }

    // 纯色矩形
    DrawList plain = make_list(1.0f);
    xel::graphics::Rectangle{rect.x, rect.y, rect.z, rect.w, {1.0f, 1.0f, 1.0f, 1.0f}}
        .append_to(plain);
    for (const auto& v : vertices_of(plain)) {
        assert(near(v.pos.x, std::round(v.pos.x)));
        assert(near(v.pos.y, std::round(v.pos.y)));
    }

    // 线段端点
    DrawList line = make_list(1.0f);
    xel::graphics::Line{10.37f, 20.61f, 110.86f, 20.61f, 1.0f, {1.0f, 1.0f, 1.0f, 1.0f}}
        .append_to(line);
    // 端点被对齐到网格，线宽沿法线偏移 ±half_w —— 所以顶点 y = 基线 ± 0.5。
    const float base_y = line.snap(20.61f);
    for (const auto& v : vertices_of(line)) {
        assert(near(v.pos.y, base_y + 0.5f) || near(v.pos.y, base_y - 0.5f));
    }
}

// 5) 裁剪矩形与图元用同一套网格：scissor 不会比图形大，从而不会漏下层。
void test_clip_matches_primitives()
{
    DrawList list = make_list(1.0f);
    const glm::vec4 bounds{10.37f, 20.61f, 100.49f, 40.13f};
    list.push_clip(bounds);
    xel::graphics::append_rounded_rect(list, bounds, 4.0f, {1.0f, 1.0f, 1.0f, 1.0f});
    list.pop_clip();

    const glm::vec4 clip = list.batches().front().scissor;
    const glm::vec4 snapped = list.snap_rect(bounds);
    assert(near(clip.x, snapped.x) && near(clip.y, snapped.y));
    assert(near(clip.z, snapped.z) && near(clip.w, snapped.w));
    // 裁剪与图形完全重合 → 边缘不会出现「允许画但没画」的条带。
    // 注意：对齐的是四条边（x0=10, x1=snap(110.86)=111），而不是「位置取整 + 尺寸取整」。
    assert(near(clip.x, 10.0f));
    assert(near(clip.x + clip.z, 111.0f));
}

// 6) 文字基准点对齐（字形位图落在半像素会整行发糊）。
void test_text_origin_is_snapped()
{
    xel::graphics::FontAtlas atlas;
    // 无 atlas（invalid）时 append_text 直接返回，这里只测 snap 逻辑本身。
    DrawList list = make_list(1.0f);
    const glm::vec2 origin = list.snap({100.4f, 50.7f});
    assert(near(origin.x, 100.0f) && near(origin.y, 51.0f));

    DrawList half = make_list(1.5f);
    const glm::vec2 snapped = half.snap({100.4f, 50.7f});
    assert(std::fabs(snapped.x * 1.5f - std::round(snapped.x * 1.5f)) < 1e-3f);
    assert(std::fabs(snapped.y * 1.5f - std::round(snapped.y * 1.5f)) < 1e-3f);
    (void)atlas;
}

// 7) 不同 pixel_scale 下，同一个逻辑矩形的「对齐后边界」都是物理整数。
void test_consistency_across_scales()
{
    const glm::vec4 rect{22.0f, 417.2f, 1316.0f, 131.0f};
    for (const float ps : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
        DrawList list = make_list(ps);
        const glm::vec4 r = list.snap_rect(rect);
        const float edges[4] = {r.x, r.y, r.x + r.z, r.y + r.w};
        for (const float edge : edges) {
            const float physical = edge * ps;
            assert(std::fabs(physical - std::round(physical)) < 1e-2f);
        }
        // 逻辑布局不被改变：对齐误差不超过半个物理像素。
        assert(std::fabs(r.x - rect.x) <= 0.5f / ps + 1e-4f);
        assert(std::fabs((r.x + r.z) - (rect.x + rect.z)) <= 0.5f / ps + 1e-4f);
    }
}
} // namespace

int main()
{
    test_snap_math();
    test_snap_disabled();
    test_adjacent_rects_share_edges();
    test_primitives_are_snapped();
    test_clip_matches_primitives();
    test_text_origin_is_snapped();
    test_consistency_across_scales();
    std::cout << "pixel grid tests passed\n";
    return 0;
}
