#pragma once

#include "graph.hpp"

#include "ui/node.hpp"

#include <functional>
#include <vector>
#include <utility>

namespace xnode
{
// 节点编辑画布：绘制 + 全部交互
//
// 世界坐标（节点的 pos）与视图坐标（控件内的逻辑像素）只用 to_view / to_world 换算
//
// 交互（对齐 Blender 的手感）：
//   左键拖节点   移动（Shift 点选追加/取消）
//   左键拖插口   拉连线；从已有连线的输入口拖出等于摘下来重接
//   左键拖空白   框选
//   中键拖       平移
//   滚轮         以光标为锚点缩放
//   右键         （由宿主弹菜单）画布上报位置 + 命中的节点
//   Delete      删掉选中节点
//   Home / F     把所有节点框进视口
class NodeCanvas final : public xel::ui::Node
{
public:
    explicit NodeCanvas(Graph& graph);

    xel::ui::NodeRole semantics_role() const override { return xel::ui::NodeRole::Custom; }
    bool focusable() const override { return true; }

    Graph& graph() { return *graph_; }
    const Graph& graph() const { return *graph_; }

    // ── 视图变换 ──
    float scale() const { return scale_; }
    glm::vec2 offset() const { return offset_; }
    glm::vec2 to_view(glm::vec2 world) const { return world * scale_ + offset_; }
    glm::vec2 to_world(glm::vec2 view) const { return (view - offset_) / scale_; }
    void frame_all();
    void reset_view();

    // ── 选中 / 命中 ──
    const std::vector<int>& selection() const { return selection_; }
    bool is_selected(int id) const;
    void set_selection(std::vector<int> ids);
    // 插口命中（屏幕半径内最近的一个）
    struct SocketRef
    {
        int node = -1;
        int socket = 0;
        bool output = false;
        bool valid() const { return node >= 0; }
    };
    SocketRef socket_at(glm::vec2 view_pos) const;
    int node_at(glm::vec2 view_pos) const;

    // 右键：上报视图坐标与命中的节点 id（-1 表示空白）
    using ContextMenuHandler = std::function<void(glm::vec2 view_pos, int node_id)>;
    void set_on_context_menu(ContextMenuHandler handler) { on_context_menu_ = std::move(handler); }

    void paint(xel::ui::PaintContext& ctx) const override;
    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_key_down(xel::event::KeyCode key, xel::event::Modifier mods) override;
    bool on_right_click(glm::vec2 pos) override;
    xel::ui::CursorShape cursor_at(glm::vec2 pos) const override;

private:
    enum class Drag
    {
        None,
        Move,
        Link,
        Pan,
        Box,
    };

    struct MoveOrigin
    {
        int node = 0;
        glm::vec2 pos{0.0f};
    };

    bool modifiers_shift() const;
    void draw_grid(xel::graphics::DrawList& list, const xel::ui::Theme& theme) const;
    void draw_link(xel::graphics::DrawList& list, glm::vec2 from, glm::vec2 to,
                   glm::vec4 color) const;
    void draw_node(xel::ui::PaintContext& ctx, const xnode::Node& node) const;
    void draw_hud(xel::ui::PaintContext& ctx) const;

    Graph* graph_ = nullptr;

    float scale_ = 1.0f;
    glm::vec2 offset_{0.0f, 0.0f};

    std::vector<int> selection_;
    Drag drag_ = Drag::None;
    glm::vec2 drag_start_view_{0.0f, 0.0f};
    glm::vec2 cursor_view_{0.0f, 0.0f};
    glm::vec2 pan_start_offset_{0.0f, 0.0f};
    std::vector<MoveOrigin> move_origins_;
    SocketRef link_from_{};
    bool link_to_input_ = false; // 拖拽方向：从输入口往输出口拉（摘下来重接）
    bool pointer_inside_ = false;

    ContextMenuHandler on_context_menu_;
};
} // namespace xnode
