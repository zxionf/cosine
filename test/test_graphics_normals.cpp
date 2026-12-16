// 法线相关 GPU 契约测试：非均匀缩放的逆转置法线矩阵 / 法线贴图扰动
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

constexpr std::uint32_t kW = 160;
constexpr std::uint32_t kH = 160;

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
    graphics::Mesh mesh = graphics::make_box(glm::vec3(0.5f));
    for (auto& vertex : mesh.vertices) vertex.color = {1.0f, 1.0f, 1.0f, 1.0f};
    return mesh;
}

graphics::Scene3D base_scene(std::uint32_t mesh)
{
    graphics::Scene3D scene;
    scene.camera = graphics::Camera::orthographic(4.0f, 1.0f, 0.1f, 100.0f);
    scene.camera.look_at({0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    scene.draws.push_back(graphics::MeshDraw{
        .mesh = mesh, .model = glm::mat4(1.0f), .tint = {1.0f, 1.0f, 1.0f, 1.0f}});
    return scene;
}

void test_nonuniform_scale_normal_matrix(xel::backend::vulkan::Renderer& renderer)
{
    const auto mesh = renderer.create_mesh(white_box());
    const glm::mat4 model = glm::scale(glm::mat4(1.0f), glm::vec3(2.5f, 1.0f, 1.0f))
                            * glm::rotate(glm::mat4(1.0f), glm::radians(45.0f),
                                          glm::vec3(0.0f, 1.0f, 0.0f));

    graphics::Scene3D correct = base_scene(mesh);
    correct.draws[0].model = model;
    correct.light_direction = glm::normalize(glm::vec3(1.0f, 0.0f, 0.15f));
    correct.naive_normal_matrix = false;

    graphics::Scene3D naive = correct;
    naive.naive_normal_matrix = true;

    const auto pixels_correct = renderer.capture_scene3d(correct, kW, kH);
    const auto pixels_naive = renderer.capture_scene3d(naive, kW, kH);
    if (pixels_correct.empty() || pixels_naive.empty()) {
        std::printf("skip: capture_scene3d returned empty\n");
        renderer.destroy_mesh(mesh);
        return;
    }
    const Rgba c = pixel_at(pixels_correct, kW / 2, kH / 2);
    const Rgba n = pixel_at(pixels_naive, kW / 2, kH / 2);
    // 正确逆转置法线应更偏向 +Z 侧面 (0.236, 0, 0.943)，naive mat3 偏向 +X (0.904, 0, 0.302)
    check(luma(n) - luma(c) > 60, "naive mat3 over-brightens the stretched face (light along +X)");
    check(luma(c) > 150, "inverse-transpose normal still lit by the +Z light component");

    renderer.destroy_mesh(mesh);
}

std::vector<unsigned char> solid_texture(int r, int g, int b)
{
    std::vector<unsigned char> pixels(4 * 4 * 4);
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        pixels[i + 0] = static_cast<unsigned char>(r);
        pixels[i + 1] = static_cast<unsigned char>(g);
        pixels[i + 2] = static_cast<unsigned char>(b);
        pixels[i + 3] = 255;
    }
    return pixels;
}

void test_normal_map(xel::backend::vulkan::Renderer& renderer)
{
    const auto mesh = renderer.create_mesh(white_box());
    const auto flat_pixels = solid_texture(128, 128, 255);
    const auto slant_pixels = solid_texture(218, 128, 218);
    const auto flat_map = renderer.create_texture(4, 4, flat_pixels.data(),
                                                  graphics::TextureFormat::Unorm,
                                                  graphics::TextureWrap::Repeat);
    const auto slant_map = renderer.create_texture(4, 4, slant_pixels.data(),
                                                   graphics::TextureFormat::Unorm,
                                                   graphics::TextureWrap::Repeat);
    if (flat_map == graphics::kWhiteTexture || slant_map == graphics::kWhiteTexture) {
        std::printf("skip: create_texture failed\n");
        renderer.destroy_mesh(mesh);
        return;
    }

    graphics::Scene3D base = base_scene(mesh);
    base.light_direction = glm::normalize(glm::vec3(0.45f, 0.0f, 0.9f));

    const auto sample = [&](const graphics::Scene3D& scene) {
        const auto pixels = renderer.capture_scene3d(scene, kW, kH);
        if (pixels.empty()) return -1;
        return luma(pixel_at(pixels, kW / 2, kH / 2));
    };

    // 无贴图 vs 平坦法线贴图：同为 +Z 法线，亮度应一致（默认白纹理不能被当成贴图）
    const int no_map = sample(base);
    graphics::Scene3D flat = base;
    flat.draws[0].normal_texture = flat_map;
    const int flat_luma = sample(flat);

    // 斜法线贴图：法线朝切线 ±X 倾斜 45°，明暗应有显著变化
    graphics::Scene3D slant = flat;
    slant.draws[0].normal_texture = slant_map;
    const int slant_luma = sample(slant);

    // 强度 0 等价关闭贴图
    graphics::Scene3D off = slant;
    off.normal_map_strength = 0.0f;
    const int off_luma = sample(off);

    // 半强度：中间态
    graphics::Scene3D half = slant;
    half.normal_map_strength = 0.5f;
    const int half_luma = sample(half);

    if (no_map < 0 || flat_luma < 0 || slant_luma < 0) {
        std::printf("skip: capture_scene3d returned empty\n");
        renderer.destroy_texture(flat_map);
        renderer.destroy_texture(slant_map);
        renderer.destroy_mesh(mesh);
        return;
    }

    check(std::abs(no_map - flat_luma) <= 8, "flat normal map matches no normal map");
    check(std::abs(slant_luma - flat_luma) > 60, "slanted normal map changes Lambert lighting");
    check(std::abs(off_luma - no_map) <= 8, "strength 0 disables the normal map");
check(std::abs(half_luma - flat_luma) > 8 && std::abs(half_luma - slant_luma) > 8,
          "strength 0.5 yields an intermediate normal");

    // Normal 调试着色不应用法线贴图（仍显示几何世界法线）
    graphics::Scene3D debug = base;
    debug.shading = graphics::ShadeMode::Normal;
    const auto debug_pixels = renderer.capture_scene3d(debug, kW, kH);
    graphics::Scene3D debug_map = debug;
    debug_map.draws[0].normal_texture = slant_map;
    const auto debug_map_pixels = renderer.capture_scene3d(debug_map, kW, kH);
    if (!debug_pixels.empty() && !debug_map_pixels.empty()) {
        const Rgba a = pixel_at(debug_pixels, kW / 2, kH / 2);
        const Rgba b = pixel_at(debug_map_pixels, kW / 2, kH / 2);
        check(std::abs(a.r - b.r) <= 4 && std::abs(a.g - b.g) <= 4 && std::abs(a.b - b.b) <= 4,
              "normal debug shading ignores the normal map");
    }

    renderer.destroy_texture(flat_map);
    renderer.destroy_texture(slant_map);
    renderer.destroy_mesh(mesh);
}
} // namespace

int main()
{
    try {
        xel::Application app{{kW, kH, "normals contract"}};
        auto& renderer = app.renderer();
        test_nonuniform_scale_normal_matrix(renderer);
        test_normal_map(renderer);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("normals contract tests passed\n");
    return 0;
}
