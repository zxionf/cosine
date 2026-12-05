#include "model/scene.hpp"
#include "graphics/drawable.hpp"
#include "cosine/views/scene_view.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
using namespace xel;

std::size_t vertex_count(const graphics::DrawList& list)
{
    std::size_t total = 0;
    for (const auto& batch : list.batches()) total += batch.vertices.size();
    return total;
}

// 场景坐标系与视图坐标系对齐（画布 200×200、1:1）。
void identity_view(ui::SceneView& view, glm::vec2 size = {200.0f, 200.0f})
{
    view.set_canvas_size(size);
    view.set_zoom(1.0f);
    view.arrange({{0.0f, 0.0f}, {200.0f, 200.0f}});
}

const graphics::Vertex* vertex_with_color(const graphics::DrawList& list, glm::vec4 color)
{
    for (const auto& batch : list.batches()) {
        for (const auto& vertex : batch.vertices) {
            if (vertex.color == color) return &vertex;
        }
    }
    return nullptr;
}

std::size_t frame_vertex_count()
{
    scene::Scene empty;
    ui::SceneView view(&empty);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);
    return vertex_count(list);
}

void test_draws_shape()
{
    scene::Scene s;
    const auto n = s.create(scene::NodeType::Shape, "box");
    s.find(n)->size = {40.0f, 20.0f};
    s.find(n)->color = {1.0f, 0.0f, 0.0f, 1.0f};

    ui::SceneView view(&s);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);
    assert(vertex_with_color(list, {1.0f, 0.0f, 0.0f, 1.0f}) != nullptr);
}

void test_hidden_subtree_skipped()
{
    scene::Scene s;
    const auto parent = s.create(scene::NodeType::Group, "p");
    const auto child = s.create(scene::NodeType::Shape, "c");
    s.set_parent(child, parent);
    s.find(child)->size = {10.0f, 10.0f};
    s.find(parent)->visible = false;

    ui::SceneView view(&s);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);
    // 只剩画布框，没有节点几何。
    assert(vertex_count(list) == frame_vertex_count());
}

void test_parent_transform_accumulates()
{
    scene::Scene s;
    const auto parent = s.create(scene::NodeType::Group, "p");
    const auto child = s.create(scene::NodeType::Shape, "c");
    s.set_parent(child, parent);
    s.find(parent)->transform.position = {50.0f, 30.0f};
    s.find(child)->transform.position = {10.0f, 5.0f};
    s.find(child)->size = {20.0f, 20.0f};
    s.find(child)->color = {1.0f, 0.0f, 0.0f, 1.0f};

    ui::SceneView view(&s);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);

    const graphics::Vertex* batch = vertex_with_color(list, {1.0f, 0.0f, 0.0f, 1.0f});
    assert(batch != nullptr);
    // 父 (50,30) + 子 (10,5) = (60,35)。
    assert(std::fabs(batch[0].pos.x - 60.0f) < 1e-3f);
    assert(std::fabs(batch[0].pos.y - 35.0f) < 1e-3f);
}

void test_scale_accumulates()
{
    scene::Scene s;
    const auto parent = s.create(scene::NodeType::Group, "p");
    const auto child = s.create(scene::NodeType::Shape, "c");
    s.set_parent(child, parent);
    s.find(parent)->transform.scale = {2.0f, 2.0f};
    s.find(child)->size = {10.0f, 10.0f};
    s.find(child)->color = {1.0f, 0.0f, 0.0f, 1.0f};

    ui::SceneView view(&s);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);

    const graphics::Vertex* batch = vertex_with_color(list, {1.0f, 0.0f, 0.0f, 1.0f});
    assert(batch != nullptr);
    // 矩形宽 = 10 * 2 = 20：第 2 个顶点 x = 20。
    assert(std::fabs(batch[1].pos.x - 20.0f) < 1e-3f);
}

void test_empty_scene()
{
    scene::Scene s;
    ui::SceneView view(&s);
    identity_view(view);

    graphics::DrawList list;
    list.set_full_clip({0.0f, 0.0f, 800.0f, 600.0f});
    view.append_to(list);
    assert(vertex_count(list) == frame_vertex_count());
}

// fit：画布按 padding 完整可见，居中。
void test_fit_camera()
{
    scene::Scene s;
    ui::SceneView view(&s);
    view.set_canvas_size({200.0f, 100.0f});
    view.arrange({{0.0f, 0.0f}, {400.0f, 200.0f}});

    const float expected = std::min((400.0f - 32.0f) / 200.0f, (200.0f - 32.0f) / 100.0f);
    assert(std::fabs(view.zoom() - expected) < 1e-4f);

    const ui::Rect rect = view.canvas_rect();
    assert(std::fabs(rect.size.x - 200.0f * expected) < 1e-3f);
    assert(std::fabs(rect.size.y - 100.0f * expected) < 1e-3f);
    // 居中：左右/上下留白一致。
    assert(std::fabs(rect.pos.x - (400.0f - rect.size.x) * 0.5f) < 1e-3f);
    assert(std::fabs(rect.pos.y - (200.0f - rect.size.y) * 0.5f) < 1e-3f);
}

// 缩放锚点：光标下的场景点缩放后仍在光标下。
void test_zoom_at_keeps_anchor()
{
    scene::Scene s;
    ui::SceneView view(&s);
    identity_view(view);

    const glm::vec2 cursor{140.0f, 80.0f};
    const glm::vec2 before = view.view_to_scene(cursor);
    view.zoom_at(cursor, 2.0f);
    const glm::vec2 after = view.view_to_scene(cursor);
    assert(std::fabs(before.x - after.x) < 1e-3f);
    assert(std::fabs(before.y - after.y) < 1e-3f);
    assert(std::fabs(view.zoom() - 2.0f) < 1e-4f);
}

// 命中：重叠时取后绘制的子节点；空白返回 invalid；画布外的节点仍按视图坐标命中。
void test_pick_node()
{
    scene::Scene s;
    const auto bottom = s.create(scene::NodeType::Shape, "bottom");
    s.find(bottom)->size = {100.0f, 100.0f};
    const auto top = s.create(scene::NodeType::Shape, "top");
    s.find(top)->size = {20.0f, 20.0f};
    s.find(top)->transform.position = {10.0f, 10.0f};

    ui::SceneView view(&s);
    identity_view(view);

    assert(view.node_at({15.0f, 15.0f}) == top);
    assert(view.node_at({80.0f, 80.0f}) == bottom);
    assert(view.node_at({150.0f, 150.0f}) == scene::kInvalidNode);
}
} // namespace

int main()
{
    test_draws_shape();
    test_hidden_subtree_skipped();
    test_parent_transform_accumulates();
    test_scale_accumulates();
    test_empty_scene();
    test_fit_camera();
    test_zoom_at_keeps_anchor();
    test_pick_node();
    std::printf("test_ui_scene_view: all passed\n");
    return 0;
}
