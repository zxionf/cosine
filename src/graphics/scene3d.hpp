#pragma once

#include "camera.hpp"
#include "mesh.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace xel::graphics
{
// 逐物体的推送常量：必须与 `src/shaders/scene3d.slang` 的 PushConstants 一致
struct ScenePush
{
    glm::mat4 model;        // 64
    glm::vec4 tint;         // 16
    float     unlit = 0.0f; // 80：1 = 不做光照（线框）
};
static_assert(sizeof(ScenePush) == 84, "ScenePush layout is part of the GPU contract");

// 相机光照：必须与 scene3d.slang 的 CameraUniform 一致
// 写入的是 Renderer 的 UBO 前 96 字节
struct SceneCamera
{
    glm::mat4 view_proj;    // 0
    glm::vec4 camera_pos;   // 64
    glm::vec4 light_dir;    // 80（指向光源的单位向量）
};
static_assert(sizeof(SceneCamera) == 96, "SceneCamera layout is part of the GPU contract");

constexpr std::uint32_t kInvalidMesh = ~0u;

// 一台网格实例：网格 + 世界变换 + 颜色调制
struct MeshDraw
{
    std::uint32_t mesh = kInvalidMesh;
    glm::mat4 model{1.0f};
    glm::vec4 tint{1.0f};
};

// 一帧的 3D 内容；相机光照默认值从左上后方打过来
struct Scene3D
{
    Camera camera;
    glm::vec3 light_direction{-0.45f, -0.72f, -0.52f};
    std::vector<MeshDraw> draws;
    // 线框：用 line-list 管线画 在 draws 之后（深度测试开、深度写关）
    std::vector<MeshDraw> lines;
};
} // namespace xel::graphics
