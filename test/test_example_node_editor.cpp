#include "graph.hpp"
#include "menu.hpp"
#include "node_canvas.hpp"

#include "events/event.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/context_menu.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{
using namespace xel;

constexpr int kLeft = 0;
constexpr int kRight = 1;
constexpr int kMiddle = 2;

bool near(float a, float b, float eps = 1.0e-3f) { return std::fabs(a - b) <= eps; }

// ── 图模型 ────────────────────────────────────────────────────────

void test_graph_add_and_defs()
{
    xnode::Graph graph;
    const int value = graph.add(xnode::NodeKind::Value, {10.0f, 20.0f});
    const int math = graph.add(xnode::NodeKind::Math, {30.0f, 40.0f});
    assert(value == 1);
    assert(math == 2);
    assert(graph.nodes.size() == 2);

    // 每个 kind 都有定义 且端口数量不为零
    for (const xnode::NodeKind kind : xnode::all_kinds()) {
        const xnode::NodeDef& def = xnode::node_def(kind);
        assert(def.kind == kind);
        assert(def.inputs.size() + def.outputs.size() > 0);
    }

    // 布局：高度随端口行数与附加区增长 端口在框内
    const xnode::NodeLayout layout = xnode::node_layout(*graph.find(math));
    assert(layout.height > layout.header);
    assert(layout.inputs.size() == 2);
    assert(layout.outputs.size() == 1);
    assert(near(layout.inputs[0].x, 0.0f));
    assert(near(layout.outputs[0].x, layout.width));
    assert(layout.inputs[1].y > layout.inputs[0].y);
    // 预览节点带预览板 比同端口数的运算节点高
    const int preview = graph.add(xnode::NodeKind::Preview, {});
    assert(xnode::node_layout(*graph.find(preview)).height > layout.height);
}

void test_graph_connect_type_check()
{
    xnode::Graph graph;
    const int value = graph.add(xnode::NodeKind::Value, {});
    const int rgb = graph.add(xnode::NodeKind::Rgb, {});
    const int mix = graph.add(xnode::NodeKind::Mix, {});

    assert(graph.connect(rgb, 0, mix, 0));  // Color → Color
    assert(graph.connect(value, 0, mix, 2)); // Float → Float
    // 类型不匹配：Float 不能进 Color 口
    assert(!graph.connect(value, 0, mix, 1));
    // 自连 / 越界 / 不存在的节点
    assert(!graph.connect(mix, 0, mix, 0));
    assert(!graph.connect(rgb, 5, mix, 0));
    assert(!graph.connect(rgb, 0, mix, 9));
    assert(!graph.connect(rgb, 0, 4242, 0));
    assert(graph.links.size() == 2);
}

void test_graph_single_link_per_input()
{
    xnode::Graph graph;
    const int rgb_a = graph.add(xnode::NodeKind::Rgb, {});
    const int rgb_b = graph.add(xnode::NodeKind::Rgb, {});
    const int mix = graph.add(xnode::NodeKind::Mix, {});

    assert(graph.connect(rgb_a, 0, mix, 0));
    assert(graph.connect(rgb_b, 0, mix, 0)); // 新连线顶掉旧的
    assert(graph.links.size() == 1);
    assert(graph.incoming(mix, 0) != nullptr);
    assert(graph.incoming(mix, 0)->from_node == rgb_b);

    graph.disconnect_input(mix, 0);
    assert(graph.links.empty());
    assert(graph.incoming(mix, 0) == nullptr);
}

void test_graph_remove_and_raise()
{
    xnode::Graph graph;
    const int a = graph.add(xnode::NodeKind::Rgb, {});
    const int b = graph.add(xnode::NodeKind::Mix, {});
    const int c = graph.add(xnode::NodeKind::Preview, {});
    assert(graph.connect(a, 0, b, 0));
    assert(graph.connect(b, 0, c, 0));

    // raise 把节点挪到末尾（绘制在最上层）
    graph.raise(a);
    assert(graph.nodes.back().id == a);
    graph.raise(a); // 已在末尾 是空操作
    assert(graph.nodes.back().id == a);

    // 删中间节点会把挂在它身上的线一起清掉
    assert(graph.remove(b));
    assert(graph.links.empty());
    assert(graph.nodes.size() == 2);
    assert(!graph.remove(b)); // 已经没了
    assert(graph.find(b) == nullptr);
}

void test_graph_evaluate()
{
    xnode::Graph graph;
    const int value = graph.add(xnode::NodeKind::Value, {});
    const int rgb = graph.add(xnode::NodeKind::Rgb, {});
    const int mix = graph.add(xnode::NodeKind::Mix, {});
    const int math = graph.add(xnode::NodeKind::Math, {});
    const int checker = graph.add(xnode::NodeKind::Checker, {});
    const int gradient = graph.add(xnode::NodeKind::Gradient, {});

    graph.find(value)->value = 0.25f;
    graph.find(rgb)->color = {0.2f, 0.4f, 0.6f, 1.0f};
    assert(near(xnode::evaluate_output(graph, value, 0, {}).x, 0.25f));
    const glm::vec4 color = xnode::evaluate_output(graph, rgb, 0, {});
    assert(near(color.x, 0.2f) && near(color.y, 0.4f) && near(color.z, 0.6f));

    // 渐变 / 棋盘 直接读 uv
    const glm::vec4 grad = xnode::evaluate_output(graph, gradient, 0, {0.75f, 0.25f});
    assert(near(grad.x, 0.75f) && near(grad.y, 0.25f));
    const float dark = xnode::evaluate_output(graph, checker, 0, {0.01f, 0.01f}).x;
    const float bright = xnode::evaluate_output(graph, checker, 0, {0.99f, 0.01f}).x;
    assert(dark < 0.3f && bright > 0.7f);

    // Mix：系数 0 → A  系数 1 → B  0.5 → 中间
    assert(graph.connect(gradient, 0, mix, 0));
    assert(graph.connect(rgb, 0, mix, 1));
    assert(graph.connect(value, 0, mix, 2));
    graph.find(value)->value = 0.0f;
    assert(near(xnode::evaluate_input(graph, mix, 0, {1.0f, 0.0f}).x, 1.0f));
    const glm::vec4 at_zero = xnode::evaluate_output(graph, mix, 0, {1.0f, 0.0f});
    assert(near(at_zero.x, 1.0f) && near(at_zero.y, 0.0f));
    graph.find(value)->value = 1.0f;
    const glm::vec4 at_one = xnode::evaluate_output(graph, mix, 0, {1.0f, 0.0f});
    assert(near(at_one.x, 0.2f) && near(at_one.y, 0.4f));
    graph.find(value)->value = 0.5f;
    const glm::vec4 at_half = xnode::evaluate_output(graph, mix, 0, {1.0f, 0.0f});
    assert(near(at_half.x, 0.6f) && near(at_half.y, 0.2f));

    // 未连线的输入 → 默认值
    xnode::Graph empty;
    const int lonely = empty.add(xnode::NodeKind::Math, {});
    assert(near(xnode::evaluate_input(empty, lonely, 0, {}).x, 0.5f));

    // 运算节点：A×B 为默认算子
    xnode::Graph ops;
    const int lhs = ops.add(xnode::NodeKind::Value, {});
    const int rhs = ops.add(xnode::NodeKind::Value, {});
    const int op = ops.add(xnode::NodeKind::Math, {});
    ops.find(lhs)->value = 3.0f;
    ops.find(rhs)->value = 4.0f;
    assert(ops.connect(lhs, 0, op, 0));
    assert(ops.connect(rhs, 0, op, 1));
    assert(near(xnode::evaluate_output(ops, op, 0, {}).x, 12.0f));
    ops.find(op)->value = 0.0f; // A + B
    assert(near(xnode::evaluate_output(ops, op, 0, {}).x, 7.0f));
    ops.find(op)->value = 1.0f; // A - B
    assert(near(xnode::evaluate_output(ops, op, 0, {}).x, -1.0f));
    ops.find(op)->value = 3.0f; // A ÷ B
    assert(near(xnode::evaluate_output(ops, op, 0, {}).x, 0.75f));
    ops.find(rhs)->value = 0.0f; // 除零不出 inf
    assert(near(xnode::evaluate_output(ops, op, 0, {}).x, 0.0f));
}

void test_graph_cycle_terminates()
{
    xnode::Graph graph;
    const int a = graph.add(xnode::NodeKind::Math, {});
    const int b = graph.add(xnode::NodeKind::Math, {});
    assert(graph.connect(a, 0, b, 0));
    assert(graph.connect(b, 0, a, 0)); // 成环 求值必须能退出

    const glm::vec4 value = xnode::evaluate_output(graph, a, 0, {});
    // 环上返回洋红报警 而不是死循环
    assert(value.x > 0.7f && value.z > 0.7f && value.y < 0.4f);
}

// ── 画布交互 ──────────────────────────────────────────────────────

struct Fixture
{
    xnode::Graph graph;
    xnode::NodeCanvas* canvas = nullptr;
    std::unique_ptr<ui::UISystem> system;

    Fixture()
    {
        auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 1000.0f, 700.0f);
        auto widget = std::make_unique<xnode::NodeCanvas>(graph);
        canvas = widget.get();
        canvas->set_fill(true, true);
        root->add(std::move(widget));
        system = std::make_unique<ui::UISystem>(std::move(root));
        system->tick();
    }

    // 默认 scale=1 offset=0 世界坐标即窗口坐标
    void mouse(event::InputEvent::Type type, glm::vec2 pos, int button = kLeft)
    {
        event::InputEvent e;
        e.type = type;
        e.mouse_pos = pos;
        e.mouse_button = button;
        system->dispatch(e);
    }
    void press(glm::vec2 pos, int button = kLeft)
    {
        mouse(event::InputEvent::Type::MouseButtonDown, pos, button);
    }
    void release(glm::vec2 pos, int button = kLeft)
    {
        mouse(event::InputEvent::Type::MouseButtonUp, pos, button);
    }
    void move(glm::vec2 pos) { mouse(event::InputEvent::Type::MouseMove, pos); }
    void drag(glm::vec2 from, glm::vec2 to, int button = kLeft)
    {
        press(from, button);
        move((from + to) * 0.5f);
        move(to);
        release(to, button);
    }
    void scroll(glm::vec2 pos, float delta)
    {
        event::InputEvent e;
        e.type = event::InputEvent::Type::MouseScroll;
        e.mouse_pos = pos;
        e.scroll_delta = delta;
        system->dispatch(e);
    }
    void key(event::KeyCode code, event::Modifier mods = event::Modifier::None)
    {
        event::InputEvent e;
        e.type = event::InputEvent::Type::KeyDown;
        e.key = code;
        e.mods = mods;
        system->dispatch(e);
    }

    // 节点某个端口在窗口里的位置
    glm::vec2 input_pos(int node_id, int socket) const
    {
        const xnode::Node* node = graph.find(node_id);
        assert(node != nullptr);
        return canvas->to_view(node->pos + xnode::node_layout(*node).inputs[static_cast<std::size_t>(socket)]);
    }
    glm::vec2 output_pos(int node_id, int socket) const
    {
        const xnode::Node* node = graph.find(node_id);
        assert(node != nullptr);
        return canvas->to_view(node->pos + xnode::node_layout(*node).outputs[static_cast<std::size_t>(socket)]);
    }
    // 节点头部里一个安全点（不会落在端口上）
    glm::vec2 node_head(int node_id) const
    {
        const xnode::Node* node = graph.find(node_id);
        assert(node != nullptr);
        return canvas->to_view(node->pos + glm::vec2{40.0f, 12.0f});
    }
};

void test_canvas_drag_node()
{
    Fixture f;
    const int rgb = f.graph.add(xnode::NodeKind::Rgb, {200.0f, 200.0f});

    f.drag(f.node_head(rgb), f.node_head(rgb) + glm::vec2{120.0f, 60.0f});
    const xnode::Node* node = f.graph.find(rgb);
    assert(near(node->pos.x, 320.0f));
    assert(near(node->pos.y, 260.0f));
    // 拖动会选中并提到最上层
    assert(f.canvas->is_selected(rgb));
    assert(f.graph.nodes.back().id == rgb);
}

void test_canvas_drag_creates_link()
{
    Fixture f;
    const int gradient = f.graph.add(xnode::NodeKind::Gradient, {100.0f, 100.0f});
    const int mix = f.graph.add(xnode::NodeKind::Mix, {400.0f, 100.0f});

    f.drag(f.output_pos(gradient, 0), f.input_pos(mix, 0));
    assert(f.graph.links.size() == 1);
    assert(f.graph.incoming(mix, 0) != nullptr);
    assert(f.graph.incoming(mix, 0)->from_node == gradient);

    // 松手在空白处 → 不产生连线
    const int rgb = f.graph.add(xnode::NodeKind::Rgb, {100.0f, 400.0f});
    f.drag(f.output_pos(rgb, 0), {900.0f, 650.0f});
    assert(f.graph.links.size() == 1);
}

void test_canvas_detach_and_rewire()
{
    Fixture f;
    const int gradient = f.graph.add(xnode::NodeKind::Gradient, {100.0f, 100.0f});
    const int rgb = f.graph.add(xnode::NodeKind::Rgb, {100.0f, 260.0f});
    const int preview = f.graph.add(xnode::NodeKind::Preview, {400.0f, 100.0f});
    const int mix = f.graph.add(xnode::NodeKind::Mix, {400.0f, 320.0f});
    assert(f.graph.connect(gradient, 0, preview, 0));

    // 从已连线的输入口拖出 → 按下就摘掉 松在另一个输入口上就等于改接
    f.press(f.input_pos(preview, 0));
    assert(f.graph.links.empty());
    f.move({300.0f, 200.0f});
    f.release(f.input_pos(mix, 1));
    assert(f.graph.links.size() == 1);
    assert(f.graph.incoming(mix, 1)->from_node == gradient);
    assert(f.graph.incoming(preview, 0) == nullptr);

    // 拖到空白松手 → 旧的线保持断开
    f.press(f.input_pos(mix, 1));
    assert(f.graph.links.empty());
    f.move({700.0f, 600.0f});
    f.release({700.0f, 600.0f});
    assert(f.graph.links.empty());

    // 反方向：从空输入口拖到输出口
    f.drag(f.input_pos(mix, 1), f.output_pos(rgb, 0));
    assert(f.graph.links.size() == 1);
    assert(f.graph.incoming(mix, 1)->from_node == rgb);
}

void test_canvas_box_select()
{
    Fixture f;
    const int a = f.graph.add(xnode::NodeKind::Value, {100.0f, 100.0f});
    const int b = f.graph.add(xnode::NodeKind::Rgb, {120.0f, 300.0f});
    const int outside = f.graph.add(xnode::NodeKind::Rgb, {700.0f, 500.0f});

    f.drag({40.0f, 40.0f}, {360.0f, 380.0f});
    assert(f.canvas->is_selected(a));
    assert(f.canvas->is_selected(b));
    assert(!f.canvas->is_selected(outside));

    // 空白单击（没有移动）清空选择
    f.drag({800.0f, 620.0f}, {800.5f, 620.0f});
    assert(f.canvas->selection().empty());
}

void test_canvas_scroll_zoom_anchored()
{
    Fixture f;
    f.graph.add(xnode::NodeKind::Rgb, {200.0f, 200.0f});

    const glm::vec2 cursor{300.0f, 250.0f};
    const glm::vec2 world_before = f.canvas->to_world(cursor);
    f.scroll(cursor, 1.0f);
    assert(f.canvas->scale() > 1.0f);
    const glm::vec2 world_after = f.canvas->to_world(cursor);
    // 光标下的世界点保持不动
    assert(near(world_before.x, world_after.x));
    assert(near(world_before.y, world_after.y));

    // 缩小有下限 / 放大有上限
    for (int i = 0; i < 60; ++i) f.scroll(cursor, 1.0f);
    assert(f.canvas->scale() <= 2.5f + 1.0e-4f);
    for (int i = 0; i < 120; ++i) f.scroll(cursor, -1.0f);
    assert(f.canvas->scale() >= 0.35f - 1.0e-4f);
}

void test_canvas_pan_middle_button()
{
    Fixture f;
    const glm::vec2 before = f.canvas->offset();
    f.drag({500.0f, 400.0f}, {560.0f, 430.0f}, kMiddle);
    const glm::vec2 after = f.canvas->offset();
    assert(near(after.x - before.x, 60.0f));
    assert(near(after.y - before.y, 30.0f));
}

void test_canvas_delete_selection()
{
    Fixture f;
    const int a = f.graph.add(xnode::NodeKind::Gradient, {100.0f, 100.0f});
    const int b = f.graph.add(xnode::NodeKind::Preview, {400.0f, 100.0f});
    assert(f.graph.connect(a, 0, b, 0));

    f.press(f.node_head(a));
    f.release(f.node_head(a));
    f.key(event::KeyCode::Delete);
    assert(f.graph.nodes.size() == 1);
    assert(f.graph.find(a) == nullptr);
    assert(f.graph.links.empty()); // 挂在被删节点上的线一起没了
}

void test_canvas_context_menu_reports_hit()
{
    Fixture f;
    const int rgb = f.graph.add(xnode::NodeKind::Rgb, {200.0f, 200.0f});

    glm::vec2 reported_pos{0.0f, 0.0f};
    int reported_node = -99;
    int calls = 0;
    f.canvas->set_on_context_menu([&](glm::vec2 view_pos, int node_id) {
        reported_pos = view_pos;
        reported_node = node_id;
        ++calls;
    });

    // 点在节点上 → 报节点 id
    f.press(f.node_head(rgb), kRight);
    f.release(f.node_head(rgb), kRight);
    assert(calls == 1);
    assert(reported_node == rgb);
    assert(near(reported_pos.x, f.node_head(rgb).x));

    // 点在空白 → 报 -1
    f.press({850.0f, 620.0f}, kRight);
    f.release({850.0f, 620.0f}, kRight);
    assert(calls == 2);
    assert(reported_node == -1);
}

void test_canvas_menu_wiring()
{
    // 右键菜单：画布上报位置与命中 菜单宿主接收请求
    xnode::Graph graph;
    const int rgb = graph.add(xnode::NodeKind::Rgb, {100.0f, 100.0f});

    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 800.0f, 600.0f);
    ui::UIRoot* root_ptr = root.get();
    auto widget = std::make_unique<xnode::NodeCanvas>(graph);
    xnode::NodeCanvas* canvas = widget.get();
    canvas->set_fill(true, true);
    root->add(std::move(widget));
    auto system = std::make_unique<ui::UISystem>(std::move(root));
    ui::ContextMenu* menu = ui::ContextMenu::attach(*root_ptr, *system);
    xnode::install_graph_menu(*canvas, *menu);
    system->tick();

    auto click = [&](glm::vec2 pos, int button) {
        for (const auto type : {event::InputEvent::Type::MouseButtonDown,
                                event::InputEvent::Type::MouseButtonUp}) {
            event::InputEvent e;
            e.type = type;
            e.mouse_pos = pos;
            e.mouse_button = button;
            system->dispatch(e);
        }
        system->tick();
    };

    click({600.0f, 500.0f}, kRight);
    assert(menu->is_open());
    assert(menu->source() == canvas);
    assert(near(menu->anchor().x, 600.0f) && near(menu->anchor().y, 500.0f));

    // 再右键节点：菜单原地重开 同样上报来源
    click({140.0f, 112.0f}, kRight);
    assert(menu->is_open());
    assert(menu->source() == canvas);
    (void)rgb;
}

void test_canvas_to_world_roundtrip()
{
    Fixture f;
    f.canvas->frame_all();
    const glm::vec2 world{123.5f, 456.5f};
    const glm::vec2 back = f.canvas->to_world(f.canvas->to_view(world));
    assert(near(back.x, world.x) && near(back.y, world.y));
}
} // namespace

int main()
{
    test_graph_add_and_defs();
    test_graph_connect_type_check();
    test_graph_single_link_per_input();
    test_graph_remove_and_raise();
    test_graph_evaluate();
    test_graph_cycle_terminates();

    test_canvas_drag_node();
    test_canvas_drag_creates_link();
    test_canvas_detach_and_rewire();
    test_canvas_box_select();
    test_canvas_scroll_zoom_anchored();
    test_canvas_pan_middle_button();
    test_canvas_delete_selection();
    test_canvas_context_menu_reports_hit();
    test_canvas_menu_wiring();
    test_canvas_to_world_roundtrip();

    std::cout << "node_editor tests passed\n";
    return 0;
}
