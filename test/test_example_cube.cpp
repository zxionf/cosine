// cube 的纯逻辑测试：三轴旋转、投影、背面剔除、深度排序
// 不需要窗口 / GPU / 字体图集

#include "cube.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
constexpr float kEps = 1.0e-4f;

bool near(float a, float b, float eps = kEps)
{
    return std::fabs(a - b) <= eps;
}

// 多边形有向面积：正 = 屏幕坐标下顺时针（y 轴向下）
float signed_area(const xcube::ProjectedFace& face)
{
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const glm::vec2& a = face.point[static_cast<std::size_t>(i)];
        const glm::vec2& b = face.point[static_cast<std::size_t>((i + 1) % 4)];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum * 0.5f;
}

void test_topology()
{
    const auto& corners = xcube::cube_corners();
    assert(corners.size() == 8);
    for (const auto& c : corners) {
        assert(near(std::fabs(c.x), 1.0f));
        assert(near(std::fabs(c.y), 1.0f));
        assert(near(std::fabs(c.z), 1.0f));
    }

    const auto& faces = xcube::cube_faces();
    assert(faces.size() == 6);
    // 每个面的 4 个角点都不重复 且法线是坐标轴单位向量
    for (const auto& face : faces) {
        for (int i = 0; i < 4; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                assert(face.corner[static_cast<std::size_t>(i)]
                       != face.corner[static_cast<std::size_t>(j)]);
            }
        }
        const glm::vec3 n = face.normal;
        assert(near(std::fabs(n.x) + std::fabs(n.y) + std::fabs(n.z), 1.0f));
    }

    assert(xcube::cube_edges().size() == 12);
    std::printf("topology ok\n");
}

// 背面剔除的精确判据：模型矩阵为 Rz·Ry·Rx 时
// 三个面对的法线在视图空间的 z 分量为
//   ±Z : ±cosθx·cosθy
//   ±X : ∓sinθy
//   ±Y : ±sinθx·cosθy
// 每一对里恰好一个可见（除非该分量为 0：edge-on 退化时两个都剔掉）
// 所以可见面数 = 三个分量中非零的个数
// 这条公式同时锁住了「三轴旋转的合成顺序」算错了就对不上
int expected_visible(float ax, float ay)
{
    constexpr float kZero = 1.0e-6f;
    const float cx = std::cos(ax), cy = std::cos(ay), sx = std::sin(ax), sy = std::sin(ay);
    int count = 0;
    if (std::fabs(cx * cy) > kZero) ++count;
    if (std::fabs(sy) > kZero) ++count;
    if (std::fabs(sx * cy) > kZero) ++count;
    return count;
}

void test_backface_culling()
{
    const glm::vec2 viewport{800.0f, 600.0f};
    int checked = 0;
    for (float x = -3.1f; x < 3.1f; x += 0.37f) {
        for (float y = -3.1f; y < 3.1f; y += 0.41f) {
            for (float z = 0.0f; z < 3.0f; z += 0.53f) {
                const auto faces = xcube::project_cube({x, y, z}, viewport);
                // z 轴自转不改变哪些面朝向相机
                assert(static_cast<int>(faces.size()) == expected_visible(x, y));
                assert(!faces.empty());
                ++checked;
            }
        }
    }
    assert(checked > 300);

    // 三轴都不为 0 的「一般位置」必为 3 面（凸体的经典结果）
    for (float x = 0.2f; x < 3.0f; x += 0.31f) {
        for (float y = 0.2f; y < 1.5f; y += 0.29f) {
            const auto faces = xcube::project_cube({x, y, 0.7f}, viewport);
            assert(faces.size() == 3);
        }
    }    std::printf("backface culling ok (%d orientations)\n", checked);
}

// 排序必须是由远到近（视图空间 z 升序，越负越远）
void test_depth_order()
{
    const glm::vec2 viewport{800.0f, 600.0f};
    const auto faces = xcube::project_cube({0.55f, 0.75f, 0.2f}, viewport);
    assert(faces.size() >= 2);
    for (std::size_t i = 1; i < faces.size(); ++i) {
        assert(faces[i - 1].depth <= faces[i].depth + kEps);
    }
    std::printf("depth order ok\n");
}

// 投影结果必须落在视口内的合理范围 且不是退化多边形
void test_projection_sane()
{
    const glm::vec2 viewport{800.0f, 600.0f};
    const auto faces = xcube::project_cube({0.4f, 0.9f, 0.6f}, viewport);
    assert(!faces.empty());

    for (const auto& face : faces) {
        for (const auto& p : face.point) {
            assert(std::isfinite(p.x) && std::isfinite(p.y));
            // 立方体在视口中央 不应该跑到视口外
            assert(p.x > -viewport.x && p.x < viewport.x * 2.0f);
            assert(p.y > -viewport.y && p.y < viewport.y * 2.0f);
        }
        // 有向面积不为 0：说明四个点不共线、顺序没乱
        assert(std::fabs(signed_area(face)) > 1.0f);
    }

    // 立方体投影后总面积应该占据视口的可观部分（不是退化成一条线）
    float total = 0.0f;
    for (const auto& face : faces) total += std::fabs(signed_area(face));
    assert(total > viewport.x * viewport.y * 0.05f);
    std::printf("projection sane ok (coverage %.1f%%)\n",
                static_cast<double>(total / (viewport.x * viewport.y) * 100.0f));
}

// 绕单轴旋转 180° 应该让原来的可见面变成背面
void test_rotation_changes_facing()
{
    const glm::vec2 viewport{800.0f, 600.0f};
    const auto a = xcube::project_cube({0.0f, 0.0f, 0.0f}, viewport);
    const auto b = xcube::project_cube({0.0f, 3.14159265f, 0.0f}, viewport);
    assert(!a.empty() && !b.empty());

    // 两种姿态下可见面的平均亮度不同（不同面被照亮）
    const auto mean_shade = [](const std::vector<xcube::ProjectedFace>& faces) {
        float sum = 0.0f;
        for (const auto& f : faces) sum += f.color.r + f.color.g + f.color.b;
        return sum / (static_cast<float>(faces.size()) * 3.0f);
    };
    assert(std::fabs(mean_shade(a) - mean_shade(b)) > 1.0e-3f);
    std::printf("rotation changes facing ok\n");
}

// 视口高度为 0 时不能崩也不能返回垃圾
void test_degenerate_viewport()
{
    assert(xcube::project_cube({0.3f, 0.3f, 0.3f}, {0.0f, 0.0f}).empty());
    assert(xcube::project_cube({0.3f, 0.3f, 0.3f}, {100.0f, 0.0f}).empty());
    assert(xcube::project_cube({0.3f, 0.3f, 0.3f}, {1.0f, 1.0f}).empty());
    std::printf("degenerate viewport ok\n");
}

// scene 的自转/暂停/拖动语义
void test_scene_state()
{
    xcube::CubeScene scene;
    scene.set_viewport({640.0f, 480.0f});
    const glm::vec3 start = scene.angles();

    scene.advance(0.5f);
    assert(!near(scene.angles().x, start.x));
    assert(!near(scene.angles().y, start.y));
    assert(!near(scene.angles().z, start.z));

    scene.set_paused(true);
    const glm::vec3 frozen = scene.angles();
    scene.advance(1.0f);
    assert(near(scene.angles().x, frozen.x));
    assert(near(scene.angles().y, frozen.y));
    assert(near(scene.angles().z, frozen.z));

    scene.set_paused(false);
    scene.begin_drag({100.0f, 100.0f});
    const glm::vec3 before_drag = scene.angles();
    scene.drag_to({200.0f, 150.0f});
    assert(!near(scene.angles().x, before_drag.x));
    assert(!near(scene.angles().y, before_drag.y));
    // 拖动期间自转暂停 避免"边拖边转"抢角度
    const glm::vec3 dragged = scene.angles();
    scene.advance(1.0f);
    assert(near(scene.angles().x, dragged.x));
    scene.end_drag();
    scene.advance(1.0f);
    assert(!near(scene.angles().x, dragged.x));

    scene.reset();
    assert(scene.visible_faces().size() >= 2);
    std::printf("scene state ok\n");
}

// 顶点色是线性空间的（与主题 / 预乘混合同一口径）
void test_srgb_linear()
{
    const glm::vec4 white = xcube::srgb_linear({1.0f, 1.0f, 1.0f, 1.0f});
    assert(near(white.r, 1.0f) && near(white.g, 1.0f) && near(white.b, 1.0f));

    const glm::vec4 black = xcube::srgb_linear({0.0f, 0.0f, 0.0f, 1.0f});
    assert(near(black.r, 0.0f) && near(black.g, 0.0f) && near(black.b, 0.0f));

    // 中灰必须变小（线性值 < sRGB 直觉值）
    const glm::vec4 mid = xcube::srgb_linear({0.5f, 0.5f, 0.5f, 1.0f});
    assert(mid.r > 0.0f && mid.r < 0.5f);
    assert(near(mid.r, mid.g) && near(mid.g, mid.b));
    std::printf("srgb linear ok\n");
}
} // namespace

int main()
{
    test_topology();
    test_backface_culling();
    test_depth_order();
    test_projection_sane();
    test_rotation_changes_facing();
    test_degenerate_viewport();
    test_scene_state();
    test_srgb_linear();
    std::printf("test_example_cube: all passed\n");
    return 0;
}
