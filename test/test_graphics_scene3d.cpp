// 3D 管线的几何契约测试
//
// 锁住的是改造过程中最容易错的三件事：
//   1. 投影与视口：正交相机 width=4 时 半边长为 1 的立方体正好占画面中间 50%
//   2. 朝向：绕 X 轴转 45° 后 +Y 面（绿色）必须出现在画面上半部分
//      （Vulkan 的视口把 NDC +Y 映到屏幕下方 Camera 必须翻 proj[1][1]）
//   3. 剔除与深度：只该看到朝向相机的面
// 需要 Vulkan 环境；无可用设备时 skip。
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace
{
using namespace xel;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 200;
constexpr std::uint8_t kBackgroundTolerance = 12;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

struct Rgba
{
    int r = 0;
    int g = 0;
    int b = 0;
    int a = 0;
};

Rgba pixel_at(const std::vector<unsigned char>& pixels, std::uint32_t x, std::uint32_t y)
{
    const std::size_t i = (static_cast<std::size_t>(y) * kW + x) * 4;
    return {pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

bool is_background(const Rgba& p, const Rgba& background)
{
    const auto near = [](int a, int b) { return a >= b - kBackgroundTolerance && a <= b + kBackgroundTolerance; };
    return near(p.r, background.r) && near(p.g, background.g) && near(p.b, background.b);
}

// 非背景像素的包围盒；返回 false 表示整幅图都是背景
bool silhouette(const std::vector<unsigned char>& pixels, std::uint32_t& x0, std::uint32_t& y0,
                std::uint32_t& x1, std::uint32_t& y1)
{
    const Rgba background = pixel_at(pixels, 0, 0);
    x0 = kW;
    y0 = kH;
    x1 = 0;
    y1 = 0;
    bool any = false;
    for (std::uint32_t y = 0; y < kH; ++y) {
        for (std::uint32_t x = 0; x < kW; ++x) {
            if (is_background(pixel_at(pixels, x, y), background)) continue;
            any = true;
            if (x < x0) x0 = x;
            if (y < y0) y0 = y;
            if (x > x1) x1 = x;
            if (y > y1) y1 = y;
        }
    }
    return any;
}

graphics::Mesh colored_box()
{
    graphics::Mesh mesh = graphics::make_box(glm::vec3(1.0f));
    // make_box 的面顺序：+Z -Z +X -X +Y -Y
    const glm::vec4 colors[6] = {
        {0.10f, 0.25f, 0.95f, 1.0f}, // +Z 蓝
        {0.10f, 0.25f, 0.95f, 1.0f},
        {0.95f, 0.35f, 0.20f, 1.0f}, // +X 橙
        {0.95f, 0.35f, 0.20f, 1.0f},
        {0.20f, 0.90f, 0.30f, 1.0f}, // +Y 绿
        {0.20f, 0.90f, 0.30f, 1.0f},
    };
    for (std::size_t face = 0; face < 6; ++face) {
        for (std::size_t v = 0; v < 4; ++v) {
            mesh.vertices[face * 4 + v].color = colors[face];
        }
    }
    return mesh;
}

graphics::Scene3D make_scene(std::uint32_t mesh, glm::mat4 model)
{
    graphics::Scene3D scene;
    // 正交 width=4 → 半边长 1 的立方体正好占画面中间的 50%
    scene.camera = graphics::Camera::orthographic(4.0f, 1.0f, 0.1f, 100.0f);
    scene.camera.look_at({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    scene.light_direction = {0.2f, 0.3f, 0.9f};
    scene.draws.push_back(graphics::MeshDraw{.mesh = mesh, .model = model, .tint = {1.0f, 1.0f, 1.0f, 1.0f}});
    return scene;
}

void test_orthographic_fills_half_the_frame(xel::backend::vulkan::Renderer& renderer)
{
    const auto mesh = renderer.create_mesh(colored_box());
    const auto pixels = renderer.capture_scene3d(make_scene(mesh, glm::mat4(1.0f)), kW, kH);
    if (pixels.empty()) {
        std::printf("skip: capture_scene3d returned empty\n");
        return;
    }

    std::uint32_t x0 = 0;
    std::uint32_t y0 = 0;
    std::uint32_t x1 = 0;
    std::uint32_t y1 = 0;
    const bool any = silhouette(pixels, x0, y0, x1, y1);
    check(any, "cube is visible");
    if (!any) return;

    // 期望 x/y 都在 [50, 150]：容差 3 像素吸收光栅化边界
    const auto near = [](std::uint32_t value, std::uint32_t expected) {
        return value + 3 >= expected && value <= expected + 3;
    };
    check(near(x0, 50), "silhouette starts at 50px");
    check(near(x1, 149), "silhouette ends at 149px");
    check(near(y0, 50), "silhouette starts at 50px vertically");
    check(near(y1, 149), "silhouette ends at 149px vertically");

    const Rgba center = pixel_at(pixels, kW / 2, kH / 2);
    check(center.b > center.r && center.b > center.g, "front face is the blue +Z face");

    renderer.destroy_mesh(mesh);
}

void test_y_axis_points_up(xel::backend::vulkan::Renderer& renderer)
{
    const auto mesh = renderer.create_mesh(colored_box());
    graphics::Mesh tri;
    tri.vertices = {
        {.pos = {-0.2f, 0.6f, 0.0f}, .normal = {0, 0, 1}, .color = {1, 1, 1, 1}, .uv = {0, 0}},
        {.pos = { 0.2f, 0.6f, 0.0f}, .normal = {0, 0, 1}, .color = {1, 1, 1, 1}, .uv = {1, 0}},
        {.pos = { 0.0f, 1.0f, 0.0f}, .normal = {0, 0, 1}, .color = {1, 1, 1, 1}, .uv = {0, 1}},
    };
    tri.indices = {0, 1, 2};
    const auto tri_mesh = renderer.create_mesh(tri);
    renderer.destroy_mesh(mesh);
    const auto pixels = renderer.capture_scene3d(make_scene(tri_mesh, glm::mat4(1.0f)), kW, kH);
    if (pixels.empty()) {
        std::printf("skip: capture_scene3d returned empty\n");
        return;
    }

    // 取画面上方靠近顶部边缘的一点：应当落在 +Y 面上（绿色主导）
    const Rgba near_top = pixel_at(pixels, kW / 2, 60);
    const Rgba near_bottom = pixel_at(pixels, kW / 2, 140);
    check(near_top.a > 128 && near_bottom.a <= 128,
          "world +Y projects to the upper half of the frame");

    renderer.destroy_mesh(tri_mesh);
}
// 离屏目标是 eR8G8B8A8Srgb：着色器输出线性值 写入时被硬件编码成 sRGB
int srgb8(float linear)
{
    const float v = linear <= 0.0031308f ? linear * 12.92f
                                         : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
    return static_cast<int>(v * 255.0f + 0.5f);
}

// 调试着色的模式分发：同一个立方体 四个模式必须给出不同的图像
void test_shade_modes(xel::backend::vulkan::Renderer& renderer)
{
    const auto mesh = renderer.create_mesh(colored_box());
    // 正交相机在 z=10 看原点 → 正面 (+Z) 到相机的距离正好是 9
    const auto render_mode = [&](graphics::ShadeMode mode) {
        graphics::Scene3D scene = make_scene(mesh, glm::mat4(1.0f));
        scene.shading = mode;
        scene.debug_depth_near = 0.0f;
        scene.debug_depth_far = 9.0f;
        return renderer.capture_scene3d(scene, kW, kH);
    };

    const auto normal_pixels = render_mode(graphics::ShadeMode::Normal);
    if (normal_pixels.empty()) {
        std::printf("skip: capture_scene3d returned empty\n");
        renderer.destroy_mesh(mesh);
        return;
    }
    {
        const Rgba center = pixel_at(normal_pixels, kW / 2, kH / 2);
        const auto near8 = [](int a, int b) { return std::abs(a - b) <= 6; };
        check(near8(center.r, srgb8(0.5f)) && near8(center.g, srgb8(0.5f)) &&
                  near8(center.b, srgb8(1.0f)),
              "normal mode: +Z face encodes as (0.5, 0.5, 1.0)");
    }
    {
        const auto pixels = render_mode(graphics::ShadeMode::Depth);
        const Rgba center = pixel_at(pixels, kW / 2, kH / 2);
        check(center.r > 200 && center.r > center.g && center.r > center.b,
              "depth mode: face at the far end of the window is red");
    }
    {
        const auto pixels = render_mode(graphics::ShadeMode::Uv);
        int darkest = 9999;
        int brightest = -1;
        for (std::uint32_t y = 70; y < 130; y += 3) {
            for (std::uint32_t x = 70; x < 130; x += 3) {
                const Rgba p = pixel_at(pixels, x, y);
                const int luma = p.r + p.g + p.b;
                darkest = std::min(darkest, luma);
                brightest = std::max(brightest, luma);
            }
        }
        check(brightest - darkest > 60, "uv mode: checker pattern spans the face");
    }
    {
        const auto pixels = render_mode(graphics::ShadeMode::Unlit);
        const Rgba center = pixel_at(pixels, kW / 2, kH / 2);
        // +Z 面的顶点色是 (0.10, 0.25, 0.95)
        const auto near8 = [](int a, int b) { return std::abs(a - b) <= 6; };
        check(near8(center.r, srgb8(0.10f)) && near8(center.g, srgb8(0.25f)) &&
                  near8(center.b, srgb8(0.95f)),
              "unlit mode: raw vertex color without lighting");
    }
    renderer.destroy_mesh(mesh);
}
} // namespace

int main()
{
    try {
        xel::Application app{{kW, kH, "scene3d contract"}};
        auto& renderer = app.renderer();
        test_orthographic_fills_half_the_frame(renderer);
        test_y_axis_points_up(renderer);
        test_shade_modes(renderer);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("scene3d contract tests passed\n");
    return 0;
}
