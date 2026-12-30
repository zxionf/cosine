#pragma once

#include "graphics/scene3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

// noise 示例的参数模型：UI 面板改的就是这里 只负责转成 shader 要的 NoisePush
// 与 GPU 无关 可以直接写 CPU 测试
namespace xnoise
{
using xel::graphics::NoiseCompose;
using xel::graphics::NoiseDisplay;
using xel::graphics::NoisePush;
using xel::graphics::NoiseType;

struct NoiseParams
{
    NoiseType type = NoiseType::Perlin;
    NoiseCompose compose = NoiseCompose::Fbm;
    NoiseDisplay display = NoiseDisplay::Heat;

    float scale = 4.0f;      // 格数（画布 uv=0..1 跨多少格）
    float lacunarity = 2.0f; // 层间频率倍数
    float gain = 0.5f;       // 层间幅度衰减
    float warp = 0.0f;       // 域扭曲强度
    float octaves = 5.0f;    // 1..8（滑块是浮点 进 push 前取整）
    float contrast = 1.0f;   // 对比度
    float bias = 0.0f;       // 亮度偏移
    float contour = 6.0f;    // 等高线间距（每条/单位值）
    float seed = 7.0f;       // 噪声种子
    float anim_speed = 1.0f; // 动画速度（0 = 静止）
    bool tileable = false;   // 平铺（scale 取整且每层频率取整）
    bool animate = false;
    bool overview = false;   // 总览：一次画 6 种噪声

    glm::vec2 offset{0.0f, 0.0f}; // 画布平移（格单位）

    void reset_view()
    {
        scale = 4.0f;
        offset = {0.0f, 0.0f};
    }

    // 汇总成 push：rect 是画布逻辑矩形 viewport 是目标逻辑尺寸 time 是动画秒数
    NoisePush to_push(glm::vec4 rect, glm::vec2 viewport, float time) const
    {
        float freq = std::clamp(scale, 0.25f, 64.0f);
        if (tileable) freq = std::max(1.0f, std::round(freq));

        NoisePush push;
        push.rect = rect;
        push.viewport = {std::max(viewport.x, 1.0f), std::max(viewport.y, 1.0f), 0.0f, 0.0f};
        push.field = {freq,
                      std::clamp(lacunarity, 1.0f, 4.0f),
                      std::clamp(gain, 0.05f, 1.0f),
                      std::clamp(warp, 0.0f, 1.0f)};
        push.offset = {offset.x, offset.y,
                       std::clamp(contrast, 0.1f, 4.0f),
                       std::clamp(bias, -0.9f, 0.9f)};
        push.flags = {static_cast<std::uint32_t>(type),
                      static_cast<std::uint32_t>(compose),
                      static_cast<std::uint32_t>(display),
                      static_cast<std::uint32_t>(std::clamp(static_cast<int>(std::round(octaves)), 1, 8))};
        push.extra = {seed,
                      time * anim_speed,
                      tileable ? 1.0f : 0.0f,
                      std::clamp(contour, 1.0f, 32.0f)};
        return push;
    }
};
} // namespace xnoise
