#pragma once

#include "app/action.hpp"
#include "ui/widgets/composites/menu_item.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xel::editor
{
// 从 ActionMap 组装右键菜单：菜单项与菜单栏共用同一份 id / label / shortcut / enabled
//
// 独立于 Shell 的原因：右键菜单由各个视图发起（场景树 / 预览 / 时间轴）
// 与菜单栏的装配时机不同 但两者的「action → MenuItem」映射必须只有一份
class ContextMenuBuilder
{
public:
    explicit ContextMenuBuilder(const ActionMap& actions) : actions_(&actions) {}

    // 按 id 取 action：label / shortcut / enabled 全从 Action 来
    // id 不存在时退化为一个禁用项（避免静默少一项导致误点）
    ContextMenuBuilder& action(std::string_view id)
    {
        const Action* source = actions_ != nullptr ? actions_->find(id) : nullptr;
        if (source == nullptr) {
            items_.push_back(ui::MenuItem::make(std::string(id), [] {}, "", false));
            return *this;
        }
        const bool enabled = !source->enabled || source->enabled();
        auto run = source->run;
        items_.push_back(ui::MenuItem::make(source->label, std::move(run), source->shortcut,
                                            enabled));
        return *this;
    }

    ContextMenuBuilder& separator()
    {
        items_.push_back(ui::MenuItem::separator_item());
        return *this;
    }

    ContextMenuBuilder& submenu(std::string label, std::vector<ui::MenuItem> children,
                                bool enabled = true)
    {
        items_.push_back(ui::MenuItem::submenu(std::move(label), std::move(children), enabled));
        return *this;
    }

    ContextMenuBuilder& raw(ui::MenuItem item)
    {
        items_.push_back(std::move(item));
        return *this;
    }

    bool empty() const { return items_.empty(); }

    std::vector<ui::MenuItem> take() { return std::exchange(items_, {}); }

private:
    const ActionMap* actions_ = nullptr;
    std::vector<ui::MenuItem> items_;
};
} // namespace xel::editor
