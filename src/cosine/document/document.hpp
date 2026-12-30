#pragma once

#include "model/command.hpp"
#include "model/player.hpp"
#include "model/project.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <utility>

namespace xel::editor
{
// 编辑器文档：项目数据 + 播放器 + 撤销栈 + 选择
//
// 唯一真值：面板只读并订阅变更 不再各自保存选中副本
// 变更分三类 订阅方按需选择：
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

    // 派生显示场景：基础场景 + 时间轴在当前时间的求值结果（不修改 project().scene）
    const scene::Scene& evaluated_scene() const { return evaluated_scene_; }
    std::optional<model::PropertyValue> evaluated_property(scene::NodeId node,
                                                           model::PropertyId property) const;
    bool property_animated(scene::NodeId node, model::PropertyId property) const;
    // 重新从基础场景构造派生场景并应用当前时间
    void refresh_evaluation();
    // live 预览写：无轨道写基础字段 有轨道写当前时间关键帧；不入栈不通知 dirty
    void preview_property(scene::NodeId node, model::PropertyId property,
                          const model::PropertyValue& value, float time);

    // 确定时间驱动：tick/seek 同步派生场景并通知 model hooks（不改 dirty）
    void tick(float dt);
    void seek(float time);

    // 编辑事务边界：begin 拍快照 内部允许直接改模型或 push 延迟命令
    // commit 合并为一条 undo；rollback 恢复快照且不污染撤销栈
    class Transaction
    {
    public:
        Transaction() = default;
        Transaction(Transaction&& other) noexcept;
        Transaction& operator=(Transaction&& other) noexcept;
        Transaction(const Transaction&) = delete;
        Transaction& operator=(const Transaction&) = delete;
        ~Transaction();

        bool active() const;
        explicit operator bool() const { return active(); }
        // command 为空时按快照差异生成一条整项目命令
        bool commit(std::unique_ptr<model::Command> command = {});
        void rollback();

    private:
        friend class Document;
        Transaction(Document* document, std::uint64_t id) : document_(document), id_(id) {}
        void release() { document_ = nullptr; id_ = 0; }

        Document* document_ = nullptr;
        std::uint64_t id_ = 0;
    };
    Transaction begin_transaction(std::string name);
    bool in_transaction() const { return transaction_ != nullptr; }

    // 撤销：命令统一从这里入栈 保证 dirty 与通知一致
    bool push(std::unique_ptr<model::Command> command);
    bool undo();
    bool redo();
    bool can_undo() const { return stack_.can_undo(); }
    bool can_redo() const { return stack_.can_redo(); }
    const model::CommandStack& stack() const { return stack_; }

    // 选中（唯一真值）：selected_ 为主选节点，selection_ 保存多选集合
    scene::NodeId selected() const { return selected_; }
    const std::vector<scene::NodeId>& selected_nodes() const { return selection_; }
    bool is_selected(scene::NodeId id) const;
    void select(scene::NodeId id, bool additive = false);
    void set_selection(std::vector<scene::NodeId> ids);
    // 节点在场景树里的路径（root 恒为 0）；找不到返回空
    std::vector<int> path_of(scene::NodeId id) const;

    // 演示项目里的卡片节点；空项目为 kInvalidNode
    scene::NodeId demo_card() const { return demo_card_; }

    // 画布尺寸（场景坐标）：预览与导出的内容区域
    glm::vec2 canvas_size() const { return project_.settings.canvas; }
    void set_canvas_size(glm::vec2 size);

    // 项目设置（画布 / 导出）：属于文档 随 .cosine 保存
    model::ProjectSettings& project_settings();
    const model::ProjectSettings& project_settings() const;
    void set_project_settings(model::ProjectSettings settings);

    // 文件状态
    const std::string& path() const { return path_; }
    void set_path(std::string path) { path_ = std::move(path); notify(model_hooks_); }
    bool dirty() const { return dirty_; }
    void mark_saved() { dirty_ = false; notify(model_hooks_); }
    std::string display_name() const;

    // 生命周期：空项目 / 演示模板 / 载入替换
    void reset();
    void reset_demo();
    void adopt(model::Project project, std::string path);

    // 变更入口 touch_structure 同时触发 model 通知
    void touch();
    void touch_structure();

    void on_model_changed(Hook hook) { model_hooks_.push_back(std::move(hook)); }
    void on_structure_changed(Hook hook) { structure_hooks_.push_back(std::move(hook)); }
    void on_selection_changed(Hook hook) { selection_hooks_.push_back(std::move(hook)); }

private:
    struct TransactionState;
    bool commit_transaction(std::uint64_t id, std::unique_ptr<model::Command> command);
    void rollback_transaction(std::uint64_t id);
    void notify(const std::vector<Hook>& hooks);
    bool subtree_contains(scene::NodeId node, scene::NodeId target) const;
    bool validate_selection();

    model::Project project_;
    // 渲染/属性面板读派生场景；基础场景保持作者原始值
    scene::Scene evaluated_scene_;
    std::unique_ptr<model::Player> player_;
    std::unique_ptr<TransactionState> transaction_;
    std::uint64_t next_transaction_id_ = 1;
    model::CommandStack stack_{256};
    std::string path_;

    scene::NodeId selected_ = scene::kInvalidNode;
    std::vector<scene::NodeId> selection_;
    scene::NodeId demo_card_ = scene::kInvalidNode;
    bool dirty_ = false;

    std::vector<Hook> model_hooks_;
    std::vector<Hook> structure_hooks_;
    std::vector<Hook> selection_hooks_;
};
} // namespace xel::editor
