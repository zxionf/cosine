#pragma once

#include "ui/node.hpp"

#include <functional>
#include <vector>
#include <cstddef>
#include <utility>

namespace xel::ui
{
// 模态栈：帧 / 嵌套 / z 归一化 / 悬空清理
//
// 从 UIRoot 抽出的原因：根节点应该是「树 + 布局入口」 模态是一套独立的状态机
// （栈、焦点快照、遮罩生命周期、z 分配） 两者的变化原因不同 放在一起会让
// UIRoot 同时被「树的实现」和「模态交互」牵动
//
// 宿主（UIRoot）通过回调把「加/删子项」「设置焦点」「查询焦点」注入进来
// 因此 ModalStack 不认识 UIRoot 也不依赖 Scrim 的具体实现（由 create_scrim 提供）
class ModalStack
{
public:
    struct Hooks
    {
        // 往根上挂一个遮罩节点（返回裸指针 所有权交给根）
        std::function<Node*()> create_scrim;
        // 从根上延迟移除节点
        std::function<void(Node*)> remove_node;
        std::function<Node*()> get_focus;
        std::function<void(Node*)> set_focus;
    };

    void set_hooks(Hooks hooks) { hooks_ = std::move(hooks); }

    // window == nullptr 或已在栈内时忽略 with_scrim=false 用于自带遮罩的宿主
    void push(Node* window, bool with_scrim);
    void pop(Node* window);

    bool contains(const Node* window) const;
    Node* top() const { return frames_.empty() ? nullptr : frames_.back().window; }
    std::size_t depth() const { return frames_.size(); }

    // 布局前调用：剔除已不在树里的窗口（连它的遮罩一起） 并归一化 z
    // in_tree 由宿主提供（判断指针是否仍在树上）
    void tidy(const std::function<bool(const Node*)>& in_tree);
    // 只归一化 z（不剔除） 用于 tidy 之后
    void normalize_z();

private:
    struct Frame
    {
        Node* window = nullptr;
        Node* scrim = nullptr;      // 同时也在树的 children 里（参与命中与绘制）
        Node* prev_focus = nullptr; // 打开该层前的焦点快照（pop 时恢复）
    };

    std::vector<Frame> frames_;
    Hooks hooks_;
};
} // namespace xel::ui
