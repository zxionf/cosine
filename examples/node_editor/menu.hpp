#pragma once

#include "node_canvas.hpp"

#include "ui/widgets/composites/context_menu.hpp"

#include <vector>
#include <utility>

namespace xnode
{
// 把右键菜单装到画布上：命中节点时先给删除项 后面是各类型节点的添加项
// 位置换算（视图 → 世界）在这里做 画布只上报「在哪儿右键」
inline void install_graph_menu(NodeCanvas& canvas, xel::ui::ContextMenu& menu)
{
    // 菜单在打开状态下被再次右键（遮罩上）只需要新位置 命中的节点现算
    auto open_at = [&canvas, &menu](glm::vec2 view_pos) {
        const int node_id = canvas.node_at(view_pos);
        const glm::vec2 world = canvas.to_world(view_pos);
        std::vector<xel::ui::MenuItem> items;

        if (node_id >= 0) {
            items.push_back(xel::ui::MenuItem::make("删除节点", [&canvas, node_id] {
                canvas.graph().remove(node_id);
            }));
            items.push_back(xel::ui::MenuItem::separator_item());
        }
        for (const NodeKind kind : all_kinds()) {
            const NodeDef& def = node_def(kind);
            items.push_back(xel::ui::MenuItem::make(def.title, [&canvas, kind, world] {
                Graph& graph = canvas.graph();
                const int id = graph.add(kind, world);
                // 以光标为中心落下 而不是左上角
                if (Node* node = graph.find(id)) {
                    const NodeLayout layout = node_layout(*node);
                    node->pos = world - glm::vec2{layout.width * 0.5f, layout.header * 0.5f};
                }
                canvas.set_selection({id});
            }));
        }

        xel::ui::ContextMenuRequest request;
        request.items = std::move(items);
        request.pos = view_pos;
        request.source = &canvas;
        return menu.open(std::move(request));
    };

    canvas.set_on_context_menu([open_at](glm::vec2 view_pos, int) { open_at(view_pos); });
    menu.set_factory([open_at](glm::vec2 view_pos) { return open_at(view_pos); });
}
} // namespace xnode
