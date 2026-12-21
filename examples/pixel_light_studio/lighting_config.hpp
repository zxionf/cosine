// 2D 物理光照 demo 配置与昼夜预设
#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xstudio
{
inline constexpr int kPresetCount = 4;
inline constexpr int kDisplayCount = 6;

inline const char* preset_name(int preset)
{
    switch (preset) {
        case 0: return "清晨 薄雾";
        case 1: return "正午";
        case 2: return "黄昏";
        case 3: return "夜晚";
    }
    return "?";
}

inline const char* preset_hint(int preset)
{
    switch (preset) {
        case 0: return "low warm sun  cool sky  ground mist and soft long shadows";
        case 1: return "high sun  clear air  short shadows";
        case 2: return "golden low sun  long shadows  warm haze";
        case 3: return "moonlight  cool ambient  fireflies";
    }
    return "";
}

inline const char* display_name(int display)
{
    switch (display) {
        case 0: return "最终画面";
        case 1: return "Albedo";
        case 2: return "高度 遮罩 水面";
        case 3: return "太阳阴影";
        case 4: return "薄雾";
        case 5: return "局部灯火";
    }
    return "?";
}

struct LightingConfig
{
    int preset = 0;
    int display = 0;
    float sun_azimuth = -22.0f; // 世界平面内指向太阳的方位角 单位度
    float sun_elevation = 14.0f;
    float sun_intensity = 2.0f;
    glm::vec3 sun_color{1.0f, 0.62f, 0.40f};
    float ambient_intensity = 0.55f;
    glm::vec3 ambient_color{0.24f, 0.32f, 0.52f};
    float fog_density = 0.85f;
    float fog_scale = 0.016f;
    float softness = 0.32f;
    float wind_speed = 8.0f;
    float light_intensity = 1.0f;
    float veg_sway = 1.2f;
    float exposure = 1.25f;
    float night = 0.0f;
    bool shadows = true;
    bool fog = true;
    bool hud = true;
};

inline void clamp_config(LightingConfig& c)
{
    c.preset = std::clamp(c.preset, 0, kPresetCount - 1);
    c.display = std::clamp(c.display, 0, kDisplayCount - 1);
    c.sun_azimuth = std::clamp(c.sun_azimuth, -180.0f, 180.0f);
    c.sun_elevation = std::clamp(c.sun_elevation, 3.0f, 85.0f);
    c.sun_intensity = std::clamp(c.sun_intensity, 0.05f, 4.5f);
    c.ambient_intensity = std::clamp(c.ambient_intensity, 0.02f, 1.4f);
    c.fog_density = std::clamp(c.fog_density, 0.0f, 1.8f);
    c.fog_scale = std::clamp(c.fog_scale, 0.003f, 0.05f);
    c.softness = std::clamp(c.softness, 0.0f, 1.0f);
    c.wind_speed = std::clamp(c.wind_speed, 0.0f, 40.0f);
    c.light_intensity = std::clamp(c.light_intensity, 0.0f, 3.0f);
    c.veg_sway = std::clamp(c.veg_sway, 0.0f, 3.0f);
    c.exposure = std::clamp(c.exposure, 0.4f, 3.5f);
    c.night = std::clamp(c.night, 0.0f, 1.0f);
}

inline LightingConfig preset_config(int preset)
{
    LightingConfig c;
    c.preset = preset;
    switch (preset) {
        case 0:
            c.sun_azimuth = -22.0f;
            c.sun_elevation = 13.0f;
            c.sun_intensity = 2.4f;
            c.sun_color = {1.0f, 0.64f, 0.42f};
            c.ambient_intensity = 0.62f;
            c.ambient_color = {0.25f, 0.34f, 0.56f};
            c.fog_density = 0.92f;
            c.fog_scale = 0.016f;
            c.softness = 0.34f;
            c.wind_speed = 7.0f;
            c.exposure = 1.25f;
            c.night = 0.0f;
            break;
        case 1:
            c.sun_azimuth = -55.0f;
            c.sun_elevation = 62.0f;
            c.sun_intensity = 1.65f;
            c.sun_color = {1.0f, 0.94f, 0.82f};
            c.ambient_intensity = 0.58f;
            c.ambient_color = {0.36f, 0.48f, 0.68f};
            c.fog_density = 0.14f;
            c.fog_scale = 0.014f;
            c.softness = 0.17f;
            c.wind_speed = 6.0f;
            c.exposure = 1.0f;
            c.night = 0.0f;
            break;
        case 2:
            c.sun_azimuth = 162.0f;
            c.sun_elevation = 9.0f;
            c.sun_intensity = 3.0f;
            c.sun_color = {1.0f, 0.36f, 0.14f};
            c.ambient_intensity = 0.46f;
            c.ambient_color = {0.38f, 0.27f, 0.48f};
            c.fog_density = 0.52f;
            c.fog_scale = 0.017f;
            c.softness = 0.42f;
            c.wind_speed = 8.0f;
            c.exposure = 1.18f;
            c.night = 0.12f;
            break;
        case 3:
            c.sun_azimuth = 38.0f;
            c.sun_elevation = 36.0f;
            c.sun_intensity = 0.55f;
            c.sun_color = {0.42f, 0.58f, 1.0f};
            c.ambient_intensity = 0.30f;
            c.ambient_color = {0.16f, 0.24f, 0.44f};
            c.fog_density = 0.38f;
            c.fog_scale = 0.018f;
            c.softness = 0.30f;
            c.wind_speed = 4.0f;
            c.exposure = 2.15f;
            c.night = 1.0f;
            break;
        default:
            break;
    }
    return c;
}

inline void apply_preset(int preset, LightingConfig& config)
{
    const int old_display = config.display;
    const bool old_hud = config.hud;
    const bool old_fog = config.fog;
    const bool old_shadows = config.shadows;
    config = preset_config(preset);
    config.display = old_display;
    config.hud = old_hud;
    config.fog = old_fog;
    config.shadows = old_shadows;
    clamp_config(config);
}

inline glm::vec2 sun_direction(const LightingConfig& c)
{
    const float az = c.sun_azimuth * 0.01745329251994f;
    glm::vec2 dir{std::cos(az), std::sin(az)};
    const float len = glm::length(dir);
    return len > 0.0001f ? dir / len : glm::vec2{0.0f, -1.0f};
}

inline float sun_tan_elevation(const LightingConfig& c)
{
    return std::tan(c.sun_elevation * 0.01745329251994f);
}
} // namespace xstudio
