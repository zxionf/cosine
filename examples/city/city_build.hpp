#pragma once

#include "graphics/color.hpp"
#include "graphics/mesh.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <cstddef>

// 程序化体素小城：每个地块一栋楼 只生成暴露的墙面与屋顶 合并成一个网格
// 绕序统一为「从外侧看逆时针」——3D 管线配的是 front_face = eCounterClockwise
namespace xcity
{
namespace gfx = xel::graphics;

struct CityParams
{
    int lots_x = 9;
    int lots_z = 9;
    float lot_size = 3.0f;   // 单栋占地边长
    float street = 1.0f;     // 街宽
    int max_floors = 7;
    float floor_height = 1.0f;
    float empty_chance = 0.14f; // 空地（广场）的比例
    std::uint32_t seed = 20240u;
};

// 城市占地面积（正方形边长）
inline float city_extent(const CityParams& p)
{
    return static_cast<float>(p.lots_x) * (p.lot_size + p.street) - p.street;
}

// 一栋楼：xz 中心 + 占地半边长 + 层数（0 表示空地）
struct Building
{
    glm::vec2 center{0.0f};
    float half = 0.0f;
    int floors = 0;
};

inline float hash01(int x, int z, std::uint32_t seed)
{
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
}

// 规划：越靠市中心楼越高（天际线）
inline std::vector<Building> plan_city(const CityParams& params)
{
    std::vector<Building> buildings;
    if (params.lots_x <= 0 || params.lots_z <= 0) return buildings;

    const float pitch = params.lot_size + params.street;
    const float total_x = city_extent(params);
    const float total_z = static_cast<float>(params.lots_z) * pitch - params.street;
    const float half_diagonal = 0.5f * std::max(total_x, total_z);

    buildings.reserve(static_cast<std::size_t>(params.lots_x) * params.lots_z);
    for (int iz = 0; iz < params.lots_z; ++iz) {
        for (int ix = 0; ix < params.lots_x; ++ix) {
            Building building;
            building.center = {static_cast<float>(ix) * pitch + params.lot_size * 0.5f -
                                   total_x * 0.5f,
                                static_cast<float>(iz) * pitch + params.lot_size * 0.5f -
                                   total_z * 0.5f};
            building.half = params.lot_size * 0.5f *
                            (0.80f + 0.20f * hash01(ix, iz, params.seed + 131u));

            const float roll = hash01(ix, iz, params.seed);
            if (roll < params.empty_chance) {
                building.floors = 0; // 空地
            } else {
                // 离中心越近越高 再叠一个随机高度 → 中心摩天楼 外围低层
                const float distance = glm::length(building.center) / std::max(half_diagonal, 1e-3f);
                const float downtown = std::clamp(1.0f - distance * 1.1f, 0.0f, 1.0f);
                const float roll_height = hash01(ix, iz, params.seed + 7919u);
                const float height = 0.10f + downtown * 0.55f + roll_height * 0.35f;
                building.floors = std::clamp(
                    static_cast<int>(height * static_cast<float>(params.max_floors) + 0.5f), 1,
                    params.max_floors);
            }
            buildings.push_back(building);
        }
    }
    return buildings;
}

namespace detail
{
// p0..p3 从外侧看逆时针
inline void add_quad(gfx::Mesh& mesh, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3,
                     glm::vec3 normal, glm::vec4 color)
{
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    const auto push = [&](glm::vec3 pos, glm::vec2 uv) {
        mesh.vertices.push_back(gfx::MeshVertex{
            .pos = pos, .normal = normal, .color = color, .uv = uv});
    };
    push(p0, {0.0f, 0.0f});
    push(p1, {1.0f, 0.0f});
    push(p2, {1.0f, 1.0f});
    push(p3, {0.0f, 1.0f});
    mesh.indices.insert(mesh.indices.end(),
                        {base, base + 1, base + 2, base, base + 2, base + 3});
}

// 一栋楼：四面墙 + 屋顶 + 每层一圈窗带
inline void add_building(gfx::Mesh& mesh, const Building& b, float floor_height, float max_floors)
{
    const float x0 = b.center.x - b.half;
    const float x1 = b.center.x + b.half;
    const float z0 = b.center.y - b.half;
    const float z1 = b.center.y + b.half;
    const float top = static_cast<float>(b.floors) * floor_height;

    // 高度决定材质色：低层暖色石材 → 高层冷色玻璃
    const float t = std::clamp(static_cast<float>(b.floors) / std::max(max_floors, 1.0f), 0.0f, 1.0f);
    const glm::vec4 stone = gfx::srgb_to_linear({0.78f, 0.62f, 0.46f, 1.0f});
    const glm::vec4 glass = gfx::srgb_to_linear({0.44f, 0.62f, 0.82f, 1.0f});
    const glm::vec4 wall = glm::mix(stone, glass, t);
    const glm::vec4 roof = wall * 0.62f;
    const glm::vec4 window = gfx::srgb_to_linear(
        {0.86f, 0.93f, 1.0f, 1.0f}); // 窗带：比墙面亮 像亮着灯

    const glm::vec3 n_pos_z{0.0f, 0.0f, 1.0f};
    const glm::vec3 n_neg_z{0.0f, 0.0f, -1.0f};
    const glm::vec3 n_pos_x{1.0f, 0.0f, 0.0f};
    const glm::vec3 n_neg_x{-1.0f, 0.0f, 0.0f};

    // 四面墙
    add_quad(mesh, {x0, 0.0f, z1}, {x1, 0.0f, z1}, {x1, top, z1}, {x0, top, z1}, n_pos_z, wall);
    add_quad(mesh, {x1, 0.0f, z0}, {x0, 0.0f, z0}, {x0, top, z0}, {x1, top, z0}, n_neg_z, wall);
    add_quad(mesh, {x1, 0.0f, z1}, {x1, 0.0f, z0}, {x1, top, z0}, {x1, top, z1}, n_pos_x, wall);
    add_quad(mesh, {x0, 0.0f, z0}, {x0, 0.0f, z1}, {x0, top, z1}, {x0, top, z0}, n_neg_x, wall);

    // 屋顶
    add_quad(mesh, {x0, top, z0}, {x0, top, z1}, {x1, top, z1}, {x1, top, z0},
             {0.0f, 1.0f, 0.0f}, roof);

    // 窗带：每层一圈 向外抬 0.03 避开与墙面的深度打架
    const float inset = b.half * 0.26f;
    const float lift = 0.03f;
    for (int floor = 0; floor < b.floors; ++floor) {
        const float y0 = static_cast<float>(floor) * floor_height + floor_height * 0.28f;
        const float y1 = static_cast<float>(floor) * floor_height + floor_height * 0.72f;
        add_quad(mesh, {x0 + inset, y0, z1 + lift}, {x1 - inset, y0, z1 + lift},
                 {x1 - inset, y1, z1 + lift}, {x0 + inset, y1, z1 + lift}, n_pos_z, window);
        add_quad(mesh, {x1 - inset, y0, z0 - lift}, {x0 + inset, y0, z0 - lift},
                 {x0 + inset, y1, z0 - lift}, {x1 - inset, y1, z0 - lift}, n_neg_z, window);
        add_quad(mesh, {x1 + lift, y0, z1 - inset}, {x1 + lift, y0, z0 + inset},
                 {x1 + lift, y1, z0 + inset}, {x1 + lift, y1, z1 - inset}, n_pos_x, window);
        add_quad(mesh, {x0 - lift, y0, z0 + inset}, {x0 - lift, y0, z1 - inset},
                 {x0 - lift, y1, z1 - inset}, {x0 - lift, y1, z0 + inset}, n_neg_x, window);
    }
}
} // namespace detail

// 整座城合并成一个网格：一次 draw call
inline gfx::Mesh make_city(const CityParams& params)
{
    gfx::Mesh mesh;
    const std::vector<Building> buildings = plan_city(params);
    for (const Building& building : buildings) {
        if (building.floors <= 0) continue;
        detail::add_building(mesh, building, params.floor_height,
                             static_cast<float>(params.max_floors));
    }
    return mesh;
}
} // namespace xcity
