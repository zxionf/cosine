// 光线追踪演示配置：场景 / 显示模式 / 参数范围与光源方向（CPU 可单测）
#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

namespace xray
{
inline constexpr int kSceneCount = 3;
inline constexpr int kDisplayCount = 5;

inline const char* scene_name(int scene)
{
    switch (scene) {
        case 0: return "classic spheres";
        case 1: return "mirror & glass";
        case 2: return "cornell box";
    }
    return "?";
}

inline const char* scene_hint(int scene)
{
    switch (scene) {
        case 0: return "diffuse + mirror spheres on a checkered ground, sun disk soft shadows";
        case 1: return "large glass sphere with fresnel refraction + golden mirror sphere";
        case 2: return "colored walls, ceiling area light, direct NEE + one diffuse GI bounce";
    }
    return "";
}

inline const char* display_name(int display)
{
    switch (display) {
        case 0: return "final";
        case 1: return "normal";
        case 2: return "bounce count";
        case 3: return "material id";
        case 4: return "depth";
    }
    return "?";
}

inline const char* display_hint(int display)
{
    switch (display) {
        case 0: return "final shaded image";
        case 1: return "primary hit world normal as RGB";
        case 2: return "average secondary bounces (heat)";
        case 3: return "diffuse / mirror / glass / emissive colors";
        case 4: return "primary hit distance (heat)";
    }
    return "";
}

struct RaytraceConfig
{
    int scene = 0;
    int display = 0;
    int max_bounces = 3;
    int samples = 2;
    float light_azimuth = -35.0f;
    float light_elevation = 48.0f;
    float softness = 0.35f;
    float ambient = 0.06f;
    float exposure = 1.0f;
    float intensity = 0.9f;
    float fov = 42.0f;
    bool hud = true;
};

inline void clamp_config(RaytraceConfig& config)
{
    config.scene = std::clamp(config.scene, 0, kSceneCount - 1);
    config.display = std::clamp(config.display, 0, kDisplayCount - 1);
    config.max_bounces = std::clamp(config.max_bounces, 0, 5);
    config.samples = std::clamp(config.samples, 1, 8);
    config.light_azimuth = std::clamp(config.light_azimuth, -180.0f, 180.0f);
    config.light_elevation = std::clamp(config.light_elevation, -10.0f, 89.0f);
    config.softness = std::clamp(config.softness, 0.0f, 1.0f);
    config.ambient = std::clamp(config.ambient, 0.0f, 0.5f);
    config.exposure = std::clamp(config.exposure, 0.3f, 2.5f);
    config.intensity = std::clamp(config.intensity, 0.2f, 2.5f);
    config.fov = std::clamp(config.fov, 20.0f, 70.0f);
}

inline glm::vec3 light_direction(const RaytraceConfig& config)
{
    const float az = config.light_azimuth * 0.01745329251994f;
    const float el = config.light_elevation * 0.01745329251994f;
    const float cos_el = std::cos(el);
    return glm::normalize(
        glm::vec3{cos_el * std::sin(az), std::sin(el), cos_el * std::cos(az)});
}
} // namespace xray
