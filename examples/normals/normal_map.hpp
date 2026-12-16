// 程序化法线贴图：CPU 可平铺的凹凸（无需图片资源 直接生成 RGBA8 UNORM 像素）
//
// 高度场 = 两组周期正弦叠加（4x4 + 8x8） 解析求导得到切线空间法线
// 编码：xyz = n * 0.5 + 0.5 存 RGBA8  alpha = 255
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace xnormal
{
inline std::vector<unsigned char> make_normal_map_pixels(int size, float strength)
{
    std::vector<unsigned char> pixels;
    if (size <= 0) return pixels;
    pixels.resize(static_cast<std::size_t>(size) * size * 4u);

    const float tau = 6.28318530717959f;
    const auto byte = [](float value) {
        const float c = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
        return static_cast<unsigned char>(c * 255.0f + 0.5f);
    };

    for (int y = 0; y < size; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(size);
        const float b4 = tau * 4.0f * v;
        const float b8 = tau * 8.0f * v;
        const float sb4 = std::sin(b4);
        const float cb4 = std::cos(b4);
        const float sb8 = std::sin(b8);
        const float cb8 = std::cos(b8);

        for (int x = 0; x < size; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(size);
            const float a4 = tau * 4.0f * u;
            const float a8 = tau * 8.0f * u;
            const float sa4 = std::sin(a4);
            const float ca4 = std::cos(a4);
            const float sa8 = std::sin(a8);
            const float ca8 = std::cos(a8);

            // h = 0.6 * sin(a4) * sin(b4) + 0.3 * sin(a8) * cos(b8)
            const float dh_u = 0.6f * tau * 4.0f * ca4 * sb4 + 0.3f * tau * 8.0f * ca8 * cb8;
            const float dh_v = 0.6f * tau * 4.0f * sa4 * cb4 - 0.3f * tau * 8.0f * sa8 * sb8;

            const float nx = -dh_u * strength;
            const float ny = -dh_v * strength;
            const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + 1.0f);

            const std::size_t index = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size)
                                       + static_cast<std::size_t>(x)) * 4u;
            pixels[index + 0] = byte(nx * inv * 0.5f + 0.5f);
            pixels[index + 1] = byte(ny * inv * 0.5f + 0.5f);
            pixels[index + 2] = byte(inv * 0.5f + 0.5f);
            pixels[index + 3] = 255;
        }
    }
    return pixels;
}
} // namespace xnormal
