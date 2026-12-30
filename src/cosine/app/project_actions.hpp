#pragma once

#include "document/document.hpp"
#include "ui/style/style_types.hpp"
#include "ui/widgets/composites/dialog.hpp"

#include <functional>
#include <optional>
#include <string>

namespace xel::editor
{
// 项目文件动作：新建 / 打开 / 保存 对话框与序列化都在这里
// 面板与外壳不直接碰文件系统
class ProjectActions
{
public:
    struct Hooks
    {
        std::function<void(std::string, std::optional<ui::Tone>)> status;
        // 载入成功（参数为项目路径）
        std::function<void(const std::string&)> on_loaded;
        // 新建空项目
        std::function<void()> on_reset;
        // 保存成功（参数为项目路径）
        std::function<void(const std::string&)> on_saved;
    };

    ProjectActions(ui::UIRoot& root, Document& document, Hooks hooks);
    ~ProjectActions();

    void new_project();
    void new_project_dialog();
    void new_demo_project();
    void open_dialog();
    void save();            // 无路径时转 save_as_dialog
    void save_as_dialog();
    bool write(const std::string& path);
    bool load(const std::string& path);

private:
    ui::UIRoot* root_ = nullptr;
    Document* document_ = nullptr;
    Hooks hooks_;
    ui::DialogHost* dialog_ = nullptr;
    ui::DialogHost* new_dialog_ = nullptr;
};
} // namespace xel::editor
