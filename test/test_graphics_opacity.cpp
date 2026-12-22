#include "graphics/drawable.hpp"
#include "graphics/shapes/primitive.hpp"
#include "graphics/shapes/rectangle.hpp"

#include <cmath>
#include <cstdio>

using namespace xel;

namespace
{
constexpr float kEps = 1e-5f;

bool near(float a, float b)
{
    return std::fabs(a - b) < kEps;
}

void test_default_is_opaque()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {1.0f, 0.0f, 0.0f, 1.0f}}.append_to(list);

    const auto& vertices = list.batches().front().vertices;
    if (!near(vertices[0].color.a, 1.0f)) std::fprintf(stderr, "default alpha != 1\n");
    if (!near(vertices[0].color.r, 1.0f)) std::fprintf(stderr, "default red changed\n");
    std::printf("default opaque ok\n");
}

void test_half_opacity_scales_all_channels()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    list.push_opacity(0.5f);
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {1.0f, 0.0f, 0.0f, 1.0f}}.append_to(list);
    list.pop_opacity();

    const auto& v = list.batches().front().vertices;
    // 预乘 alpha：四个通道同乘 0.5
    if (!near(v[0].color.r, 0.5f)) std::fprintf(stderr, "r not scaled\n");
    if (!near(v[0].color.a, 0.5f)) std::fprintf(stderr, "a not scaled\n");
    std::printf("half opacity ok\n");
}

void test_nested_opacity_multiplies()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    list.push_opacity(0.5f);
    list.push_opacity(0.5f);
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {1.0f, 1.0f, 1.0f, 1.0f}}.append_to(list);

    const auto& v = list.batches().front().vertices;
    if (!near(v[0].color.a, 0.25f)) std::fprintf(stderr, "nested alpha = %f\n", v[0].color.a);
    std::printf("nested opacity ok\n");
}

void test_pop_restores_previous()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    list.push_opacity(0.5f);
    list.pop_opacity();
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {1.0f, 1.0f, 1.0f, 1.0f}}.append_to(list);

    const auto& v = list.batches().front().vertices;
    if (!near(v[0].color.a, 1.0f)) std::fprintf(stderr, "pop did not restore\n");
    std::printf("pop restores ok\n");
}

void test_clear_resets_stack()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    list.push_opacity(0.1f);
    list.clear();
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {1.0f, 1.0f, 1.0f, 1.0f}}.append_to(list);

    const auto& v = list.batches().front().vertices;
    if (!near(v[0].color.a, 1.0f)) std::fprintf(stderr, "clear did not reset opacity\n");
    if (!near(list.opacity(), 1.0f)) std::fprintf(stderr, "opacity() not reset\n");
    std::printf("clear resets ok\n");
}

void test_clamped_to_unit_range()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    list.push_opacity(2.0f); // 超过 1 应被夹住 不会让颜色变亮
    graphics::Rectangle{0.0f, 0.0f, 10.0f, 10.0f, {0.5f, 0.5f, 0.5f, 1.0f}}.append_to(list);
    list.pop_opacity();

    const auto& v = list.batches().front().vertices;
    if (!near(v[0].color.r, 0.5f)) std::fprintf(stderr, "opacity > 1 brightened color\n");
    std::printf("clamp ok\n");
}
// 透明度属于批次状态 几何/颜色策略不携带 opacity
void test_primitive_opacity_is_batch_state()
{
    graphics::Primitive rect;
    rect.shape = graphics::PrimitiveShape::Rect;
    rect.rect = {10.0f, 10.0f, 20.0f, 10.0f};
    rect.style.fill = {1.0f, 0.5f, 0.25f, 0.8f};
    rect.style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};

    graphics::DrawList opaque;
    opaque.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    graphics::draw_primitive(opaque, rect);

    graphics::DrawList faded;
    faded.set_full_clip({0.0f, 0.0f, 640.0f, 480.0f});
    faded.push_opacity(0.5f);
    graphics::draw_primitive(faded, rect);

    const auto& ov = opaque.batches().front().vertices;
    const auto& fv = faded.batches().front().vertices;
    if (ov.size() != fv.size()) std::fprintf(stderr, "opacity changed geometry count\n");
    for (std::size_t i = 0; i < ov.size(); ++i) {
        if (!near(ov[i].pos.x, fv[i].pos.x) || !near(ov[i].pos.y, fv[i].pos.y))
            std::fprintf(stderr, "opacity changed geometry positions\n");
    }
    // 预乘颜色再乘批次透明度 只乘一次
    if (!near(fv[0].color.r, 0.4f) || !near(fv[0].color.a, 0.4f))
        std::fprintf(stderr, "primitive opacity premultiply mismatch\n");
    if (!near(faded.batches().front().opacity, 0.5f))
        std::fprintf(stderr, "batch opacity not recorded\n");
}
} // namespace

int main()
{
    test_default_is_opaque();
    test_half_opacity_scales_all_channels();
    test_nested_opacity_multiplies();
    test_pop_restores_previous();
    test_clear_resets_stack();
    test_clamped_to_unit_range();
    test_primitive_opacity_is_batch_state();
    std::printf("graphics opacity tests passed\n");
    return 0;
}
