#pragma once

#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/style/theme.hpp"

#include <memory>
#include <string>
#include <utility>

namespace xel::editor
{
// 统一的 docked 面板头：固定高度 + 左右 padding + 标题 + 可选右侧动作区
// PreviewPane 负责画 chrome 底色与底部 hairline 这里只负责内容排布
class PanelHeader : public ui::Hbox
{
public:
    explicit PanelHeader(std::string title, float height = 0.0f)
        : ui::Hbox(0.0f, 0.0f, 0.0f,
                   height > 0.0f ? height : ui_theme().panel_header_height)
    {
        set_padding({10.0f, 0.0f, 10.0f, 0.0f});
        set_spacing(6.0f);
        set_cross_align(ui::Align::center_left());
        set_fill(true, false);

        auto label = std::make_unique<ui::Label>(std::move(title));
        label->set_text_color(ui_theme().text_muted);
        title_ = label.get();
        add(std::move(label));

        auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
        push->set_flex_grow(1.0f);
        add(std::move(push));
    }

    void set_title(std::string title)
    {
        if (title_ != nullptr) title_->set_text(std::move(title));
    }
    ui::Label* title_label() const { return title_; }

    void add_action(std::unique_ptr<ui::Node> action)
    {
        if (action) add(std::move(action));
    }

private:
    ui::Label* title_ = nullptr;
};
} // namespace xel::editor
