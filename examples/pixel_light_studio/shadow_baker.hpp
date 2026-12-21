// 2D CPU 阴影烘焙：高度场挤影 + 竖直 sprite 投影 + 确定性模糊
#pragma once

#include "world_board.hpp"
#include "resource_map.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace xstudio
{
inline constexpr float kShadowHeightWorld = 48.0f;
inline constexpr float kWaterDepthWorld = 24.0f;

struct SunShadowDesc
{
    glm::vec2 dir{0.0f, -1.0f}; // 指向太阳的方向
    float tan_elevation = 0.4f;
    float softness = 0.3f;
};

class ShadowBaker
{
public:
    void bake(int world_w, int world_h, const std::vector<std::uint8_t>& masks,
              const ResourceAtlas* resources, const std::vector<BillboardInstance>& billboards,
              const SunShadowDesc& sun);
    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }

private:
    int width_ = 0;
    int height_ = 0;
    std::vector<std::uint8_t> pixels_;
};
} // namespace xstudio
