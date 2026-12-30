#include "app/context_menu_builder.hpp"
#include "app/editor.hpp"
#include "app/shell.hpp"
#include "document/document.hpp"
#include "panels/preview_panel.hpp"
#include "panels/scene_panel.hpp"
#include "panels/timeline_panel.hpp"
#include "ui/widgets/composites/context_menu.hpp"
#include "views/scene_view.hpp"
#include "views/timeline_view.hpp"

#include <string>
#include <utility>
#include <vector>

namespace xel::editor
{
// 右键菜单的接线与内容组装
//
// 分工：视图只上报「谁在哪儿被右键」（ui 层不认识 MenuItem）
//       这里按 ActionMap 组装内容（label / shortcut / enabled 只有一份来源）
//       动作本身仍在 Editor::build_actions / 各面板里 菜单只是另一个入口

namespace
{
// path 是每个祖先在兄弟中的索引：按序下钻即可得到节点 id
scene::NodeId node_from_path(const scene::Scene& scene, const std::vector<int>& path)
{
    const scene::Node* node = scene.find(scene.root());
    for (const int index : path) {
        if (node == nullptr || index < 0 || index >= static_cast<int>(node->children.size())) {
            return scene::kInvalidNode;
        }
        node = scene.find(node->children[static_cast<std::size_t>(index)]);
    }
    return node != nullptr ? node->id : scene::kInvalidNode;
}
} // namespace

std::vector<ui::MenuItem> Editor::scene_menu(scene::NodeId node)
{
    ContextMenuBuilder builder(actions_);
    if (node != scene::kInvalidNode) {
        builder.action("edit.copy");
        builder.action("edit.duplicate");
        builder.action("edit.rename");
        builder.action("edit.delete");
        builder.separator();
        builder.action("node.hide");
        builder.action("node.lock");
        builder.action("node.bring_forward");
        builder.action("node.send_backward");
        builder.action("node.layer_up");
        builder.action("node.layer_down");
        builder.action("node.group");
        builder.action("node.unparent");
        builder.separator();
    }
    // 结构动作永远可用：右键空白处就是「往这里加东西」的入口
    builder.action("node.add_shape");
    builder.action("node.add_group");
    builder.action("node.add_text");
    return builder.take();
}

std::vector<ui::MenuItem> Editor::preview_menu(scene::NodeId node)
{
    ContextMenuBuilder builder(actions_);
    if (node != scene::kInvalidNode) {
        document_.select(node);
        builder.action("edit.copy");
        builder.action("edit.duplicate");
        builder.action("edit.delete");
        builder.action("edit.rename");
        builder.separator();
        builder.action("node.hide");
        builder.action("node.lock");
        builder.separator();
    }
    builder.action("node.add_shape");
    builder.action("node.add_text");
    return builder.take();
}

std::vector<ui::MenuItem> Editor::timeline_menu(bool on_key, std::size_t selected_keys)
{
    ContextMenuBuilder builder(actions_);
    // 时间轴的上文是「关键帧」而不是场景节点：不提供 rename/delete node
    if (on_key && selected_keys > 0) {
        builder.raw(ui::MenuItem::make("Copy Selected Keys", [this] {
            shell_->timeline().copy_selected_keys();
        }));
        const std::string label =
            selected_keys > 1 ? "Delete Selected Keys" : "Delete Key";
        builder.raw(ui::MenuItem::make(label, [this] {
            shell_->timeline().delete_selected_keys();
        }, "Delete"));
        builder.separator();
    }
    builder.raw(ui::MenuItem::make("Paste Keys at Playhead", [this] {
        shell_->timeline().paste_keys();
    }));
    builder.separator();
    builder.action("play.toggle");
    builder.action("play.reset");
    return builder.take();
}

void Editor::bind_context_menus()
{
    if (context_menu_ == nullptr || shell_ == nullptr) return;

    // 场景树：路径是稳定标识（行号会随展开/折叠变化）
    shell_->scene_panel().view().set_on_context_menu(
        [this](const std::vector<int>& path, glm::vec2 pos) {
            const scene::NodeId node = path.empty()
                ? scene::kInvalidNode
                : node_from_path(document_.scene(), path);
            if (node != scene::kInvalidNode) document_.select(node);

            ui::ContextMenuRequest request;
            request.items = scene_menu(node);
            request.pos = pos;
            request.source = &shell_->scene_panel().view();
            context_menu_->open(std::move(request));
        });

    // 预览画布：命中的节点（空白处只给「添加」）
    shell_->preview().view().set_on_context_menu(
        [this](scene::NodeId node, glm::vec2 pos) {
            ui::ContextMenuRequest request;
            request.items = preview_menu(node);
            request.pos = pos;
            request.source = &shell_->preview().view();
            context_menu_->open(std::move(request));
        });

    // 时间轴：删除关键帧 / 播放控制
    shell_->timeline().view().set_on_context_menu(
        [this](glm::vec2 pos, bool on_key, std::size_t selected_keys) {
            ui::ContextMenuRequest request;
            request.items = timeline_menu(on_key, selected_keys);
            request.pos = pos;
            request.source = &shell_->timeline().view();
            context_menu_->open(std::move(request));
        });
}
} // namespace xel::editor
