#pragma once

#include <glm/glm.hpp>

#include <cmath>

namespace xel::graphics
{
// sRGB 直觉值 → 线性
// 顶点色按线性空间参与混合与光照 与 2D 主题同一口径
inline glm::vec4 srgb_to_linear(glm::vec4 color)
{
    const auto to_linear = [](float channel) {
        return channel <= 0.04045f ? channel / 12.92f
                                   : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    };
    return {to_linear(color.r), to_linear(color.g), to_linear(color.b), color.a};
}
} // namespace xel::graphics
