#pragma once

#include "ui/gesture/gesture.hpp"

#include <vector>
#include <functional>

namespace xel::ui::input
{
// 焦点管理：唯一持有「当前焦点」 负责 Tab 序列与焦点切换通知
//
// 从 UISystem 抽出的原因：Tab 序列（tab_order / 树序 / 模态作用域）是一套独立算法
// 与视口、DPI、指针派发无关；UISystem 只该做「每帧编排」
class FocusManager
{
public:
    // Tab 顺序中「未显式设置」的排序键：显式 order 应远小于它
    static constexpr int kAutoTabOrder = 1'000'000;

    gesture::Target target() const { return focused_; }
    Node* get() const { return focused_.node; }

    // 切换焦点：负责 on_focus_lost / on_focus_gained 与失效清理
    void set(Node* node);
    void clear() { set(nullptr); }

    // Tab / Shift+Tab 循环
    // scope 非空时（模态）只在该子树内循环；root 是整个树的入口
    void next(Node* root, Node* scope, bool backwards);

    // 焦点目标被销毁或移出树后调用：清掉并通知 lost
    void prune(const std::function<bool(const Node*)>& in_tree);

private:
    static void collect_focusable(Node* node, std::vector<Node*>& out);

    gesture::Target focused_;
};
} // namespace xel::ui::input
