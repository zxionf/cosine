#pragma once

#include "ui/node.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/composites/menu_stack.hpp"

#include <functional>
#include <vector>

#include <glm/glm.hpp>
#include <utility>

namespace xel::ui
{
// 右键菜单请求：内容 + 触发位置 + 来源控件
//
// source 只是「谁请求的」 不拥有也不保证存活：菜单打开期间来源可能被删掉
// 所以回调里要用 editor 自己的 id/路径而不是 Node*
struct ContextMenuRequest
{
    std::vector<MenuItem> items;
    glm::vec2 pos{0.0f, 0.0f};
    Node* source = nullptr;
};

// 右键菜单宿主：一次只开一个
//
// 所有权：由调用方经 attach() 挂到 root 后 root 拥有 调用方只持裸指针
// （与 Window 一致：挂载即交出所有权 否则会双重释放）
//
// 与 MenuBar 共用 MenuStack（层级/子菜单/几何/键盘只有一份实现）
// 差异只有两处：锚点是光标、按键靠 EventRouter 的 key capture（不抢焦点）
class ContextMenu : public Node
{
public:
    // 创建并挂到 root（root 必须先于菜单存在）返回裸指针 不再需要调用方持有
    static ContextMenu* attach(UIRoot& root, UISystem& uisys);

    ~ContextMenu() override;

    ContextMenu(const ContextMenu&) = delete;
    ContextMenu& operator=(const ContextMenu&) = delete;

    // 已在打开状态时原地换内容并重定位（右键别处不该闪一下）
    bool open(ContextMenuRequest request);
    void close();
    bool is_open() const { return stack_.is_open(); }
    Node* source() const { return source_; }
    glm::vec2 anchor() const { return anchor_; }

    // 内容工厂：遮罩上右键时用它重新索取菜单（换位置/换目标）
    // 参数是新光标位置 返回 false 表示这里没有菜单（则直接关闭）
    using Factory = std::function<bool(glm::vec2 pos)>;
    void set_factory(Factory factory) { factory_ = std::move(factory); }

    NodeRole semantics_role() const override { return NodeRole::Menu; }
    // 自身不绘制也不命中：真正的交互在 MenuStack 的浮层与遮罩里
    // 留在 Content 层是为了让它仍属于控件树（键盘捕获的有效性靠树包含判断）
    Layer layer() const override { return Layer::Content; }
    bool hit_testable() const override { return false; }
    bool focusable() const override { return false; }
    glm::vec2 measure(glm::vec2) override { return {0.0f, 0.0f}; }
    void arrange(Rect slot) override { set_geometry(slot); }
    void paint(PaintContext&) const override {}

    // 键盘：从 EventRouter 的 key capture 进来
    bool on_key_down(event::KeyCode key, event::Modifier mods) override;

private:
    ContextMenu(UIRoot& root, UISystem& uisys);
    void install_hooks();
    void acquire_capture();
    void release_capture();
    UIRoot* find_root() const { return root_; }

    UIRoot* root_ = nullptr;
    UISystem* uisys_ = nullptr;
    Node* source_ = nullptr;
    glm::vec2 anchor_{0.0f, 0.0f};
    Factory factory_;
    detail::MenuStack stack_;
    bool hooks_installed_ = false;
};
} // namespace xel::ui
