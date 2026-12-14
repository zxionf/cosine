#include "geometry.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace
{
constexpr float kEps = 1e-4f;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

// 三角形 (v1-v0) x (v2-v0) 必须与顶点法线同向 = 从外侧看逆时针
void check_winding(const xscene::gfx::Mesh& mesh, const char* what)
{
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const auto& a = mesh.vertices[mesh.indices[t + 0]];
        const auto& b = mesh.vertices[mesh.indices[t + 1]];
        const auto& c = mesh.vertices[mesh.indices[t + 2]];
        const glm::vec3 e1 = b.pos - a.pos;
        const glm::vec3 e2 = c.pos - a.pos;
        const glm::vec3 cross = glm::cross(e1, e2);
        // 极点处必然出现共线三角形 用相对面积剔除 不算错
        if (glm::length(cross) < 1e-5f * std::max(glm::length(e1) * glm::length(e2), 1.0f)) continue;
        if (glm::dot(cross, a.normal) > 0.0f) continue;
        std::fprintf(stderr, "FAIL: %s winding at triangle %zu\n", what, t / 3);
        ++g_failures;
        return;
    }
}

// 闭合性：按位置焊接后 每条有向边必须恰好出现一次 且反向边也存在
// （极点/经线缝上有重复索引 但位置重合 焊接后才能正确判定）
// 少了任何一列/一圈的面 或三角形绕序不一致 都会在这里被抓到
void check_closed(const xscene::gfx::Mesh& mesh, const char* what)
{
    struct Key
    {
        long x = 0;
        long y = 0;
        long z = 0;
        bool operator<(const Key& other) const
        {
            if (x != other.x) return x < other.x;
            if (y != other.y) return y < other.y;
            return z < other.z;
        }
    };
    std::map<Key, std::uint32_t> weld;
    std::vector<std::uint32_t> ids(mesh.vertices.size(), 0);
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const glm::vec3& p = mesh.vertices[i].pos;
        const Key key{std::lround(p.x * 10000.0f), std::lround(p.y * 10000.0f),
                      std::lround(p.z * 10000.0f)};
        const auto [it, inserted] = weld.try_emplace(key, static_cast<std::uint32_t>(weld.size()));
        ids[i] = it->second;
    }

    std::set<std::uint64_t> directed;
    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const std::uint32_t v[3] = {ids[mesh.indices[t]], ids[mesh.indices[t + 1]],
                                    ids[mesh.indices[t + 2]]};
        if (v[0] == v[1] || v[1] == v[2] || v[2] == v[0]) continue; // 极点退化
        for (int k = 0; k < 3; ++k) {
            const std::uint64_t key =
                (static_cast<std::uint64_t>(v[k]) << 32) | v[(k + 1) % 3];
            if (!directed.insert(key).second) {
                std::fprintf(stderr, "FAIL: %s has a duplicated directed edge (winding)\n", what);
                ++g_failures;
                return;
            }
        }
    }

    for (const std::uint64_t key : directed) {
        const std::uint64_t opposite = (key << 32) | (key >> 32);
        if (directed.count(opposite) != 0) continue;
        std::fprintf(stderr, "FAIL: %s is not closed (missing opposite edge)\n", what);
        ++g_failures;
        return;
    }
    check(true, what);
}

void test_sphere()
{
    const xscene::gfx::Mesh sphere = xscene::make_sphere(2.0f, 24, 12, glm::vec4(1.0f));
    check(sphere.valid(), "sphere is valid");
    check_winding(sphere, "sphere");
    check_closed(sphere, "sphere is watertight");

    for (const auto& vertex : sphere.vertices) {
        if (std::fabs(glm::length(vertex.pos) - 2.0f) > 1e-3f) {
            check(false, "sphere vertices sit on the radius");
            return;
        }
        if (std::fabs(glm::length(vertex.normal) - 1.0f) > 1e-3f) {
            check(false, "sphere normals are unit length");
            return;
        }
    }
    check(true, "sphere radius and normals");
}

void test_torus()
{
    constexpr float kMajor = 3.0f;
    constexpr float kMinor = 0.75f;
    const xscene::gfx::Mesh torus = xscene::make_torus(kMajor, kMinor, 32, 16, glm::vec4(1.0f));
    check(torus.valid(), "torus is valid");
    check_winding(torus, "torus");
    check_closed(torus, "torus is watertight");

    for (const auto& vertex : torus.vertices) {
        // 到环心圆的距离必须等于管半径
        const float ring = std::sqrt(vertex.pos.x * vertex.pos.x + vertex.pos.z * vertex.pos.z);
        const float dx = ring - kMajor;
        const float dy = vertex.pos.y;
        if (std::fabs(std::sqrt(dx * dx + dy * dy) - kMinor) > 1e-3f) {
            check(false, "torus vertices sit on the tube");
            return;
        }
    }
    check(true, "torus tube radius");
}

void test_capsule()
{
    constexpr float kRadius = 1.0f;
    constexpr float kHeight = 4.0f;
    const xscene::gfx::Mesh capsule = xscene::make_capsule(kRadius, kHeight, 24, 8, glm::vec4(1.0f));
    check(capsule.valid(), "capsule is valid");
    check_winding(capsule, "capsule");
    check_closed(capsule, "capsule is watertight");

    glm::vec3 min{};
    glm::vec3 max{};
    capsule.bounds(min, max);
    const float expected = kHeight * 0.5f + kRadius;
    check(std::fabs(max.y - expected) < 1e-3f, "capsule top is height/2 + radius");
    check(std::fabs(min.y + expected) < 1e-3f, "capsule bottom is -height/2 - radius");
    check(std::fabs(max.x - kRadius) < 1e-3f, "capsule waist radius");
}

void test_grid_lines()
{
    const xscene::gfx::Mesh grid = xscene::make_grid_lines(10.0f, 2.0f, glm::vec4(1.0f));
    check(grid.valid(), "grid is valid");
    check(grid.indices.size() % 2 == 0, "grid indices are line pairs");
    // (2 * 5 + 1) 条线 * 2 个方向
    check(grid.indices.size() == 11u * 2u * 2u, "grid has the expected segment count");
    for (const auto& vertex : grid.vertices) {
        if (std::fabs(vertex.pos.y) > kEps) {
            check(false, "grid lies on the y = 0 plane");
            return;
        }
    }
    check(true, "grid is flat");
}

void test_heightmap()
{
    const auto heights = xscene::make_heightmap(24, 24, 5, 7u);
    check(heights.size() == 24u * 24u, "heightmap has one value per column");
    bool any_positive = false;
    for (const float h : heights) {
        check(h >= 0.0f && h <= 5.0f, "heightmap stays within range");
        any_positive = any_positive || h > 0.0f;
    }
    check(any_positive, "heightmap is not flat");

    const auto again = xscene::make_heightmap(24, 24, 5, 7u);
    check(heights == again, "heightmap is deterministic");
}

void test_voxel_terrain()
{
    const int width = 3;
    const int depth = 3;
    std::vector<float> heights(static_cast<std::size_t>(width) * depth, 0.0f);
    // 中间一列高 2 格 其余 1 格
    for (int i = 0; i < width * depth; ++i) heights[static_cast<std::size_t>(i)] = 1.0f;
    heights[static_cast<std::size_t>(1) * width + 1] = 2.0f;

    const xscene::gfx::Mesh terrain =
        xscene::make_voxel_terrain(heights, width, depth, 1.0f, glm::vec4(0.2f, 0.5f, 0.2f, 1.0f),
                                   glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));
    check(terrain.valid(), "terrain is valid");
    check_winding(terrain, "terrain");

    // 9 个顶面 + 中心列 4 个侧面 + 边界向外 12 个侧面
    check(terrain.indices.size() / 6 == 25u, "terrain emits only exposed faces");

    glm::vec3 min{};
    glm::vec3 max{};
    terrain.bounds(min, max);
    // 边界侧面从 y = 0 开始 所以底部是 0；3 格 * 1.0 边长 → ±1.5
    check(std::max(std::fabs(min.y), std::fabs(max.y - 2.0f)) < kEps,
          "terrain height matches the heightmap");
    check(std::max(std::fabs(max.x - 1.5f), std::fabs(max.z - 1.5f)) < kEps,
          "terrain is centered on the origin");

    // 全零高度图不产生任何几何
    const std::vector<float> flat(9, 0.0f);
    const xscene::gfx::Mesh empty = xscene::make_voxel_terrain(
        flat, 3, 3, 1.0f, glm::vec4(1.0f), glm::vec4(1.0f));
    check(empty.vertices.empty(), "flat terrain emits nothing");
}

void test_srgb_linear()
{
    const glm::vec4 linear = xscene::srgb_linear({1.0f, 0.0f, 0.5f, 1.0f});
    check(std::fabs(linear.r - 1.0f) < kEps, "white stays white");
    check(std::fabs(linear.g) < kEps, "black stays black");
    check(linear.b < 0.5f, "mid grey becomes darker in linear space");
    check(std::fabs(linear.a - 1.0f) < kEps, "alpha is untouched");
}
} // namespace

int main()
{
    test_sphere();
    test_torus();
    test_capsule();
    test_grid_lines();
    test_heightmap();
    test_voxel_terrain();
    test_srgb_linear();

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("scene3d geometry tests passed\n");
    return 0;
}
