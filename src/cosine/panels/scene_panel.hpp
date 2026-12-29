#pragma once

#include "model/scene.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <memory>
#include <vector>
#include <utility>

namespace xel::editor
{
class Document;

// 场景树面板：只读 Document 订阅结构/选中变化
class ScenePanel
{
public:
    explicit ScenePanel(Document& document);
    ~ScenePanel();

    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }
    ui::Node* widget() const { return tree_; }
    ui::TreeView& view() { return *tree_; }

    // 用当前场景重建树（保留选中路径由订阅方恢复）
    void refresh();

private:
    std::vector<ui::TreeNode> build_nodes() const;
    scene::NodeId node_from_path(const std::vector<int>& path) const;
    void on_select(const std::vector<int>& path);
    void sync_selection();

    Document* document_ = nullptr;
    std::unique_ptr<ui::Node> owned_;
    ui::TreeView* tree_ = nullptr;
};
} // namespace xel::editor
