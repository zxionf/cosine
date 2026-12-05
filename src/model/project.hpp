#pragma once

#include "scene.hpp"
#include "timeline.hpp"

#include <glm/glm.hpp>

#include <cstdint>

namespace xel::model
{
// 项目级设置：属于文档，随 .cosine 保存（v1.2 起）。
struct ProjectSettings
{
    // 画布（场景坐标）。
    glm::vec2 canvas{1280.0f, 720.0f};
    // 画布底色（线性空间，对应 sRGB #202225）。
    glm::vec4 background{0.014f, 0.016f, 0.018f, 1.0f};

    // 导出：输出尺寸 / 帧率 / 画布外的填充色。
    glm::vec2 export_size{1920.0f, 1080.0f};
    std::uint32_t export_fps = 30;
    glm::vec4 export_background{0.0f, 0.0f, 0.0f, 1.0f};
};

// 项目 = 场景 + 时间轴 + 项目设置。是整个编辑器的数据根对象。
// 序列化见 serialize.hpp，可撤销编辑见 command.hpp。
struct Project
{
    scene::Scene scene;
    Timeline timeline;
    ProjectSettings settings;
};
} // namespace xel::model
