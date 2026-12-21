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

// 光照模型：编号与 scene3d.slang 的片元分支一一对应
enum class LightModel : std::uint32_t
{
    Lambert = 0,     // 漫反射（默认）
    HalfLambert = 1, // 半 Lambert（背面不死黑）
    Phong = 2,       // 经典反射向量高光
    BlinnPhong = 3,  // 半程向量高光
    Toon = 4,        // 3 阶色阶卡通
    Flat = 5,        // 屏幕导数面法线（无平滑）
};

// 逐物体的推送常量：必须与 `src/shaders/scene3d.slang` 的 PushConstants 一致
struct ScenePush
{
    glm::mat4 model; // 64
    glm::vec4 tint;  // 16
    // 16：x = ShadeMode, y = Depth 模式的近端距离, z = 远端距离, w = 高光强度
    glm::vec4 debug{0.0f, 0.0f, 100.0f, 0.35f};
    // 16：x = 纹理槽序号, y = 法线贴图槽序号, z = 环境光, w = 漫反射强度（以浮点存）
    glm::vec4 texture{0.0f, 0.0f, 0.38f, 0.72f};
    // 16：x = 法线贴图强度, y = 1 时用错误 mat3(model), z = LightModel, w = 高光指数
    glm::vec4 shading{1.0f, 0.0f, 0.0f, 32.0f};
};
static_assert(sizeof(ScenePush) == 128, "ScenePush layout is part of the GPU contract");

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
    // 法线贴图句柄；kWhiteTexture 表示不扰动法线
    TextureHandle normal_texture = kWhiteTexture;
};

// 程序化噪声：编号与 noise.slang 的分发一一对应
enum class NoiseType : std::uint32_t
{
    Value = 0,       // 格点值 + 五次插值
    Perlin = 1,      // 梯度噪声（柏林）
    Simplex = 2,     // 单纯形（斜坐标 3 角）
    Worley = 3,      // 细胞：到最近特征点的距离（F1）
    WorleyEdge = 4,  // 细胞边界（F2 - F1）
    White = 5,       // 坐标直接哈希（白噪）
};

enum class NoiseCompose : std::uint32_t
{
    Single = 0,     // 单层
    Fbm = 1,        // 分形叠加（fBm）
    Turbulence = 2, // |n| 叠加
    Ridged = 3,     // 1 - |n| 叠加（山脊）
};

enum class NoiseDisplay : std::uint32_t
{
    Gray = 0,    // 灰度
    Heat = 1,    // 热力色带
    Contour = 2, // 等高线
    Relief = 3,  // 高度场打光的起伏
    Rgb = 4,     // 三个通道各自的噪声
};

// 噪声的推送常量：必须与 src/shaders/noise.slang 的 PushConstants 一致
struct NoisePush
{
    glm::vec4 rect{0.0f, 0.0f, 1.0f, 1.0f};     // x, y, w, h（逻辑像素）
    glm::vec4 viewport{1.0f, 1.0f, 0.0f, 0.0f}; // 逻辑宽高（xy）
    glm::vec4 field{4.0f, 2.0f, 0.5f, 0.0f};    // scale, lacunarity, gain, warp
    glm::vec4 offset{0.0f, 0.0f, 1.0f, 0.0f};   // offset.xy, contrast, bias
    glm::uvec4 flags{1u, 1u, 1u, 5u};           // type, compose, display, octaves
    glm::vec4 extra{0.0f, 0.0f, 0.0f, 8.0f};    // seed, time, tileable(0/1), contour spacing
};
static_assert(sizeof(NoisePush) == 96, "NoisePush layout is part of the GPU contract");

// 一块噪声画布：mesh 是 make_noise_quad() 造的屏幕空间 quad
struct NoiseDraw
{
    std::uint32_t mesh = kInvalidMesh;
    NoisePush push{};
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

// 光线追踪：屏幕空间 quad + raytrace.slang
// 屏幕矩形 + 相机基向量 + 场景参数 全部打包进 128 字节 push
struct RaytracePush
{
    glm::vec4 rect{0.0f, 0.0f, 1.0f, 1.0f};   // 逻辑矩形 x y w h
    glm::vec4 viewport{1.0f, 1.0f, 0.0f, 0.0f}; // 逻辑视口宽高
    glm::vec4 eye{0.0f, 0.0f, 0.0f, 1.0f};      // 相机位置
    glm::vec4 forward{0.0f, 0.0f, -1.0f, 0.0f};
    glm::vec4 right{1.0f, 0.0f, 0.0f, 0.0f};    // 已乘 tan(fov/2) * aspect
    glm::vec4 up{0.0f, 1.0f, 0.0f, 0.0f};       // 已乘 tan(fov/2)
    glm::vec4 params{0.0f, 0.0f, 3.0f, 2.0f};   // x=场景 y=显示模式 z=弹射次数 w=采样数
    glm::vec4 light{0.35f, 0.06f, 1.0f, 0.9f};  // x=软阴影 y=环境光 z=曝光 w=光强
};
static_assert(sizeof(RaytracePush) == 128, "RaytracePush is part of the GPU contract");

struct RaytraceDraw
{
    std::uint32_t mesh = kInvalidMesh;
    RaytracePush push{};
};

// 2D 物理光照：屏幕空间 quad + light2d.slang
struct Light2DPush
{
    glm::vec4 rect{0.0f, 0.0f, 1.0f, 1.0f};     // 逻辑矩形 x y w h
    glm::vec4 viewport{1.0f, 1.0f, 0.0f, 0.0f}; // 逻辑宽高 时间 显示模式
    glm::vec4 camera{0.0f, 0.0f, 1.0f, 1.0f};   // 世界中心 x y 缩放 曝光
    glm::vec4 sun{0.0f, 1.0f, 1.0f, 0.25f};     // 光照方向 xy tan(高度角) 软阴影(<0 关闭阴影)
    glm::vec4 sun_color{1.0f, 0.9f, 0.7f, 1.0f}; // 颜色 rgb 强度
    glm::vec4 ambient{0.35f, 0.45f, 0.65f, 0.2f}; // 环境色 rgb 雾密度
    glm::vec4 atmos{0.0f, 1.0f, 0.012f, 0.0f};  // 风 xy 雾尺度 夜间系数
    glm::vec4 tex{0.0f, 0.0f, 1.0f, 1.0f};      // 打包: x=albedo|masks<<8 y=lights|count<<8 z=w|h<<11 w=i|sway<<8
};
static_assert(sizeof(Light2DPush) == 128, "Light2DPush layout is part of the GPU contract");

struct Light2DDraw
{
    std::uint32_t mesh = kInvalidMesh;
    Light2DPush push{};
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
    // 法线贴图强度（0 = 关闭）；对所有带 normal_texture 的实体面生效
    float normal_map_strength = 1.0f;
    // 演示对比：true 时用法线变换退回旧的 mat3(model)（错误做法）
    bool naive_normal_matrix = false;
    // 单方向光光照参数：默认值对应原来的 lambert = 0.38 + 0.72 * dot(N,L)
    LightModel light_model = LightModel::Lambert;
    float light_ambient = 0.38f;
    float light_intensity = 0.72f;
    float specular_strength = 0.35f;
    float shininess = 32.0f;
    // 顺序：网格（先画 写深度）→ 实体面 → 线框
    GridDraw grid{};
    // 程序化噪声（屏幕空间矩形 不测深度 画在 3D 之后）
    std::vector<NoiseDraw> noises;
    // 光线追踪画面（屏幕空间矩形 画在噪声之前）
    std::vector<RaytraceDraw> raytracers;
    // 2D 物理光照画面（屏幕空间矩形 也画在噪声之前）
    std::vector<Light2DDraw> light2ds;
    std::vector<MeshDraw> draws;
    // 线框：用 line-list 管线画 在 draws 之后（深度测试开、深度写关）
    std::vector<MeshDraw> lines;
};
} // namespace xel::graphics
