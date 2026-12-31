#pragma once

#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/primitives/scrim.hpp"
#include "ui/geom/layout_metrics.hpp"
#include "ui/style/theme.hpp"
#include "ui/paint/painters.hpp"
#include "ui/widgets/containers/vbox.hpp"

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <cstddef>

namespace xel::ui
{
class DialogHost;

// 对话框卡片：标题 + 内容区 + 右下角操作按钮
class Dialog : public Panel
{
public:
    NodeRole semantics_role() const override { return NodeRole::Dialog; }
    explicit Dialog(std::string title = "Dialog", float width = 420.0f)
        : Panel(0.0f, 0.0f, width, 0.0f)
    {
        set_surface_style(SurfaceStyle::Elevated);
        set_padding(ui_theme().page_gutter);
        set_min_size({width, 0.0f});
        // 高度不设上限：用 max 而不是 1e9 哨兵（set_max_size 语义就是钳制上限）
        set_max_size({width, std::numeric_limits<float>::max()});
        set_cross_align(Align::top_left());

        auto title_label = std::make_unique<Label>(std::move(title), ui_theme().heading_text_size);
        title_ = title_label.get();
        Panel::add(std::move(title_label));

        auto body = std::make_unique<Vbox>(0.0f, 0.0f, width, 0.0f);
        body->set_cross_align(Align::top_left());
        body->set_padding(0.0f);
        body_ = body.get();
        Panel::add(std::move(body));

        auto actions = std::make_unique<Hbox>(0.0f, 0.0f, width, 0.0f);
        actions->set_main_align(MainAlign::End);
        actions->set_align(Align::h_stretch());
        actions->set_padding(0.0f);
        actions_ = actions.get();
        Panel::add(std::move(actions));
    }

    void set_title(std::string title)
    {
        if (title_) title_->set_text(std::move(title));
    }
    const std::string& title() const
    {
        static const std::string empty;
        return title_ ? title_->text() : empty;
    }

    // 内容进入正文区
    void add(std::unique_ptr<Node> child) override { body_->add(std::move(child)); }

    // 便捷：正文加一段文字
    void set_message(std::string message)
    {
        if (!message_) {
            auto label = std::make_unique<Label>(std::move(message));
            label->set_wrap(true);
            label->set_max_size({width() - padding_left() - padding_right(),
                                 std::numeric_limits<float>::max()});
            message_ = label.get();
            body_->add(std::move(label));
            return;
        }
        message_->set_text(std::move(message));
    }
    const std::string& message() const
    {
        static const std::string empty;
        return message_ ? message_->text() : empty;
    }

    // 添加操作按钮；primary 用来标记主要动作（仅用于视觉强调位）
    Button* add_action(std::string label, std::function<void()> handler, bool primary = false)
    {
        auto button = std::make_unique<Button>(std::move(label), std::move(handler),
                                               primary ? ButtonVariant::Primary
                                                       : ButtonVariant::Secondary);
        auto* raw = button.get();
        if (primary) primary_ = raw;
        actions_->add(std::move(button));
        mark_layout_dirty();
        return raw;
    }

    std::size_t action_count() const { return actions_->children().size(); }
    Button* action(std::size_t index) const
    {
        if (index >= actions_->children().size()) return nullptr;
        return dynamic_cast<Button*>(actions_->children()[index].get());
    }

    // 打开时可用来设置初始焦点：优先主按钮 否则第一个按钮
    Node* preferred_focus() override
    {
        if (primary_) return primary_;
        return action_count() > 0 ? action(0) : nullptr;
    }

    void set_dismissable(bool dismissable) { dismissable_ = dismissable; }
    bool dismissable() const { return dismissable_; }

    void set_on_dismiss(std::function<void()> handler) { on_dismiss_ = std::move(handler); }

    // 由宿主调用：对话框请求关闭（Esc / 点击遮罩 / 按钮回调里调用）
    void dismiss()
    {
        if (on_dismiss_) on_dismiss_();
    }

    Vbox* body() { return body_; }
    Hbox* actions() { return actions_; }

    void paint(PaintContext& ctx) const override
    {
        Panel::paint(ctx);
        if (actions_ == nullptr || !actions_->visible() || actions_->children().empty()) return;
        const auto& t = ui_theme();
        const Rect ab = actions_->bounds();
        if (ab.size.y <= 0.0f) return;
        const float line_y = ab.pos.y - std::max(2.0f, t.spacing * 0.5f);
        graphics::draw_rect(ctx.list,
                            {bounds_.pos.x + padding_left(), line_y,
                             std::max(0.0f, bounds_.size.x - padding_left() - padding_right()), 1.0f},
                            glm::vec4{t.elevated_border.r, t.elevated_border.g,
                                      t.elevated_border.b, 0.55f});
    }

private:
    Label* title_ = nullptr;
    Label* message_ = nullptr;
    Vbox* body_ = nullptr;
    Hbox* actions_ = nullptr;
    Button* primary_ = nullptr;
    bool dismissable_ = true;
    std::function<void()> on_dismiss_;
};

// 模态层：全屏遮罩 + 居中对话框 作为 overlay 添加到 UIRoot
class DialogHost : public Node
{
public:
    explicit DialogHost(std::unique_ptr<Dialog> dialog)
    {
        dialog_ = dialog.get();
        dialog->set_on_dismiss([this] { close(); });
        adopt(std::move(dialog));
    }

    Dialog* dialog() const { return dialog_; }

    // 打开时建议聚焦的控件：优先对话框内的主按钮 否则聚焦宿主自身（保证 Esc 可用）
    Node* preferred_focus() override
    {
        if (dialog_) {
            if (auto* widget = dialog_->preferred_focus()) return widget;
        }
        return this;
    }
    bool focusable() const override { return true; }
    // 宿主已进模态栈（有键盘/焦点隔离） 层级也应是 Modal：否则模态 Window（Modal 层）会盖住它
    Layer layer() const override { return Layer::Modal; }

    void set_on_close(std::function<void()> handler) { on_close_ = std::move(handler); }

    // 关闭并从 root 的子项中移除（延迟销毁 事件派发期间安全）；同时退出模态作用域
    void close()
    {
        if (closed_) return;
        closed_ = true;
        if (auto* root = find_root()) {
            root->pop_modal(this);
            root->remove(this);
        }
        if (on_close_) on_close_();
    }
    bool closed() const { return closed_; }

    // 模态宿主铺满 root（布局跳过协商） 自身尺寸由下面的 arrange 决定
    bool fills_parent() const override { return true; }

    glm::vec2 measure(glm::vec2 constraints) override
    {
        // 不返回 constraints（那是“偷填”）；按对话卡片的自然尺寸报
        if (!dialog_) return {0.0f, 0.0f};
        const glm::vec2 outer{is_bounded(constraints.x) ? constraints.x : kUnbounded,
                              is_bounded(constraints.y) ? constraints.y : kUnbounded};
        return Node::measure_child(*dialog_, outer);
    }

    void arrange(Rect slot) override
    {
        set_geometry(slot);
        if (!dialog_) return;

        const auto& t = ui_theme();
        const float margin = t.dialog_margin;
        const float max_w = std::max(t.dialog_min_width, slot.size.x - margin * 2.0f);
        const float max_h = std::max(t.dialog_min_height, slot.size.y - margin * 2.0f);
        glm::vec2 size = Node::measure_child(*dialog_, {max_w, max_h});
        size.x = std::clamp(size.x, t.dialog_min_width, max_w);
        size.y = std::clamp(size.y, t.dialog_min_height, max_h);

        const glm::vec2 pos{
            slot.pos.x + (slot.size.x - size.x) * 0.5f,
            slot.pos.y + (slot.size.y - size.y) * 0.5f
        };
        dialog_->arrange({pos, size});
    }

    void paint(PaintContext& ctx) const override
    {
        graphics::DrawList& list = ctx.list;
        // 遮罩绘制与 Scrim 共用一份实现
        append_scrim(list, bounds_, 0.55f);

        if (!dialog_) return;
        list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});
        const Rect db = dialog_->bounds();
        paint::shadow(list, db, corner_radius(ui_theme().radius_medium), ui_theme());
        dialog_->append_to(list);
        list.pop_clip();
    }

    bool hit_testable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (!dialog_) return true;
        if (button == 0 && !dialog_->bounds().contains(pos) && dialog_->dismissable()) {
            dialog_->dismiss();
        }
        // 无论命中与否都吞掉点击 避免穿透到下层控件
        return true;
    }

    bool on_click(glm::vec2, int) override { return true; }
    bool on_scroll(glm::vec2, glm::vec2) override { return true; }

    bool on_key_down(event::KeyCode key, event::Modifier) override
    {
        if (key == event::KeyCode::Escape && dialog_ && dialog_->dismissable()) {
            dialog_->dismiss();
            return true;
        }
        return false;
    }


private:
    UIRoot* find_root() const
    {
        for (Node* widget = const_cast<DialogHost*>(this); widget != nullptr; widget = widget->parent()) {
            if (auto* root = dynamic_cast<UIRoot*>(widget)) return root;
        }
        return nullptr;
    }

    Dialog* dialog_ = nullptr;
    std::function<void()> on_close_;
    bool closed_ = false;
};

// 便捷入口：创建对话框并作为 overlay 挂到 root
inline DialogHost* show_dialog(UIRoot& root, std::unique_ptr<Dialog> dialog,
                               std::function<void()> on_close = {})
{
    auto host = std::make_unique<DialogHost>(std::move(dialog));
    auto* raw = host.get();
    raw->set_on_close(std::move(on_close));
    root.add(std::move(host));
    // 纳入模态作用域：自带遮罩（append_scrim） 不额外造 Scrim；初始焦点按 preferred_focus 自动落到按钮
    root.push_modal(raw, /*with_scrim=*/false);
    return raw;
}
} // namespace xel::ui
