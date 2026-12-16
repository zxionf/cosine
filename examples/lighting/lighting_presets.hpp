// 光照预设：只改光照参数 不动 grid / wire / hud
#pragma once

#include "lighting_config.hpp"

namespace xlight
{
inline constexpr int kPresetCount = 6;

inline const char* preset_name(int index)
{
    switch (index) {
        case 0: return "默认日光";
        case 1: return "柔光";
        case 2: return "强高光";
        case 3: return "经典高光";
        case 4: return "卡通";
        case 5: return "逆光";
    }
    return "?";
}

inline void apply_preset(int index, LightingConfig& config)
{
    switch (index) {
        case 0:
            config.model = LightModel::Lambert;
            config.azimuth = 40.0f;
            config.elevation = 45.0f;
            config.ambient = 0.38f;
            config.intensity = 0.72f;
            config.specular = 0.35f;
            config.shininess = 32.0f;
            break;
        case 1:
            config.model = LightModel::HalfLambert;
            config.azimuth = -35.0f;
            config.elevation = 32.0f;
            config.ambient = 0.15f;
            config.intensity = 0.85f;
            config.specular = 0.20f;
            config.shininess = 24.0f;
            break;
        case 2:
            config.model = LightModel::BlinnPhong;
            config.azimuth = 25.0f;
            config.elevation = 58.0f;
            config.ambient = 0.12f;
            config.intensity = 0.70f;
            config.specular = 1.60f;
            config.shininess = 96.0f;
            break;
        case 3:
            config.model = LightModel::Phong;
            config.azimuth = 55.0f;
            config.elevation = 38.0f;
            config.ambient = 0.18f;
            config.intensity = 0.75f;
            config.specular = 1.00f;
            config.shininess = 48.0f;
            break;
        case 4:
            config.model = LightModel::Toon;
            config.azimuth = 28.0f;
            config.elevation = 42.0f;
            config.ambient = 0.15f;
            config.intensity = 0.90f;
            config.specular = 0.0f;
            config.shininess = 32.0f;
            break;
        case 5:
            config.model = LightModel::Lambert;
            config.azimuth = 165.0f;
            config.elevation = 18.0f;
            config.ambient = 0.22f;
            config.intensity = 0.65f;
            config.specular = 0.30f;
            config.shininess = 24.0f;
            break;
        default:
            break;
    }
}
} // namespace xlight
