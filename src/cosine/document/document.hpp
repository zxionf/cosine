#pragma once

#include "model/command.hpp"
#include "model/player.hpp"
#include "model/project.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace xel::editor
{
// 编辑器文档：项目数据 + 播放器 + 撤销栈 + 选择。
//
// 唯一真值：面板只读并订阅变更，不再各自保存选中副本。
// 变更分三类，订阅方按需选择：
//   model      数据变了（编辑、撤销、播放采样）
//   structure  树结构变了（增删节点、重命名、载入）——场景树需要重建
//   selection  选中节点变了
class Document
{
public:
    using Hook = std::function<void()>;

    Document();
    ~Document();

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    model::Project& project() { return project_; }
    const model::Project& project() const { return project_; }
    scene::Scene& scene() { return project_.scene; }
    const scene::Scene& scene() const { return project_.scene; }
    model::Timeline& timeline() { return project_.timeline; }
    const model::Timeline& timeline() const { return project_.timeline; }
    model::Player& player() { return *player_; }
    const model::Player& player() const { return *player_; }

    // 撤销：命令统一从这里入栈，保证 dirty 与通知一致。
    bool push(std::unique_ptr<model::Command> command);
    bool undo();
    bool redo();
    bool can_undo() const { return stack_.can_undo(); }
    bool can_redo() const { return stack_.can_redo(); }
    const model::CommandStack& stack() const { return stack_; }

    // 选中（唯一真值）。
    scene::NodeId selected() const { return selected_; }
    void select(scene::NodeId id);
    // 节点在场景树里的路径（root 恒为 0）；找不到返回空。
    std::vector<int> path_of(scene::NodeId id) const;

    // 演示项目里的卡片节点；空项目为 kInvalidNode。
    scene::NodeId demo_card() const { return demo_card_; }

    // 画布尺寸（场景坐标）：预览与导出的内容区域。
    glm::vec2 canvas_size() const { return project_.settings.canvas; }
    void set_canvas_size(glm::vec2 size);

    // 项目设置（画布 / 导出）：属于文档，随 .cosine 保存。
    model::ProjectSettings& project_settings();
    const model::ProjectSettings& project_settings() const;
    void set_project_settings(model::ProjectSettings settings);

    // 文件状态。
    const std::string& path() const { return path_; }
    void set_path(std::string path) { path_ = std::move(path); notify(model_hooks_); }
    bool dirty() const { return dirty_; }
    void mark_saved() { dirty_ = false; notify(model_hooks_); }
    std::string display_name() const;

    // 生命周期：空项目 / 载入替换。
    void reset();
    void adopt(model::Project project, std::string path);

    // 变更入口。touch_structure 同时触发 model 通知。
    void touch();
    void touch_structure();

    void on_model_changed(Hook hook) { model_hooks_.push_back(std::move(hook)); }
    void on_structure_changed(Hook hook) { structure_hooks_.push_back(std::move(hook)); }
    void on_selection_changed(Hook hook) { selection_hooks_.push_back(std::move(hook)); }

private:
    void notify(const std::vector<Hook>& hooks);
    bool subtree_contains(scene::NodeId node, scene::NodeId target) const;

    model::Project project_;
    std::unique_ptr<model::Player> player_;
    model::CommandStack stack_{256};
    std::string path_;

    scene::NodeId selected_ = scene::kInvalidNode;
    scene::NodeId demo_card_ = scene::kInvalidNode;
    bool dirty_ = false;

    std::vector<Hook> model_hooks_;
    std::vector<Hook> structure_hooks_;
    std::vector<Hook> selection_hooks_;
};
} // namespace xel::editor
