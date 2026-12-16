// 光照演示的配置与光源方向换算（纯 CPU 无 GPU 可单测）
#pragma once

#include "graphics/scene3d.hpp"

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>

namespace xlight
{
using xel::graphics::LightModel;

inline constexpr int kModelCount = 6;

inline const char* model_name(LightModel model)
{
    switch (model) {
        case LightModel::Lambert: return "Lambert";
        case LightModel::HalfLambert: return "Half-Lambert";
        case LightModel::Phong: return "Phong";
        case LightModel::BlinnPhong: return "Blinn-Phong";
        case LightModel::Toon: return "Toon";
        case LightModel::Flat: return "Flat";
    }
    return "?";
}

inline const char* model_hint(LightModel model)
{
    switch (model) {
        case LightModel::Lambert:
            return "diffuse only; classic 0.38 + 0.72 * dot(N, L)";
        case LightModel::HalfLambert:
            return "diffuse = dot * 0.5 + 0.5; back side never goes black";
        case LightModel::Phong:
            return "diffuse + pow(dot(reflect(-L, N), V), shininess)";
        case LightModel::BlinnPhong:
            return "diffuse + pow(dot(N, half(L, V)), shininess)";
        case LightModel::Toon:
            return "diffuse quantized to 3 bands";
        case LightModel::Flat:
            return "screen-space derivative face normal; faceted shading";
    }
    return "";
}

struct LightingConfig
{
    LightModel model = LightModel::Lambert;
    float azimuth = 40.0f;   // 光源方位（度，0 在 +Z）
    float elevation = 45.0f; // 光源高度角（度）
    float ambient = 0.38f;
    float intensity = 0.72f;
    float specular = 0.35f;
    float shininess = 32.0f;
    bool grid = true;
    bool wire = false;
    bool hud = true;
};

inline glm::vec3 light_direction(const LightingConfig& config)
{
    const float az = config.azimuth * 0.01745329251994f;
    const float el = config.elevation * 0.01745329251994f;
    const float cos_el = std::cos(el);
    return glm::normalize(glm::vec3{cos_el * std::sin(az), std::sin(el), cos_el * std::cos(az)});
}
} // namespace xlight
