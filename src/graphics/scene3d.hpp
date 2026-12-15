#pragma once

#include "camera.hpp"
#include "mesh.hpp"
#include "texture.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace xel::graphics
{
// 调试着色模式：编号与 scene3d.slang 的分支一一对应
enum class ShadeMode : std::uint32_t
{
    Lambert = 0, // 方向光 Lambert（默认）
    Unlit = 1,   // 不参与光照（线框）
    Normal = 2,  // 世界法线 → RGB = n * 0.5 + 0.5
    Depth = 3,   // 线性视线距离 → 热力色带
    Uv = 4,      // uv 棋盘 + 格线
};

// 逐物体的推送常量：必须与 `src/shaders/scene3d.slang` 的 PushConstants 一致
struct ScenePush
{
    glm::mat4 model; // 64
    glm::vec4 tint;  // 16
    // 16：x = ShadeMode, y = Depth 模式的近端距离, z = 远端距离
    glm::vec4 debug{0.0f, 0.0f, 100.0f, 0.0f};
    // 16：x = 纹理槽序号（不是句柄，后端解析后填入）
    glm::uvec4 texture{0u, 0u, 0u, 0u};
};
static_assert(sizeof(ScenePush) == 112, "ScenePush layout is part of the GPU contract");

// 相机光照：必须与 scene3d.slang 的 CameraUniform 一致
// 写入的是 Renderer 的 UBO 前 96 字节
struct SceneCamera
{
    glm::mat4 view_proj;    // 0
    glm::vec4 camera_pos;   // 64
    glm::vec4 light_dir;    // 80（指向光源的单位向量）
};
static_assert(sizeof(SceneCamera) == 96, "SceneCamera layout is part of the GPU contract");

// 网格 id 的无效值在 mesh.hpp（kInvalidMesh）

// 一台网格实例：网格 + 世界变换 + 颜色调制 + 可选纹理
struct MeshDraw
{
    std::uint32_t mesh = kInvalidMesh;
    glm::mat4 model{1.0f};
    glm::vec4 tint{1.0f};
    // 纹理句柄；kWhiteTexture 表示不上纹理（乘上 1 不变）
    TextureHandle texture = kWhiteTexture;
};

// 无限网格的推送常量：与 src/shaders/grid.slang 的 PushConstants 一致
struct GridPush
{
    glm::vec4 camera_pos{0.0f, 0.0f, 0.0f, 1.0f}; // 16
    glm::vec4 minor_color{0.30f, 0.34f, 0.40f, 0.55f};
    glm::vec4 major_color{0.45f, 0.50f, 0.58f, 0.85f};
    glm::vec4 axis_color{0.42f, 0.72f, 1.00f, 1.00f};
    float cell = 1.0f;          // 次线间距（世界单位）
    float fade_distance = 90.0f;
    float major_every = 10.0f;  // 每多少条次线一根主线
    float thickness = 1.0f;     // 线宽（像素）
};
static_assert(sizeof(GridPush) == 80, "GridPush layout is part of the GPU contract");

// 无限网格：mesh 是 make_grid_plane() 造的大四边形
struct GridDraw
{
    std::uint32_t mesh = kInvalidMesh;
    GridPush push{};
};

// 一帧的 3D 内容；相机光照默认值从左上后方打过来
struct Scene3D
{
    Camera camera;
    // 指向光源的单位向量（从上方偏侧打过来）
    glm::vec3 light_direction{0.45f, 0.72f, 0.52f};
    // 调试着色：全局作用于所有实体面（线框始终 unlit）
    ShadeMode shading = ShadeMode::Lambert;
    // Depth 模式的视线距离窗口 超出窗口的裁到两端颜色
    float debug_depth_near = 0.0f;
    float debug_depth_far = 100.0f;
    // 无纹理时的默认采样：白色（乘上去不变）
    TextureHandle default_texture = kWhiteTexture;
    // 顺序：网格（先画 写深度）→ 实体面 → 线框
    GridDraw grid{};
    std::vector<MeshDraw> draws;
    // 线框：用 line-list 管线画 在 draws 之后（深度测试开、深度写关）
    std::vector<MeshDraw> lines;
};
} // namespace xel::graphics
