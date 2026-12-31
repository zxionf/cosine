#pragma once

#include "ui/input/event_router.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_host.hpp"
#include "events/event.hpp"

#include <functional>
#include <memory>
#include <vector>
#include <utility>

namespace xel::ui
{
class UISystem
{
public:
    // 唯一构造：root 自带尺寸（无窗口的纯逻辑测试、离屏导出都用这个）
    explicit UISystem(std::unique_ptr<UIRoot> root);
    ~UISystem();

    UIRoot* root() const { return root_.get(); }
    UIContext* context() const { return root_ ? root_->context() : nullptr; }
    void set_theme(const Theme& theme) { redraw_requested_ = true; if (root_) root_->set_theme(theme); }
    bool tick();
    // dt 单位为秒；返回 true 表示本帧需要重绘（有布局变化 / 输入 / 过渡动画）
    bool tick(float dt);
    // 显式导出视口尺寸：不扣窗口 viewport 状态 直接布局并推进过渡
    void tick_at_size(glm::vec2 logical_size, float dt);

    // 宿主注入：只提供光标回调（空则不改光标）
    void bind_host(UiHost host)
    {
        host_ = std::move(host);
        router_.set_hooks(input::EventRouter::Hooks{.set_cursor = host_.set_cursor});
        if (auto* ctx = context()) ctx->ime = host_.ime;
    }

    // 视图尺寸（framebuffer 物理像素）：由宿主在初始化与 resize 时推入
    // 不在 dispatch 回调里立即改 root：置脏 下一 tick 统一应用（与布局时机一致）
    void set_viewport(glm::vec2 framebuffer_size);
    void request_redraw() { redraw_requested_ = true; }

    // DPI：root 以逻辑像素为尺寸 物理 extent 除以该比例 默认 1.0 行为不变
    void set_ui_scale(float scale)
    {
        const float value = scale > 0.0f ? scale : 1.0f;
        if (value != ui_scale_) {
            ui_scale_ = value;
            scale_dirty_ = true;
            redraw_requested_ = true;
        }
    }
    float ui_scale() const { return ui_scale_; }

    // 当前指针位置（UI 逻辑坐标）：dispatch 时更新 供 tooltip 等每帧跟随用
    glm::vec2 pointer_pos() const { return router_.pointer_pos(); }
    // framebuffer 物理像素 → UI 逻辑坐标（÷ui_scale） 与输入回调共用同一换算
    glm::vec2 framebuffer_to_logical(glm::vec2 framebuffer_pos) const
    {
        return framebuffer_pos / ui_scale_;
    }

    void dispatch(const event::InputEvent& event);

    // 全局快捷键：KeyDown 先给宿主 返回 true 则不再派发给控件树
    // 用于编辑器菜单加速键（Ctrl+S / Space …）；输入框聚焦时由宿主自行让路
    using GlobalKeyHandler = std::function<bool(const event::InputEvent&)>;
    void set_global_key_handler(GlobalKeyHandler handler)
    {
        global_key_ = std::move(handler);
    }

    Node* focused() const { return router_.focused(); }
    Node* hovered() const { return router_.hovered(); }
    void set_focus(Node* widget);
    void focus_next(bool backwards = false);

    // 键盘捕获：不抢焦点但要收键的浮层（右键菜单）用
    // 捕获者在树内且未被模态遮住时 KeyDown/KeyUp/Char 先给它
    void set_key_capture(Node* widget) { router_.set_key_capture(widget); }
    Node* key_capture() const { return router_.key_capture(); }

    // 指针手势阈值：0 表示关闭对应手势
    void set_double_click_ms(float ms);
    void set_long_press_ms(float ms);
    void set_double_click_slop(float slop);
    float double_click_ms() const { return router_.thresholds().double_click_ms; }
    float long_press_ms() const { return router_.thresholds().long_press_ms; }
    float double_click_slop() const { return router_.thresholds().double_click_slop; }

private:
    bool update_tree(Node* widget, float dt);

    // 移除 overlay / 子项后清理已失效的 hover、press、focus 目标
    void prune_stale_targets();
    // 把焦点 getter/setter 注入 UIRoot 供模态栈快照/恢复焦点
    void install_focus_hooks();

    std::unique_ptr<UIRoot> root_;
    // 指针/键盘派发 + 手势 + 焦点都在 ui/input/
    input::EventRouter router_;
    GlobalKeyHandler global_key_;

    // 指针手势的时间基准：用 tick(dt) 累加 不依赖系统时钟 保证可确定性测试
    float elapsed_ = 0.0f;

    // 视图尺寸与 DPI：viewport_ 是 framebuffer 物理像素 root 用逻辑像素
    glm::vec2 viewport_{0.0f, 0.0f};
    bool viewport_dirty_ = false;
    float ui_scale_ = 1.0f;
    bool scale_dirty_ = false;
    bool redraw_requested_ = true;
    UiHost host_;
};
} // namespace xel::ui
