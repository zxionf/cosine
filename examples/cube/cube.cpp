#include "graphics/shapes.hpp"
#include "cube.hpp"


#include <algorithm>
#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

namespace xcube
{
namespace
{
// 顶点顺序：0-3 是 z=-1 一圈 4-7 是 z=+1 一圈
//   0(-1,-1,-1) 1( 1,-1,-1) 2( 1, 1,-1) 3(-1, 1,-1)
//   4(-1,-1, 1) 5( 1,-1, 1) 6( 1, 1, 1) 7(-1, 1, 1)
constexpr glm::vec4 kSigns[8] = {
    {-1, -1, -1, 0}, {1, -1, -1, 0}, {1, 1, -1, 0}, {-1, 1, -1, 0},
    {-1, -1, 1, 0},  {1, -1, 1, 0},  {1, 1, 1, 0},  {-1, 1, 1, 0},
};

// 每个面的 4 个角点从外侧看是逆时针（CCW） 这样法线方向可以用叉积自检
constexpr int kFaceCorners[6][4] = {
    {4, 5, 6, 7}, // +Z 前
    {1, 0, 3, 2}, // -Z 后
    {5, 1, 2, 6}, // +X 右
    {0, 4, 7, 3}, // -X 左
    {3, 7, 6, 2}, // +Y 上
    {0, 1, 5, 4}, // -Y 下
};

constexpr glm::vec3 kFaceNormals[6] = {
    {0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0},
};

// 三个轴用三种色相：旋转时一眼能看出哪个轴在动
constexpr glm::vec4 kFaceColors[6] = {
    {0.36f, 0.62f, 0.98f, 1.0f}, // +Z 蓝
    {0.24f, 0.42f, 0.72f, 1.0f}, // -Z 深蓝
    {0.94f, 0.48f, 0.36f, 1.0f}, // +X 橙红
    {0.70f, 0.34f, 0.26f, 1.0f}, // -X 深橙
    {0.46f, 0.86f, 0.58f, 1.0f}, // +Y 绿
    {0.28f, 0.62f, 0.40f, 1.0f}, // -Y 深绿
};

constexpr int kEdgePairs[12][2] = {
    {0, 1}, {1, 2}, {2, 3}, {3, 0}, // z = -1
    {4, 5}, {5, 6}, {6, 7}, {7, 4}, // z = +1
    {0, 4}, {1, 5}, {2, 6}, {3, 7}, // 连接两层
};

constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;

// 光线方向（世界空间 已归一化）
constexpr glm::vec3 kLightDir{0.45f, 0.72f, 0.52f};

glm::vec3 cross3(glm::vec3 a, glm::vec3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

glm::vec3 normalize3(glm::vec3 v)
{
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len2 < 1e-12f) return {0, 0, 1};
    const float inv = 1.0f / std::sqrt(len2);
    return v * inv;
}
} // namespace

const std::array<glm::vec3, 8>& cube_corners()
{
    static const std::array<glm::vec3, 8> corners = [] {
        std::array<glm::vec3, 8> out{};
        for (int i = 0; i < 8; ++i) out[static_cast<std::size_t>(i)] = glm::vec3{kSigns[i]};
        return out;
    }();
    return corners;
}

const std::array<CubeFace, 6>& cube_faces()
{
    static const std::array<CubeFace, 6> faces = [] {
        std::array<CubeFace, 6> out{};
        for (int i = 0; i < 6; ++i) {
            CubeFace& face = out[static_cast<std::size_t>(i)];
            for (int k = 0; k < 4; ++k) {
                face.corner[static_cast<std::size_t>(k)] = kFaceCorners[i][k];
            }
            face.normal = kFaceNormals[i];
            face.color = srgb_linear(kFaceColors[i]);
        }
        return out;
    }();
    return faces;
}

const std::array<std::array<int, 2>, 12>& cube_edges()
{
    static const std::array<std::array<int, 2>, 12> edges = [] {
        std::array<std::array<int, 2>, 12> out{};
        for (int i = 0; i < 12; ++i) {
            out[static_cast<std::size_t>(i)] = {kEdgePairs[i][0], kEdgePairs[i][1]};
        }
        return out;
    }();
    return edges;
}

glm::vec4 srgb_linear(glm::vec4 color)
{
    // sRGB → 线性：渲染目标是 _SRGB 格式 硬件在写出时做线性 → sRGB
    const auto to_linear = [](float channel) {
        if (channel <= 0.0f) return 0.0f;
        if (channel >= 1.0f) return 1.0f;
        return channel <= 0.04045f ? channel / 12.92f
                                   : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    };
    return {to_linear(color.r), to_linear(color.g), to_linear(color.b), color.a};
}

std::vector<ProjectedFace> project_cube(glm::vec3 angles, glm::vec2 viewport, float distance)
{
    std::vector<ProjectedFace> out;
    if (viewport.x <= 1.0f || viewport.y <= 1.0f) return out;

    const float aspect = viewport.x / viewport.y;
    const glm::mat4 projection =
        glm::perspective(glm::radians(45.0f), aspect, 0.1f, 100.0f);
    const glm::mat4 view =
        glm::lookAt(glm::vec3{0.0f, 0.0f, distance}, glm::vec3{0.0f, 0.0f, 0.0f},
                    glm::vec3{0.0f, 1.0f, 0.0f});

    // 三轴旋转：先 X 再 Y 再 Z（顺序固定 否则同一组角度会得到不同姿态）
    const glm::mat4 model = glm::rotate(glm::mat4(1.0f), angles.z, glm::vec3{0, 0, 1})
                          * glm::rotate(glm::mat4(1.0f), angles.y, glm::vec3{0, 1, 0})
                          * glm::rotate(glm::mat4(1.0f), angles.x, glm::vec3{1, 0, 0});
    const glm::mat4 model_view = view * model;
    const glm::mat4 mvp = projection * model_view;

    const auto& corners = cube_corners();
    const auto& faces = cube_faces();

    // 相机在视图空间原点朝 -Z 看：面法线在视图空间的 z 分量为正 = 朝向相机
    const glm::mat3 normal_matrix{model_view};

    for (const CubeFace& face : faces) {
        const glm::vec3 normal_view = normalize3(normal_matrix * face.normal);
        if (normal_view.z <= 0.0f) continue; // 背面剔除

        ProjectedFace projected;
        std::array<glm::vec4, 4> clip{};
        float depth_sum = 0.0f;
        bool behind = false;
        for (int k = 0; k < 4; ++k) {
            const glm::vec3& local = corners[static_cast<std::size_t>(
                face.corner[static_cast<std::size_t>(k)])];
            const glm::vec4 view_pos = model_view * glm::vec4{local, 1.0f};
            clip[static_cast<std::size_t>(k)] = mvp * glm::vec4{local, 1.0f};
            if (view_pos.z > -0.1f) behind = true; // 近平面之后（视图空间相机朝 -Z）
            depth_sum += view_pos.z;
        }
        if (behind) continue; // 立方体整个在相机前方 这里只是防御

        // 透视除法 → NDC → 屏幕（NDC y 向上 屏幕 y 向下）
        for (int k = 0; k < 4; ++k) {
            const glm::vec4& c = clip[static_cast<std::size_t>(k)];
            const float inv_w = c.w != 0.0f ? 1.0f / c.w : 0.0f;
            const glm::vec2 ndc{c.x * inv_w, c.y * inv_w};
            projected.point[static_cast<std::size_t>(k)] = {
                (ndc.x * 0.5f + 0.5f) * viewport.x,
                (1.0f - (ndc.y * 0.5f + 0.5f)) * viewport.y,
            };
        }
        projected.depth = depth_sum * 0.25f;

        // Lambert：法线用世界空间的 面朝向不同亮度不同 旋转时才看得出立体
        const glm::vec3 world_normal = normalize3(glm::mat3(model) * face.normal);
        const float lambert = std::max(0.0f, glm::dot(world_normal, normalize3(kLightDir)));
        const float shade = 0.35f + 0.65f * lambert;
        projected.color = {face.color.r * shade, face.color.g * shade, face.color.b * shade,
                           face.color.a};
        out.push_back(projected);
    }

    // 凸体只需要「由远到近」：视图空间相机朝 -Z 越负越远 所以按 depth 升序
    std::sort(out.begin(), out.end(),
              [](const ProjectedFace& a, const ProjectedFace& b) { return a.depth < b.depth; });
    return out;
}

CubeScene::CubeScene() = default;

void CubeScene::advance(float dt)
{
    if (paused_ || dragging_) return;
    const float step = dt > 0.0f ? dt : 0.0f;
    angles_.x += spin_.x * step;
    angles_.y += spin_.y * step;
    angles_.z += spin_.z * step;
    // 避免长时间运行后角度无限增长丢精度
    constexpr float kTwoPi = 6.28318530718f;
    angles_.x = std::fmod(angles_.x, kTwoPi);
    angles_.y = std::fmod(angles_.y, kTwoPi);
    angles_.z = std::fmod(angles_.z, kTwoPi);
}

void CubeScene::begin_drag(glm::vec2 pos)
{
    dragging_ = true;
    drag_origin_ = pos;
    drag_angles_ = {angles_.x, angles_.y};
}

void CubeScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    // 每 200 逻辑像素转 90°：拖动手感与窗口尺寸无关
    constexpr float kRadiansPerPixel = 1.5707963f / 200.0f;
    const glm::vec2 delta = pos - drag_origin_;
    angles_.y = drag_angles_.y - delta.x * kRadiansPerPixel;
    angles_.x = drag_angles_.x - delta.y * kRadiansPerPixel;
}

void CubeScene::reset()
{
    angles_ = {0.55f, 0.75f, 0.2f};
    spin_ = {0.9f, 1.25f, 0.55f};
    paused_ = false;
    dragging_ = false;
}

std::vector<ProjectedFace> CubeScene::visible_faces() const
{
    return project_cube(angles_, viewport_, distance_);
}

graphics::Scene3D CubeScene::build_scene3d() const
{
    graphics::Scene3D scene;
    scene.light_direction = kLightDir;
    if (mesh_ == graphics::kInvalidMesh) return scene;
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return scene;

    // 与 project_cube 完全一致的相机与姿态：CPU/GPU 两条路径才能逐像素对比
    const float aspect = viewport_.x / viewport_.y;
    scene.camera = graphics::Camera::perspective(45.0f, aspect, 0.1f, 100.0f);
    scene.camera.look_at({0.0f, 0.0f, distance_}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

    graphics::MeshDraw draw;
    draw.mesh = mesh_;
    draw.model = glm::rotate(glm::mat4(1.0f), angles_.z, glm::vec3{0.0f, 0.0f, 1.0f}) *
                 glm::rotate(glm::mat4(1.0f), angles_.y, glm::vec3{0.0f, 1.0f, 0.0f}) *
                 glm::rotate(glm::mat4(1.0f), angles_.x, glm::vec3{1.0f, 0.0f, 0.0f});
    draw.tint = {1.0f, 1.0f, 1.0f, 1.0f};
    scene.draws.push_back(draw);

    // 线框也走 3D 管线：line-list 拓扑 + 深度测试 被面挡住的棱会被自己剔掉
    if (wireframe_ && edges_ != graphics::kInvalidMesh) {
        scene.lines.push_back(graphics::MeshDraw{
            .mesh = edges_, .model = draw.model, .tint = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f)});
    }
    return scene;
}

void CubeScene::draw_wireframe(graphics::DrawList& list,
                               const std::vector<ProjectedFace>& faces) const
{
    // 棱只画可见面的外轮廓：不可见面的棱本来就被挡住 画出来会穿透
    // 对凸体来说「可见面的所有边」正好等于可见轮廓 + 可见的内部棱
    for (const ProjectedFace& face : faces) {
        for (int k = 0; k < 4; ++k) {
            const glm::vec2& a = face.point[static_cast<std::size_t>(k)];
            const glm::vec2& b = face.point[static_cast<std::size_t>((k + 1) % 4)];
            graphics::ShapeStyle edge_style = graphics::smooth_style();
            edge_style.stroke = {1.0f, 1.0f, 1.0f, 0.45f};
            edge_style.stroke_width = 1.5f;
            edge_style.cap = graphics::LineCap::Butt;
            graphics::draw_line(list, {a.x, a.y}, {b.x, b.y}, edge_style);
        }
    }
}

void CubeScene::draw_hud(graphics::DrawList& list) const
{
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const auto to_degrees = [](float radians) { return radians * 57.2957795f; };
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "rot  X %6.1f  Y %6.1f  Z %6.1f deg",
                  static_cast<double>(to_degrees(angles_.x)),
                  static_cast<double>(to_degrees(angles_.y)),
                  static_cast<double>(to_degrees(angles_.z)));
    const std::string rotation = buffer;

    std::snprintf(buffer, sizeof(buffer), "%.1f fps   %zu / %zu faces visible",
                  static_cast<double>(fps_), visible_faces().size(), face_count());
    const std::string stats = buffer;

    const std::string help =
        "Space pause   R reset   W wireframe   drag rotate   Esc quit";

    const glm::vec4 color = srgb_linear({0.80f, 0.85f, 0.92f, 1.0f});
    const glm::vec4 dim = srgb_linear({0.52f, 0.58f, 0.66f, 1.0f});
    const float line = atlas_->line_height(kHudSize);
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, rotation, color);
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.4f, kHudSize, stats, color);
    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, help, dim);
}

void CubeScene::append_to(graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;

    const std::vector<ProjectedFace> faces = visible_faces();

    // GPU 模式下实心面由 3D 管线画 这里只叠线框与 HUD
    if (!gpu_) {
        // 由远到近画实心面（ProjectedFace 已排序）
        for (const ProjectedFace& face : faces) {
            const glm::vec2& a = face.point[0];
            const glm::vec2& b = face.point[1];
            const glm::vec2& c = face.point[2];
            const glm::vec2& d = face.point[3];
            // 一个面拆两个三角形 顶点色相同所以不会看到接缝
            graphics::ShapeStyle face_style = graphics::smooth_style();
            face_style.fill = face.color;
            face_style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
            face_style.stroke_width = 0.0f;
            graphics::draw_triangle(list, {a.x, a.y}, {b.x, b.y}, {c.x, c.y}, face_style);
            graphics::draw_triangle(list, {a.x, a.y}, {c.x, c.y}, {d.x, d.y}, face_style);
        }
    }

    if (gpu_) {
        // GPU 模式下实心面与线框都由 3D 管线画 这里只叠 HUD
    } else if (wireframe_) {
        draw_wireframe(list, faces);
    }
    if (show_hud_) draw_hud(list);
}
} // namespace xcube
