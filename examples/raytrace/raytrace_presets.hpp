// 光线追踪预设：只改场景/显示/光照等 不动 hud
#pragma once

#include "raytrace_config.hpp"

namespace xray
{
inline constexpr int kPresetCount = 4;

inline const char* preset_name(int index)
{
    switch (index) {
        case 0: return "经典球面";
        case 1: return "镜面与玻璃";
        case 2: return "康奈尔盒";
        case 3: return "康奈尔柔光";
    }
    return "?";
}

inline void apply_preset(int index, RaytraceConfig& config)
{
    switch (index) {
        case 0:
            config.scene = 0;
            config.display = 0;
            config.max_bounces = 3;
            config.samples = 2;
            config.light_azimuth = -35.0f;
            config.light_elevation = 48.0f;
            config.softness = 0.35f;
            config.ambient = 0.06f;
            config.exposure = 1.0f;
            config.intensity = 0.9f;
            config.fov = 42.0f;
            break;
        case 1:
            config.scene = 1;
            config.display = 0;
            config.max_bounces = 4;
            config.samples = 2;
            config.light_azimuth = -30.0f;
            config.light_elevation = 52.0f;
            config.softness = 0.30f;
            config.ambient = 0.05f;
            config.exposure = 1.0f;
            config.intensity = 0.9f;
            config.fov = 42.0f;
            break;
        case 2:
            config.scene = 2;
            config.display = 0;
            config.max_bounces = 4;
            config.samples = 4;
            config.light_azimuth = 0.0f;
            config.light_elevation = 60.0f;
            config.softness = 0.40f;
            config.ambient = 0.02f;
            config.exposure = 1.0f;
            config.intensity = 1.0f;
            config.fov = 48.0f;
            break;
        case 3:
            config.scene = 2;
            config.display = 0;
            config.max_bounces = 4;
            config.samples = 8;
            config.light_azimuth = 0.0f;
            config.light_elevation = 60.0f;
            config.softness = 0.90f;
            config.ambient = 0.02f;
            config.exposure = 1.0f;
            config.intensity = 1.0f;
            config.fov = 48.0f;
            break;
        default:
            break;
    }
}
} // namespace xray
