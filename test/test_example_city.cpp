#include "city_build.hpp"

#include "graphics/camera.hpp"

#include <cmath>
#include <cstdio>

namespace
{
constexpr float kEps = 1e-3f;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

// 三角形几何法线必须与顶点法线同向 = 从外侧看逆时针
void check_winding(const xcity::gfx::Mesh& mesh, const char* what)
{
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const auto& a = mesh.vertices[mesh.indices[t + 0]];
        const auto& b = mesh.vertices[mesh.indices[t + 1]];
        const auto& c = mesh.vertices[mesh.indices[t + 2]];
        const glm::vec3 cross = glm::cross(b.pos - a.pos, c.pos - a.pos);
        if (glm::length(cross) > 1e-6f && glm::dot(cross, a.normal) > 0.0f) continue;
        std::fprintf(stderr, "FAIL: %s winding at triangle %zu\n", what, t / 3);
        ++g_failures;
        return;
    }
}

void test_plan_deterministic()
{
    xcity::CityParams params;
    const auto a = xcity::plan_city(params);
    const auto b = xcity::plan_city(params);
    check(a.size() == b.size(), "plan: same lot count");
    bool same = a.size() == b.size();
    for (std::size_t i = 0; same && i < a.size(); ++i) {
        same = a[i].floors == b[i].floors && a[i].center == b[i].center && a[i].half == b[i].half;
    }
    check(same, "plan: same seed gives the same city");

    params.seed += 977u;
    const auto c = xcity::plan_city(params);
    bool differ = false;
    for (std::size_t i = 0; i < std::min(a.size(), c.size()); ++i) {
        if (a[i].floors != c[i].floors) differ = true;
    }
    check(differ, "plan: new seed changes the skyline");
}

void test_plan_layout()
{
    xcity::CityParams params;
    const auto buildings = xcity::plan_city(params);
    check(buildings.size() == static_cast<std::size_t>(params.lots_x) * params.lots_z,
          "plan: one entry per lot");

    const float half_extent = xcity::city_extent(params) * 0.5f;
    int occupied = 0;
    for (const auto& b : buildings) {
        check(std::abs(b.center.x) + b.half <= half_extent + kEps, "plan: inside x extent");
        check(std::abs(b.center.y) + b.half <= half_extent + kEps, "plan: inside z extent");
        check(b.floors >= 0 && b.floors <= params.max_floors, "plan: floors in range");
        check(b.half <= params.lot_size * 0.5f + kEps, "plan: footprint fits the lot");
        if (b.floors > 0) ++occupied;
    }
    check(occupied > 0, "plan: city is not empty");
    check(occupied < static_cast<int>(buildings.size()), "plan: some lots stay empty");

    // 相邻地块之间必须有街道间隙：中心距 >= lot_size + street - 抖动余量
    const float pitch = params.lot_size + params.street;
    for (std::size_t i = 0; i + 1 < buildings.size(); ++i) {
        const glm::vec2 d = buildings[i + 1].center - buildings[i].center;
        const bool adjacent = std::abs(d.x) < pitch * 1.5f || std::abs(d.y) < pitch * 1.5f;
        if (!adjacent) continue;
        const bool separated = std::abs(d.x) >= pitch - kEps || std::abs(d.y) >= pitch - kEps;
        check(separated, "plan: lots sit on the pitch grid");
    }
}

void test_city_mesh()
{
    xcity::CityParams params;
    const auto buildings = xcity::plan_city(params);
    const auto mesh = xcity::make_city(params);

    int occupied = 0;
    int total_floors = 0;
    for (const auto& b : buildings) {
        if (b.floors <= 0) continue;
        ++occupied;
        total_floors += b.floors;
    }

    // 每栋楼: 4 墙面 + 1 屋顶 + 每层 4 条窗带
    const std::size_t quads = static_cast<std::size_t>(occupied) * 5u +
                              static_cast<std::size_t>(total_floors) * 4u;
    check(mesh.vertices.size() == quads * 4u, "mesh: one quad per wall/roof/window strip");
    check(mesh.indices.size() == quads * 6u, "mesh: two triangles per quad");
    check(mesh.valid(), "mesh: valid");
    check_winding(mesh, "city");

    glm::vec3 bounds_min{0.0f};
    glm::vec3 bounds_max{0.0f};
    mesh.bounds(bounds_min, bounds_max);
    const float half_extent = xcity::city_extent(params) * 0.5f;
    const float top = static_cast<float>(params.max_floors) * params.floor_height;
    check(bounds_min.y >= -kEps, "mesh: sits on the ground plane");
    check(bounds_max.y <= top + 0.05f, "mesh: no taller than max_floors");
    check(bounds_max.y > params.floor_height, "mesh: skyline reaches above one floor");
    check(std::abs(bounds_min.x) <= half_extent + 0.05f, "mesh: within x extent");
    check(std::abs(bounds_max.x) <= half_extent + 0.05f, "mesh: within x extent (max)");
    check(std::abs(bounds_min.z) <= half_extent + 0.05f, "mesh: within z extent");
    check(std::abs(bounds_max.z) <= half_extent + 0.05f, "mesh: within z extent (max)");

    // 所有法线只用六个轴方向（体素风格）
    bool axis_aligned = true;
    for (const auto& v : mesh.vertices) {
        const float sum = std::abs(v.normal.x) + std::abs(v.normal.y) + std::abs(v.normal.z);
        if (std::abs(sum - 1.0f) > kEps) axis_aligned = false;
    }
    check(axis_aligned, "mesh: axis-aligned voxel normals");
}

void test_empty_city()
{
    xcity::CityParams params;
    params.empty_chance = 10.0f; // 全部空地
    const auto mesh = xcity::make_city(params);
    check(mesh.vertices.empty() && mesh.indices.empty(), "empty city: no geometry");
    check(mesh.empty(), "empty city: mesh.empty()");
}

// 正交投影的契约：相机沿视线方向后退 不改变世界点的屏幕位置
void test_orthographic_depth_independent()
{
    using xel::graphics::Camera;
    Camera near_camera = Camera::orthographic(32.0f, 1.0f, 0.1f, 400.0f);
    near_camera.look_at({41.4f, 70.0f, 41.4f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    Camera far_camera = Camera::orthographic(32.0f, 1.0f, 0.1f, 400.0f);
    far_camera.look_at({83.0f, 140.0f, 83.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});

    const glm::vec4 world{3.0f, 2.0f, -5.0f, 1.0f};
    glm::vec4 a = near_camera.view_proj() * world;
    glm::vec4 b = far_camera.view_proj() * world;
    a /= a.w;
    b /= b.w;
    check(std::abs(a.x - b.x) < kEps && std::abs(a.y - b.y) < kEps,
          "ortho: screen position does not depend on eye distance");

    // 正交下 NDC z 落在 [-1,1]（深度被线性压到固定范围）
    check(a.z >= -1.0f - kEps && a.z <= 1.0f + kEps, "ortho: ndc z inside the frustum");
}
} // namespace

int main()
{
    test_plan_deterministic();
    test_plan_layout();
    test_city_mesh();
    test_empty_city();
    test_orthographic_depth_independent();

    if (g_failures > 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("example city tests passed\n");
    return 0;
}
