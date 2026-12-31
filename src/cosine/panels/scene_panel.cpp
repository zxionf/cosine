#include "scene_panel.hpp"

#include "document/document.hpp"
#include "shell/metrics.hpp"
#include "views/panel_header.hpp"
#include "views/preview_pane.hpp"

#include <functional>
#include <utility>

namespace xel::editor
{
namespace
{
constexpr float kTreeWidth = 280.0f;
}

ScenePanel::ScenePanel(Document& document) : document_(&document)
{
    auto tree = std::make_unique<ui::TreeView>(kTreeWidth, 300.0f);
    tree_ = tree.get();
    tree_->set_row_height(24.0f);
    tree_->set_min_size({160.0f, 160.0f});
    tree_->set_max_size({1.0e6f, 1.0e6f});
    tree_->set_on_select([this](const std::vector<int>& path) { on_select(path); });
    tree_->set_striped(false);

    auto pane = std::make_unique<PreviewPane>(std::move(tree), nullptr, 0.0f);
    auto header = std::make_unique<PanelHeader>("Scene", metrics::kPanelHeaderHeight);
    pane->set_header(std::move(header), metrics::kPanelHeaderHeight);
    owned_ = std::move(pane);

    document_->on_structure_changed([this] {
        refresh();
        sync_selection();
    });
    document_->on_selection_changed([this] { sync_selection(); });

    refresh();
    sync_selection();
}
ScenePanel::~ScenePanel() = default;

std::vector<ui::TreeNode> ScenePanel::build_nodes() const
{
    std::function<ui::TreeNode(scene::NodeId)> build = [this, &build](scene::NodeId id) {
        ui::TreeNode node;
        const scene::Node* source = document_->scene().find(id);
        if (source == nullptr) {
            node.title = "?";
            return node;
        }
        node.title = source->name.empty() ? ("node " + std::to_string(id)) : source->name;
        node.hidden = !source->visible;
        node.locked = source->locked;
        node.muted = id == document_->scene().root();
        node.expanded = true;
        for (const scene::NodeId child : source->children) {
            node.children.push_back(build(child));
        }
        return node;
    };

    std::vector<ui::TreeNode> roots;
    const scene::NodeId root = document_->scene().root();
    if (root != scene::kInvalidNode) roots.push_back(build(root));
    return roots;
}

void ScenePanel::refresh()
{
    if (tree_ == nullptr) return;
    tree_->set_roots(build_nodes());
}

void ScenePanel::sync_selection()
{
    if (tree_ == nullptr) return;
    const std::vector<int> path = document_->path_of(document_->selected());
    if (path.empty()) {
        tree_->clear_selection();
        return;
    }
    // 通知关闭：路径本来就来自 Document 再回调会原地打转
    tree_->set_selected_path(path, false);
}

scene::NodeId ScenePanel::node_from_path(const std::vector<int>& path) const
{
    if (path.empty()) return scene::kInvalidNode;
    scene::NodeId id = document_->scene().root();
    if (id == scene::kInvalidNode) return scene::kInvalidNode;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const scene::Node* node = document_->scene().find(id);
        if (node == nullptr) return scene::kInvalidNode;
        const auto index = static_cast<std::size_t>(path[i]);
        if (index >= node->children.size()) return scene::kInvalidNode;
        id = node->children[index];
    }
    return id;
}

void ScenePanel::on_select(const std::vector<int>& path)
{
    document_->select(node_from_path(path));
}
} // namespace xel::editor
