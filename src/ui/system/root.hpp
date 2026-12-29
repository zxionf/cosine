#pragma once

#include "ui/node.hpp"
#include "ui/system/modal_stack.hpp"
#include "ui/system/uicontext.hpp"

#include <functional>
#include <memory>
#include <vector>

namespace xel::ui
{
// 根节点：树 + 布局入口 + 主题上下文 模态栈是独立部件（ModalStack）
class UIRoot : public Node
{
public:
    NodeRole semantics_role() const override { return NodeRole::Custom; }
    UIRoot(float x, float y, float width, float height);
    ~UIRoot() override;

    // 延迟移除子项：事件派发期间仍可能持有指针 实际析构发生在下一次 layout() 的 purge_trash()
    void remove(Node* child);

    // 模态栈（转发到 ModalStack）：窗口进入模态时撑一个全屏 Scrim（z = 窗口 z - 1） 支持嵌套
    // with_scrim=false 用于自带遮罩的模态宿主（如 DialogHost）
    void push_modal(Node* window, bool with_scrim = true);
    void pop_modal(Node* window);
    Node* modal_top() const { return modal_.top(); }
    bool is_modal(Node* window) const { return modal_.contains(window); }

    // 焦点钩子：由 UISystem 注入 getter/setter（UIRoot 不依赖 UISystem 避免循环）
    using FocusGetter = std::function<Node*()>;
    using FocusSetter = std::function<void(Node*)>;
    void set_focus_hooks(FocusGetter getter, FocusSetter setter);
    void clear_focus_hooks();

    // 切换主题：更新 context 并递归刷新控件缓存的样式值（如 Panel 的 padding/spacing）
    void set_theme(const Theme& value);
    const Theme& ui_theme() const { return context_storage_.theme(); }

    bool hit_testable() const override { return false; }
    void paint(PaintContext& ctx) const override;
    void layout() override;
    glm::vec2 measure(glm::vec2 constraints) override;
    void arrange(Rect slot) override;

private:
    void layout_child(Node& child);
    void purge_trash();
    void install_modal_hooks();

    UIContext context_storage_;
    ModalStack modal_;
    FocusGetter focus_getter_;
    FocusSetter focus_setter_;
    std::vector<std::unique_ptr<Node>> trash_;
    // 析构期间 remove() 不再改 children_ 浮层 owner 的析构仍可安全访问 root
    bool destroying_ = false;
    Rect last_root_rect_{};
    bool has_root_rect_ = false;
};
} // namespace xel::ui
