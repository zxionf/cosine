#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>

namespace xel::graphics
{

struct DisplayScale
{
    static constexpr float kMinUiScale = 0.25f;
    static constexpr float kMaxUiScale = 4.0f;

    float dpr = 1.0f;      // framebuffer / window
    float ui_scale = 1.0f; // 逻辑像素相对于物理像素的缩小倍数

    static float clamp_ui(float scale)
    {
        if (!(scale > 0.0f) || !std::isfinite(scale)) return 1.0f;
        return std::clamp(scale, kMinUiScale, kMaxUiScale);
    }

    static DisplayScale make(float dpr_value, float ui_value)
    {
        DisplayScale result;
        result.dpr = (dpr_value > 0.0f && std::isfinite(dpr_value)) ? dpr_value : 1.0f;
        result.ui_scale = clamp_ui(ui_value);
        return result;
    }

    DisplayScale with_ui_scale(float ui_value) const { return make(dpr, ui_value); }
    DisplayScale with_dpr(float dpr_value) const { return make(dpr_value, ui_scale); }

    glm::vec2 window_to_logical(glm::vec2 window_pos) const
    {
        return window_pos * (dpr / ui_scale);
    }

    glm::vec2 framebuffer_to_logical(glm::vec2 framebuffer_size) const
    {
        return framebuffer_size / ui_scale;
    }

    bool operator==(const DisplayScale& other) const
    {
        return dpr == other.dpr && ui_scale == other.ui_scale;
    }
    bool operator!=(const DisplayScale& other) const { return !(*this == other); }
};
} // namespace xel::graphics
