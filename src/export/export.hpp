#pragma once

#include <cstdint>

#include <glm/glm.hpp>

namespace xel::exporting
{
// 确定性导出配置：时间只由 frame_index / fps 产生 不读墙钟
struct ExportSpec
{
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    float fps = 60.0f;
    std::uint32_t frame_count = 1;
    float pixel_scale = 1.0f;
    glm::vec4 clear_color{0.0f, 0.0f, 0.0f, 1.0f};
    bool async_readback = false;
};

struct FrameTime
{
    std::uint32_t frame_index = 0;
    float time = 0.0f;
    float dt = 1.0f / 60.0f;
};
} // namespace xel::exporting
