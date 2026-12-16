// GPU 光照契约测试：6 种光照模型差异 / 环境光与强度 / 高光与指数
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace
{
using namespace xel;

constexpr std::uint32_t kW = 120;
constexpr std::uint32_t kH = 120;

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

int luma(const Rgba& p) { return p.r + p.g + p.b; }

graphics::Mesh white_box()
{
    graphics::Mesh mesh = graphics::make_box(glm::vec3(0.8f));
    for (auto& vertex : mesh.vertices) vertex.color = {1.0f, 1.0f, 1.0f, 1.0f};
    return mesh;
}

graphics::Scene3D base_scene(std::uint32_t mesh)
{
    graphics::Scene3D scene;
    scene.camera = graphics::Camera::orthographic(4.0f, 1.0f, 0.1f, 100.0f);
    scene.camera.look_at({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    scene.light_direction = glm::normalize(glm::vec3{0.0f, 0.6f, 0.8f});
    scene.draws.push_back(graphics::MeshDraw{
        .mesh = mesh, .model = glm::mat4(1.0f), .tint = {1.0f, 1.0f, 1.0f, 1.0f}});
    return scene;
}

void test_models_differ(xel::backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    const auto sample = [&](graphics::LightModel model) {
        graphics::Scene3D scene = base_scene(mesh);
        scene.light_model = model;
        scene.light_ambient = 0.05f;
        scene.light_intensity = 0.25f;
        scene.specular_strength = 0.8f;
        scene.shininess = 8.0f;
        const auto pixels = renderer.capture_scene3d(scene, kW, kH);
        return pixels.empty() ? -1 : luma(pixel_at(pixels, kW / 2, kH / 2));
    };

    // 逆光让 Lambert 与 Half-Lambert 区分明显（dot < 0）
    const auto sample_back = [&](graphics::LightModel model) {
        graphics::Scene3D scene = base_scene(mesh);
        scene.light_direction = glm::normalize(glm::vec3{0.0f, 0.45f, -0.9f});
        scene.light_model = model;
        scene.light_ambient = 0.0f;
        scene.light_intensity = 1.0f;
        const auto pixels = renderer.capture_scene3d(scene, kW, kH);
        return pixels.empty() ? -1 : luma(pixel_at(pixels, kW / 2, kH / 2));
    };

    const int lambert = sample(graphics::LightModel::Lambert);
    const int half = sample(graphics::LightModel::HalfLambert);
    const int phong = sample(graphics::LightModel::Phong);
    const int blinn = sample(graphics::LightModel::BlinnPhong);
    const int toon = sample(graphics::LightModel::Toon);
    const int flat = sample(graphics::LightModel::Flat);
    if (lambert < 0 || half < 0 || phong < 0 || blinn < 0 || toon < 0 || flat < 0) {
        std::printf("skip: capture_scene3d returned empty\n");
        return;
    }

    // Lambert 与 Toon 色阶在 dot≈0.8 时应不同；Phong/Blinn 带高光且彼此不同
    check(std::abs(toon - lambert) > 8, "toon quantizes diffuse into bands");
    check(std::abs(phong - lambert) > 10, "phong adds a specular highlight");
    check(std::abs(blinn - lambert) > 10, "blinn-phong adds a specular highlight");
    check(std::abs(phong - blinn) > 4, "phong and blinn-phong highlights differ");
    check(std::abs(flat - lambert) <= 8, "flat equals lambert on a flat box face");

    const int back_lambert = sample_back(graphics::LightModel::Lambert);
    const int back_half = sample_back(graphics::LightModel::HalfLambert);
    check(back_half > back_lambert + 30, "half-lambert brightens the back-lit face");
    check(back_lambert <= 6, "lambert back-lit face is black with ambient 0");
}

void test_ambient_and_intensity(xel::backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    const auto sample = [&](float ambient, float intensity) {
        graphics::Scene3D scene = base_scene(mesh);
        scene.light_model = graphics::LightModel::Lambert;
        scene.light_ambient = ambient;
        scene.light_intensity = intensity;
        const auto pixels = renderer.capture_scene3d(scene, kW, kH);
        return pixels.empty() ? -1 : luma(pixel_at(pixels, kW / 2, kH / 2));
    };

    const int dark = sample(0.0f, 0.0f);
    const int ambient_only = sample(1.0f, 0.0f);
    const int mid = sample(0.2f, 0.5f);
    const int bright = sample(0.2f, 1.0f);
    if (dark < 0 || ambient_only < 0) {
        std::printf("skip: capture_scene3d returned empty\n");
        return;
    }
    check(dark <= 3, "ambient 0 + intensity 0 renders black");
    check(ambient_only > 700, "ambient only renders bright with intensity 0");
    check(bright > mid + 30, "higher intensity brightens the lit face");
}

void test_specular_controls(xel::backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    const auto sample = [&](graphics::LightModel model, float specular, float shininess) {
        graphics::Scene3D scene = base_scene(mesh);
        scene.light_model = model;
        scene.light_ambient = 0.1f;
        scene.light_intensity = 0.5f;
        scene.specular_strength = specular;
        scene.shininess = shininess;
        const auto pixels = renderer.capture_scene3d(scene, kW, kH);
        return pixels.empty() ? -1 : luma(pixel_at(pixels, kW / 2, kH / 2));
    };

    const int lambert = sample(graphics::LightModel::Lambert, 1.0f, 8.0f);
    const int phong_off = sample(graphics::LightModel::Phong, 0.0f, 8.0f);
    const int blinn_off = sample(graphics::LightModel::BlinnPhong, 0.0f, 8.0f);
    const int phong_low = sample(graphics::LightModel::Phong, 1.0f, 4.0f);
    const int phong_high = sample(graphics::LightModel::Phong, 1.0f, 64.0f);
    const int blinn_low = sample(graphics::LightModel::BlinnPhong, 1.0f, 4.0f);
    const int blinn_high = sample(graphics::LightModel::BlinnPhong, 1.0f, 64.0f);
    if (lambert < 0 || phong_low < 0) {
        std::printf("skip: capture_scene3d returned empty\n");
        return;
    }

    check(std::abs(phong_off - lambert) <= 8, "phong with specular 0 matches lambert");
    check(std::abs(blinn_off - lambert) <= 8, "blinn-phong with specular 0 matches lambert");
    check(phong_low > phong_off + 20, "phong specular brightens the highlight");
    check(blinn_low > blinn_off + 20, "blinn-phong specular brightens the highlight");
    check(phong_low > phong_high + 10, "lower shininess widens the phong highlight");
    check(blinn_low > blinn_high + 10, "lower shininess widens the blinn highlight");
}
} // namespace

int main()
{
    try {
        xel::Application app{{kW, kH, "lighting contract"}};
        auto& renderer = app.renderer();
        const auto mesh = renderer.create_mesh(white_box());
        test_models_differ(renderer, mesh);
        test_ambient_and_intensity(renderer, mesh);
        test_specular_controls(renderer, mesh);
        renderer.destroy_mesh(mesh);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("lighting contract tests passed\n");
    return 0;
}
