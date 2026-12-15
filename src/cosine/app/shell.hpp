#pragma once

#include "app/action.hpp"
#include "document/document.hpp"
#include "panels/inspector_panel.hpp"
#include "panels/preview_panel.hpp"
#include "panels/scene_panel.hpp"
#include "panels/timeline_panel.hpp"
#include "shell/status_bar.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/menu_bar.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/splitter.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace xel::graphics
{
class SdfAtlas;
}

namespace xel::editor
{
class ToolButton;

// 可持久化的面板布局
struct ShellLayout
{
    float tree_width = 280.0f;
    float property_width = 380.0f;
    float timeline_ratio = 0.28f;
};

// 外壳：菜单 / 工具栏 / 面板布局 / 状态栏
// 菜单与工具栏只按 id 绑定 ActionMap 不持有任何编辑逻辑
class Shell
{
public:
    Shell(ui::UIRoot& root, Document& document, const ActionMap& actions, ShellLayout layout,
          const graphics::SdfAtlas* icons, graphics::TextureHandle icon_texture,
          const std::vector<std::string>& recent_files,
          std::function<void(const std::string&)> open_recent);
    ~Shell();

    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;

    void set_status(std::string text, std::optional<ui::Tone> tone = std::nullopt);
    void set_playing(bool playing);
    // 播放时间 → 时间轴播放头 + 预览标尺 + 状态栏
    void sync_time(float seconds);
    void set_fps(float fps);
    void mark_layout_dirty();
    // 当前布局（关闭时写回设置）
    ShellLayout layout() const;
    void apply_layout(ShellLayout layout);

    ScenePanel& scene_panel() { return *scene_panel_; }
    InspectorPanel& inspector() { return *inspector_; }
    TimelinePanel& timeline() { return *timeline_; }
    PreviewPanel& preview() { return *preview_; }

private:
    void build();
    void build_menu();
    void build_toolbar();
    void build_panels();
    void build_status();

    ui::MenuItem item(const std::string& id) const;
    ui::MenuItem recent_menu() const;

    ui::UIRoot* root_ = nullptr;
    Document* document_ = nullptr;
    const ActionMap* actions_ = nullptr;
    const graphics::SdfAtlas* icon_atlas_ = nullptr;
    graphics::TextureHandle icon_texture_ = graphics::kNoTexture;
    std::vector<std::string> recent_files_;
    std::function<void(const std::string&)> open_recent_;

    ui::Panel* menu_bg_ = nullptr;
    ui::Panel* toolbar_bg_ = nullptr;
    ui::MenuBar* menu_ = nullptr;
    ToolButton* play_button_ = nullptr;
    ui::Vbox* chrome_ = nullptr;

    std::unique_ptr<StatusBar> status_bar_;
    std::unique_ptr<ScenePanel> scene_panel_;
    std::unique_ptr<InspectorPanel> inspector_;
    std::unique_ptr<TimelinePanel> timeline_;
    std::unique_ptr<PreviewPanel> preview_;

    ui::Splitter* root_split_ = nullptr;
    ui::Splitter* outer_split_ = nullptr;
    ui::Splitter* right_split_ = nullptr;
};
} // namespace xel::editor
