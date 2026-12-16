// noise 预设：一键把 NoiseParams 设成常见观感（云 / 地形 / 细胞 / 大理石）
#pragma once

#include "noise_params.hpp"

namespace xnoise
{
inline constexpr int kPresetCount = 4;

inline const char* preset_name(int index)
{
    switch (index) {
        case 0:
            return "云 Clouds";
        case 1:
            return "地形 Terrain";
        case 2:
            return "细胞 Cells";
        default:
            return "大理石 Marble";
    }
}

inline void apply_preset(int index, NoiseParams& p)
{
    switch (index) {
        case 0: // 云
            p.type = NoiseType::Perlin;
            p.compose = NoiseCompose::Fbm;
            p.display = NoiseDisplay::Heat;
            p.scale = 3.0f;
            p.lacunarity = 2.0f;
            p.gain = 0.55f;
            p.warp = 0.15f;
            p.octaves = 6.0f;
            p.contrast = 1.2f;
            p.bias = 0.0f;
            break;
        case 1: // 地形
            p.type = NoiseType::Perlin;
            p.compose = NoiseCompose::Ridged;
            p.display = NoiseDisplay::Relief;
            p.scale = 2.5f;
            p.gain = 0.5f;
            p.warp = 0.08f;
            p.octaves = 6.0f;
            p.contrast = 1.15f;
            break;
        case 2: // 细胞
            p.type = NoiseType::Worley;
            p.compose = NoiseCompose::Single;
            p.display = NoiseDisplay::Heat;
            p.scale = 5.0f;
            p.gain = 0.5f;
            p.warp = 0.0f;
            p.octaves = 1.0f;
            p.contrast = 1.3f;
            break;
        default: // 大理石
            p.type = NoiseType::Perlin;
            p.compose = NoiseCompose::Turbulence;
            p.display = NoiseDisplay::Contour;
            p.scale = 4.0f;
            p.gain = 0.55f;
            p.warp = 0.25f;
            p.octaves = 5.0f;
            p.contrast = 1.6f;
            p.contour = 10.0f;
            break;
    }
}
} // namespace xnoise
