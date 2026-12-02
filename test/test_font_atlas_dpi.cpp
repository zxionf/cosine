#include "graphics/text/font_atlas.hpp"

#include <cassert>
#include <cstdio>
#include <vector>

namespace
{
using xel::graphics::FontAtlas;

// pixel_ratio 让字形按「逻辑字号 × 比例」栅格化，绘制尺寸仍是逻辑字号。
void test_pixel_ratio_scales_glyph_request()
{
    FontAtlas atlas;
    FontAtlas::Metrics metrics;
    atlas.begin_generated(256, metrics, false);
    assert(atlas.pixel_ratio() == 1.0f);

    int requested = 0;
    atlas.set_glyph_loader([&requested](FontAtlas& target, char32_t codepoint, int pixel_size) {
        requested = pixel_size;
        std::vector<unsigned char> bitmap(2 * 2, 255);
        return target.add_glyph(codepoint, bitmap.data(), 2, 2, 2, 0.5f, 0.0f, 0.5f,
                                static_cast<float>(pixel_size));
    });

    // 比例 1：请求逻辑字号本身。
    atlas.measure("A", 10.0f);
    assert(requested == 10);

    // 比例 2：请求 20 号物理字形。
    atlas.set_pixel_ratio(2.0f);
    atlas.measure("B", 10.0f);
    assert(requested == 20);

    // 比例 1.5：10 * 1.5 = 15。
    atlas.set_pixel_ratio(1.5f);
    atlas.measure("C", 10.0f);
    assert(requested == 15);
}

void test_pixel_ratio_guard()
{
    FontAtlas atlas;
    atlas.set_pixel_ratio(0.0f);   // 非法值回落 1.0
    assert(atlas.pixel_ratio() == 1.0f);

    atlas.set_pixel_ratio(-2.0f);
    assert(atlas.pixel_ratio() == 1.0f);

    atlas.set_pixel_ratio(2.0f);
    assert(atlas.pixel_ratio() == 2.0f);

    // 量化仍遵守 [4, 256]。
    assert(atlas.glyph_pixel_size(1.0f) == 4);
    assert(atlas.glyph_pixel_size(200.0f) == 256);
}

// 非整数比例下，物理字号量化到最近整数，且与绘制尺寸无关。
void test_glyph_pixel_size_quantizes()
{
    FontAtlas atlas;
    atlas.set_pixel_ratio(1.25f);
    // 13 * 1.25 = 16.25 → 16
    assert(atlas.glyph_pixel_size(13.0f) == 16);
    // 14 * 1.25 = 17.5 → 18
    assert(atlas.glyph_pixel_size(14.0f) == 18);
}
// 关掉动态字号：所有字号都查基准字形，不再新增字形（图集大小与缩放无关）。
void test_dynamic_sizes_off_reuses_base_glyph()
{
    FontAtlas atlas;
    FontAtlas::Metrics metrics;
    atlas.begin_generated(256, metrics, false, 16);

    int requested = 0;
    int added = 0;
    atlas.set_glyph_loader([&](FontAtlas& target, char32_t codepoint, int pixel_size) {
        requested = pixel_size;
        ++added;
        std::vector<unsigned char> bitmap(2 * 2, 255);
        return target.add_glyph(codepoint, bitmap.data(), 2, 2, 2, 0.5f, 0.0f, 0.5f,
                                static_cast<float>(pixel_size));
    });

    // 开（默认）：按字号请求。
    assert(atlas.dynamic_sizes());
    atlas.measure("A", 10.0f);
    assert(requested == 10);
    atlas.measure("B", 64.0f);
    assert(requested == 64);

    // 先用基准字号预热一份字形，再关掉动态字号对比。
    atlas.measure("ABCDE", 16.0f);
    const int added_before = added;

    // 关：一律请求基准字号，且预热过的字不会再新增。
    atlas.set_dynamic_sizes(false);
    assert(atlas.glyph_pixel_size(64.0f) == atlas.base_pixel_size());
    atlas.measure("ABCDE", 64.0f);
    assert(requested == atlas.base_pixel_size());
    assert(added == added_before);

    // 换个字号再测，依然零新增（字号不再是图集键）。
    atlas.measure("ABCDE", 120.0f);
    assert(added == added_before);

    // 重新打开后回到按字号请求。
    atlas.set_dynamic_sizes(true);
    atlas.measure("F", 40.0f);
    assert(requested == 40);
}
} // namespace

int main()
{
    test_pixel_ratio_scales_glyph_request();
    test_pixel_ratio_guard();
    test_glyph_pixel_size_quantizes();
    test_dynamic_sizes_off_reuses_base_glyph();
    std::printf("test_font_atlas_dpi: all passed\n");
    return 0;
}
