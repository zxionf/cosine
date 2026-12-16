// 程序化噪声管线的契约测试：离屏 capture 读回像素做统计断言
//
// 锁住的是最容易静默坏掉的东西：类型/合成/显示分发是否真的不同、
// 同参数确定性、对比度/八度是否生效、平铺是否真的周期、等高线/起伏/热力/RGB 是否出图。
// 需要 Vulkan 环境；无可用设备时 skip。
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "xel_application.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
using namespace xel;

constexpr std::uint32_t kW = 96;
constexpr std::uint32_t kH = 96;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

struct Pixels
{
    std::uint32_t w = 0;
    std::uint32_t h = 0;
    std::vector<unsigned char> rgba;

    bool valid() const { return !rgba.empty(); }
    int channel(std::uint32_t x, std::uint32_t y, int c) const
    {
        return rgba[(static_cast<std::size_t>(y) * w + x) * 4 + c];
    }
    double luma(std::uint32_t x, std::uint32_t y) const
    {
        return 0.299 * channel(x, y, 0) + 0.587 * channel(x, y, 1) + 0.114 * channel(x, y, 2);
    }
};

Pixels render_noise(backend::vulkan::Renderer& renderer, std::uint32_t mesh, graphics::NoisePush push)
{
    graphics::Scene3D scene;
    push.rect = {0.0f, 0.0f, static_cast<float>(kW), static_cast<float>(kH)};
    push.viewport = {static_cast<float>(kW), static_cast<float>(kH), 0.0f, 0.0f};
    scene.noises.push_back(graphics::NoiseDraw{mesh, push});
    Pixels out;
    out.w = kW;
    out.h = kH;
    out.rgba = renderer.capture_scene3d(scene, kW, kH);
    return out;
}

graphics::NoisePush base_push()
{
    graphics::NoisePush push;
    push.field = {6.0f, 2.0f, 0.5f, 0.0f};
    push.offset = {0.0f, 0.0f, 1.0f, 0.0f};
    push.flags = {static_cast<std::uint32_t>(graphics::NoiseType::Perlin),
                  static_cast<std::uint32_t>(graphics::NoiseCompose::Fbm),
                  static_cast<std::uint32_t>(graphics::NoiseDisplay::Gray), 4u};
    push.extra = {7.0f, 0.0f, 0.0f, 8.0f};
    return push;
}

double mean(const Pixels& p, int channel_index)
{
    double sum = 0.0;
    for (std::uint32_t y = 0; y < p.h; ++y) {
        for (std::uint32_t x = 0; x < p.w; ++x) sum += p.channel(x, y, channel_index);
    }
    return sum / static_cast<double>(p.w * p.h);
}

double luma_stddev(const Pixels& p)
{
    const double avg = mean(p, 0) * 0.299 + mean(p, 1) * 0.587 + mean(p, 2) * 0.114;
    double sum = 0.0;
    for (std::uint32_t y = 0; y < p.h; ++y) {
        for (std::uint32_t x = 0; x < p.w; ++x) {
            const double d = p.luma(x, y) - avg;
            sum += d * d;
        }
    }
    return std::sqrt(sum / static_cast<double>(p.w * p.h));
}

// 两张图的平均绝对差（0..255）
double mean_abs_diff(const Pixels& a, const Pixels& b)
{
    double sum = 0.0;
    for (std::uint32_t y = 0; y < a.h; ++y) {
        for (std::uint32_t x = 0; x < a.w; ++x) {
            for (int c = 0; c < 3; ++c) {
                sum += std::abs(a.channel(x, y, c) - b.channel(x, y, c));
            }
        }
    }
    return sum / (static_cast<double>(a.w * a.h) * 3.0);
}

// 相邻像素的平均亮度变化（衡量"高频/细节"）
double neighbor_variation(const Pixels& p)
{
    double sum = 0.0;
    std::uint32_t count = 0;
    for (std::uint32_t y = 0; y < p.h; ++y) {
        for (std::uint32_t x = 0; x + 1 < p.w; ++x) {
            sum += std::abs(p.luma(x, y) - p.luma(x + 1, y));
            ++count;
        }
    }
    return count == 0 ? 0.0 : sum / static_cast<double>(count);
}

void test_types_differ(backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    const graphics::NoiseType types[] = {
        graphics::NoiseType::Value, graphics::NoiseType::Perlin, graphics::NoiseType::Simplex,
        graphics::NoiseType::Worley, graphics::NoiseType::WorleyEdge, graphics::NoiseType::White,
    };
    std::vector<Pixels> images;
    for (const graphics::NoiseType type : types) {
        graphics::NoisePush push = base_push();
        push.flags.x = static_cast<std::uint32_t>(type);
        Pixels pixels = render_noise(renderer, mesh, push);
        if (!pixels.valid()) {
            std::printf("skip: capture_scene3d returned empty\n");
            return;
        }
        check(luma_stddev(pixels) > 2.0, "noise image is not flat");
        images.push_back(std::move(pixels));
    }
    for (std::size_t i = 0; i < images.size(); ++i) {
        for (std::size_t j = i + 1; j < images.size(); ++j) {
            check(mean_abs_diff(images[i], images[j]) > 3.0,
                  "each noise type gives a different image");
        }
    }
}

void test_parameters_effect(backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    // 同参数同 seed 两次必须逐像素一致
    {
        const Pixels a = render_noise(renderer, mesh, base_push());
        const Pixels b = render_noise(renderer, mesh, base_push());
        if (!a.valid() || !b.valid()) return;
        check(mean_abs_diff(a, b) == 0.0, "same parameters give the same image");
    }

    // 对比度：反差变大
    {
        graphics::NoisePush low = base_push();
        graphics::NoisePush high = base_push();
        low.offset.z = 1.0f;
        high.offset.z = 2.5f;
        const Pixels a = render_noise(renderer, mesh, low);
        const Pixels b = render_noise(renderer, mesh, high);
        check(luma_stddev(b) > luma_stddev(a) * 1.2, "contrast increases the spread");
    }

    // 偏移改变画面
    {
        graphics::NoisePush moved = base_push();
        moved.offset.x = 1.3f;
        const Pixels a = render_noise(renderer, mesh, base_push());
        const Pixels b = render_noise(renderer, mesh, moved);
        check(mean_abs_diff(a, b) > 2.0, "offset shifts the pattern");
    }

    // 八度：细节变多（相邻像素变化更大）
    {
        graphics::NoisePush one = base_push();
        graphics::NoisePush many = base_push();
        one.flags.w = 1u;
        many.flags.w = 6u;
        const Pixels a = render_noise(renderer, mesh, one);
        const Pixels b = render_noise(renderer, mesh, many);
        check(neighbor_variation(b) > neighbor_variation(a) * 1.15,
              "more octaves add high-frequency detail");
    }

    // 合成模式两两不同
    {
        const graphics::NoiseCompose modes[] = {
            graphics::NoiseCompose::Single, graphics::NoiseCompose::Fbm,
            graphics::NoiseCompose::Turbulence, graphics::NoiseCompose::Ridged,
        };
        std::vector<Pixels> images;
        for (const auto mode : modes) {
            graphics::NoisePush push = base_push();
            push.flags.y = static_cast<std::uint32_t>(mode);
            images.push_back(render_noise(renderer, mesh, push));
        }
        for (std::size_t i = 0; i < images.size(); ++i) {
            for (std::size_t j = i + 1; j < images.size(); ++j) {
                check(mean_abs_diff(images[i], images[j]) > 3.0,
                      "compose modes give different images");
            }
        }
    }
}

void test_tileable_period(backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    // 平铺模式：scale 取整为 period，offset 平移一个 period 后图案必须重合
    graphics::NoisePush push = base_push();
    push.field.x = 6.0f; // 整数 freq → period = 6
    push.extra.z = 1.0f; // 打开平铺
    const Pixels base = render_noise(renderer, mesh, push);
    if (!base.valid()) return;

    graphics::NoisePush shifted = push;
    shifted.offset.x = 6.0f;
    const Pixels same = render_noise(renderer, mesh, shifted);
    check(mean_abs_diff(base, same) < 0.5, "tileable: shifting by one period keeps the image");

    graphics::NoisePush half = push;
    half.offset.x = 3.0f;
    const Pixels different = render_noise(renderer, mesh, half);
    check(mean_abs_diff(base, different) > 2.0, "tileable: half period shifts the pattern");
}

void test_display_modes(backend::vulkan::Renderer& renderer, std::uint32_t mesh)
{
    graphics::NoisePush gray_push = base_push();
    const Pixels gray = render_noise(renderer, mesh, gray_push);
    if (!gray.valid()) return;

    // 热力：彩色 与灰度差很大
    {
        graphics::NoisePush push = base_push();
        push.flags.z = static_cast<std::uint32_t>(graphics::NoiseDisplay::Heat);
        const Pixels heat = render_noise(renderer, mesh, push);
        check(mean_abs_diff(gray, heat) > 8.0, "heat ramp differs from gray");
        // 热力色带应同时出现蓝调与暖调像素
        std::uint32_t blue_dominant = 0;
        std::uint32_t warm = 0;
        for (std::uint32_t y = 0; y < heat.h; ++y) {
            for (std::uint32_t x = 0; x < heat.w; ++x) {
                const int r = heat.channel(x, y, 0);
                const int b = heat.channel(x, y, 2);
                if (b > r + 20) ++blue_dominant;
                if (r > b + 20) ++warm;
            }
        }
        check(blue_dominant > 0, "heat ramp contains blue pixels");
        check(warm > 0, "heat ramp contains warm pixels");
    }

    // 等高线：有亮线也有暗区
    {
        graphics::NoisePush push = base_push();
        push.flags.y = static_cast<std::uint32_t>(graphics::NoiseCompose::Single);
        push.flags.z = static_cast<std::uint32_t>(graphics::NoiseDisplay::Contour);
        push.extra.w = 4.0f;
        const Pixels contour = render_noise(renderer, mesh, push);
        std::uint32_t bright = 0;
        std::uint32_t dark = 0;
        for (std::uint32_t y = 0; y < contour.h; ++y) {
            for (std::uint32_t x = 0; x < contour.w; ++x) {
                const double l = contour.luma(x, y);
                if (l > 190.0) ++bright;
                if (l < 160.0) ++dark;
            }
        }
        check(bright > 0, "contour draws bright isolines");
        check(dark > 0, "contour keeps dark background");
        check(bright * 2 < dark, "contour lines stay thinner than the background");
        check(mean_abs_diff(gray, contour) > 3.0, "contour differs from gray");
    }

    // 起伏：有明暗梯度 且与灰度不同
    {
        graphics::NoisePush push = base_push();
        push.flags.z = static_cast<std::uint32_t>(graphics::NoiseDisplay::Relief);
        const Pixels relief = render_noise(renderer, mesh, push);
        check(luma_stddev(relief) > 3.0, "relief has shading variation");
        check(mean_abs_diff(gray, relief) > 4.0, "relief differs from gray");
    }

    // RGB：三个通道不等
    {
        graphics::NoisePush push = base_push();
        push.flags.z = static_cast<std::uint32_t>(graphics::NoiseDisplay::Rgb);
        const Pixels rgb = render_noise(renderer, mesh, push);
        double rg = 0.0;
        double gb = 0.0;
        for (std::uint32_t y = 0; y < rgb.h; ++y) {
            for (std::uint32_t x = 0; x < rgb.w; ++x) {
                rg += std::abs(rgb.channel(x, y, 0) - rgb.channel(x, y, 1));
                gb += std::abs(rgb.channel(x, y, 1) - rgb.channel(x, y, 2));
            }
        }
        const double n = static_cast<double>(rgb.w * rgb.h);
        check(rg / n > 3.0 && gb / n > 3.0, "rgb mode gives three different channels");
    }
}
} // namespace

int main()
{
    try {
        xel::Application app{{96, 96, "noise contract"}};
        auto& renderer = app.renderer();
        const std::uint32_t mesh = renderer.create_mesh(xel::graphics::make_noise_quad());
        test_types_differ(renderer, mesh);
        test_parameters_effect(renderer, mesh);
        test_tileable_period(renderer, mesh);
        test_display_modes(renderer, mesh);
        renderer.destroy_mesh(mesh);
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("noise pipeline tests passed\n");
    return 0;
}
