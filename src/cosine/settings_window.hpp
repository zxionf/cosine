#pragma once

#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "model/project.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/system/root.hpp"

#include <memory>
#include <string>
#include <vector>

namespace xel::editor
{
class Editor;

// 编辑器设置窗口：左侧竖向标签栏（TabView + TabBar Vertical），右侧页面内嵌 ScrollPanel。
class SettingsWindow
{
public:
    SettingsWindow(ui::UIRoot& root, Editor& editor);
    ~SettingsWindow();

    void show();
    void hide();
    bool visible() const;

private:
    void build();
    void select_group(int index);

    void build_general(ui::Vbox& group);
    void build_preview(ui::Vbox& group);
    void build_export(ui::Vbox& group);
    void build_about(ui::Vbox& group);

    // 项目设置（画布 / 导出）：拖动中实时写，结束后补一条命令。
    void begin_project_settings_edit();
    void commit_project_settings_edit();

    Editor* editor_ = nullptr;
    ui::Window* window_ = nullptr;
    ui::TabView* tab_view_ = nullptr;
    std::vector<ui::Vbox*> groups_;
    int current_ = 0;
    model::ProjectSettings settings_before_{};
};
} // namespace xel::editor
