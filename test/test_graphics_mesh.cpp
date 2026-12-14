#include "graphics/drawable.hpp"
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"

#include <cmath>
#include <cstdio>

using namespace xel;

namespace
{
constexpr float kEps = 1e-5f;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

bool near(float a, float b)
{
    return std::fabs(a - b) < kEps;
}

bool near_vec(glm::vec3 a, glm::vec3 b)
{
    return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z);
}

// 由外侧看逆时针：三角形 (v1-v0) x (v2-v0) 必须与面法线同向
void test_box_winding_matches_outward_normal()
{
    const graphics::Mesh box = graphics::make_box(glm::vec3(1.0f));
    check(box.valid(), "box is valid");

    for (std::size_t t = 0; t < box.indices.size(); t += 3) {
        const auto& a = box.vertices[box.indices[t + 0]];
        const auto& b = box.vertices[box.indices[t + 1]];
        const auto& c = box.vertices[box.indices[t + 2]];
        const glm::vec3 n = glm::cross(b.pos - a.pos, c.pos - a.pos);
        check(glm::dot(n, a.normal) > 0.0f, "triangle winding is counter-clockwise from outside");
    }
}

void test_box_topology()
{
    const graphics::Mesh box = graphics::make_box(glm::vec3(2.0f, 3.0f, 4.0f));
    check(box.vertices.size() == 24, "box has 24 vertices (hard normals)");
    check(box.indices.size() == 36, "box has 36 indices");
    check(box.triangle_count() == 12, "box has 12 triangles");

    for (const auto& vertex : box.vertices) {
        check(near(glm::length(vertex.normal), 1.0f), "normal is unit length");
        // 每面法线是轴对齐的：只有一个分量非零
        const int nonzero = (std::fabs(vertex.normal.x) > kEps ? 1 : 0) +
                            (std::fabs(vertex.normal.y) > kEps ? 1 : 0) +
                            (std::fabs(vertex.normal.z) > kEps ? 1 : 0);
        check(nonzero == 1, "box normal is axis aligned");
        check(near(std::fabs(vertex.pos.x), 2.0f) || near(std::fabs(vertex.pos.y), 3.0f) ||
                  near(std::fabs(vertex.pos.z), 4.0f),
              "vertex lies on a box face");
    }
}

void test_box_faces_span_full_extents()
{
    // 每个面的 4 个顶点必须在面内两个轴上分别取到 -h 与 +h
    // 这条能拓出一条棱长为 2h 而不是 h 的错误
    const glm::vec3 h(1.5f, 2.0f, 3.0f);
    const graphics::Mesh box = graphics::make_box(h);
    for (std::size_t f = 0; f < 6; ++f) {
        const glm::vec3 n = box.vertices[f * 4].normal;
        for (int axis = 0; axis < 3; ++axis) {
            if (n[axis] != 0.0f) continue;
            bool min_seen = false;
            bool max_seen = false;
            for (std::size_t v = 0; v < 4; ++v) {
                const float value = box.vertices[f * 4 + v].pos[axis];
                if (near(value, -h[axis])) min_seen = true;
                if (near(value, h[axis])) max_seen = true;
            }
            check(min_seen && max_seen, "face spans the full extent on both in-plane axes");
        }
    }
}

void test_box_edges_topology()
{
    const graphics::Mesh edges = graphics::make_box_edges(glm::vec3(1.0f, 2.0f, 3.0f));
    check(edges.valid(), "box edges mesh is valid");
    check(edges.vertices.size() == 8, "box edges has 8 corners");
    check(edges.indices.size() == 24, "box edges has 12 edges");
    check(edges.indices.size() % 2 == 0, "line-list index count is even");

    // 每条棱的两个端点只在一个轴上不同 且该轴的差值是两倍半边长
    const glm::vec3 h(1.0f, 2.0f, 3.0f);
    int differing_axes = 0;
    for (std::size_t i = 0; i < edges.indices.size(); i += 2) {
        const glm::vec3 a = edges.vertices[edges.indices[i]].pos;
        const glm::vec3 b = edges.vertices[edges.indices[i + 1]].pos;
        int diff = 0;
        for (int axis = 0; axis < 3; ++axis) {
            if (near(a[axis], b[axis])) continue;
            ++diff;
            check(near(std::abs(a[axis] - b[axis]), 2.0f * h[axis]),
                  "edge spans the full extent on its axis");
        }
        if (diff == 1) ++differing_axes;
    }
    check(differing_axes == 12, "every edge differs on exactly one axis");
}

void test_box_bounds()
{
    const graphics::Mesh box = graphics::make_box(glm::vec3(1.5f, 2.0f, 0.5f));
    glm::vec3 min{};
    glm::vec3 max{};
    box.bounds(min, max);
    check(near_vec(min, glm::vec3(-1.5f, -2.0f, -0.5f)), "box min bounds");
    check(near_vec(max, glm::vec3(1.5f, 2.0f, 0.5f)), "box max bounds");
}

void test_negative_extents_are_absolute()
{
    const graphics::Mesh box = graphics::make_box(glm::vec3(-1.0f));
    glm::vec3 min{};
    glm::vec3 max{};
    box.bounds(min, max);
    check(near_vec(min, glm::vec3(-1.0f)) && near_vec(max, glm::vec3(1.0f)),
          "negative half extents are taken as absolute");
}

void test_valid_rejects_bad_meshes()
{
    graphics::Mesh empty;
    check(!empty.valid(), "empty mesh is invalid");

    graphics::Mesh bad_index;
    bad_index.vertices.resize(3);
    bad_index.indices = {0, 1, 5};
    check(!bad_index.valid(), "out-of-range index is invalid");

    // 拓扑由管线决定 所以 2 个索引的线段是合法的
    graphics::Mesh line_list;
    line_list.vertices.resize(2);
    line_list.indices = {0, 1};
    check(line_list.valid(), "line-list mesh with 2 indices is valid");

    graphics::Mesh good;
    good.vertices.resize(3);
    good.indices = {0, 1, 2};
    check(good.valid(), "minimal mesh is valid");
}

void test_empty_bounds_are_zero()
{
    graphics::Mesh empty;
    glm::vec3 min{1.0f};
    glm::vec3 max{1.0f};
    empty.bounds(min, max);
    check(near_vec(min, glm::vec3(0.0f)) && near_vec(max, glm::vec3(0.0f)),
          "empty mesh bounds are zero");
}

void test_mesh_vertex_gpu_layout()
{
    // 与 vertex_layout.hpp 的 attribute offset 契约一致
    check(sizeof(graphics::MeshVertex) == 48, "MeshVertex is 48 bytes");
    check(offsetof(graphics::MeshVertex, pos) == 0, "pos at 0");
    check(offsetof(graphics::MeshVertex, normal) == 12, "normal at 12");
    check(offsetof(graphics::MeshVertex, color) == 24, "color at 24");
    check(offsetof(graphics::MeshVertex, uv) == 40, "uv at 40");
}
// 3D 批与 UI 批共存：UI 批不能把前面的 3D 批“复用完”覆盖掉
// （窗口路径就是这个顺序：draw_scene3d 先 然后 draw(ui) 后）
void test_3d_batch_survives_following_ui_batch()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 200.0f, 200.0f});

    constexpr std::uint32_t kScenePipeline = 7;
    constexpr std::uint32_t kMesh = 3;
    list.set_pipeline(kScenePipeline);
    list.set_mesh(kMesh);
    list.batch().push.set(graphics::ScenePush{});

    // 恢复默认状态后追加 UI 内容
    list.set_pipeline(graphics::kDefaultPipeline);
    list.set_mesh(~0u);
    list.reset_clip();
    list.batch().add_vertex({1.0f, 2.0f}, {1.0f, 1.0f, 1.0f, 1.0f});

    check(list.batches().size() == 2, "3D batch and UI batch stay separate");
    if (list.batches().size() != 2) return;
    check(list.batches()[0].mesh == kMesh, "3D batch keeps its mesh");
    check(list.batches()[0].pipeline == kScenePipeline, "3D batch keeps its pipeline");
    check(list.batches()[1].mesh == ~0u, "UI batch is a normal batch");
    check(list.batches()[1].pipeline == graphics::kDefaultPipeline, "UI batch uses the default pipeline");
    check(list.batches()[1].vertices.size() == 1, "UI batch keeps its vertex");
}

// 同一个网格的多个实例必须各自一个批：否则后一个实例的 model 会盖掉前一个
void test_same_mesh_instances_stay_separate()
{
    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 200.0f, 200.0f});
    list.set_pipeline(3);

    for (int i = 0; i < 3; ++i) {
        list.set_mesh(9); // 三个实例共用 mesh 9
        list.batch().push.set(graphics::ScenePush{.model = glm::mat4(1.0f)});
    }

    check(list.batches().size() == 3, "each mesh instance gets its own batch");
    for (const auto& batch : list.batches()) {
        check(batch.mesh == 9, "mesh instance batch keeps the mesh id");
        check(batch.push.size == sizeof(graphics::ScenePush), "mesh instance batch keeps its push");
    }
}

} // namespace

int main()
{
    test_box_winding_matches_outward_normal();
    test_box_faces_span_full_extents();
    test_box_edges_topology();
    test_box_topology();
    test_box_bounds();
    test_negative_extents_are_absolute();
    test_valid_rejects_bad_meshes();
    test_empty_bounds_are_zero();
    test_mesh_vertex_gpu_layout();
    test_3d_batch_survives_following_ui_batch();
    test_same_mesh_instances_stay_separate();

    if (g_failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("graphics mesh tests passed\n");
    return 0;
}
