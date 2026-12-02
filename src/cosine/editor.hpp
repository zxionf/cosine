#pragma once

#include "model/command.hpp"
#include "model/player.hpp"
#include "model/project.hpp"
#include "backend/vulkan/renderer.hpp"
#include "editor_settings.hpp"
#include "resource_browser.hpp"
#include "settings_window.hpp"
#include "debug_window.hpp"
#include "texture_cache.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/composites/menu_bar.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/preview_ruler.hpp"
#include "ui/system/root.hpp"
#include "scene_view.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "timeline_view.hpp"
#include "ui/widgets/views/tree_view.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/element/widget.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace xel::editor
{
class PreviewPane;

// 编辑器外壳（M6.4a 骨架）。
// 职责：持有 Project、组装菜单/工具栏/三栏面板、应用主题、按窗口尺寸排版。
// 面板内容（属性编辑、时间轴）在 M6.2 / M6.3 填入，Editor 只负责挂载与转发。
//
// 默认外观：classic（直角、无过渡）。带圆角的现代样式是实验性选项，
// 由「视图 → Experimental rounded style」切换。
// 滚动默认模式沿用控件默认值（Smooth），此处不再覆盖。
class Editor
{
public:
    Editor(ui::UIRoot& root, ui::UISystem& uisys, backend::vulkan::Renderer& renderer);

    // 每帧调用：跟踪窗口尺寸变化并重排。
    void tick(float dt);

    model::Project& project() { return project_; }
    const model::Project& project() const { return project_; }
    bool experimental_rounded() const { return settings_.rounded_style; }

    EditorSettings& settings() { return settings_; }
    const EditorSettings& settings() const { return settings_; }
    const std::string& project_path() const { return project_path_; }
    void apply_settings();

private:
    void build();
    void build_backdrop();
    void toggle_playback();
    void undo();
    void redo();
    void build_menu();
    void build_toolbar();
    void build_panels();
    std::unique_ptr<ui::Widget> build_property_panel();
    void build_demo_content();

    void refresh_scene_tree();
    void on_scene_selected(const std::vector<int>& path);
    std::optional<scene::NodeId> node_from_path(const std::vector<int>& path) const;
    void sync_property_panel();
    void add_shape_node();
    void step_frame(int direction);
    // void toggle_rounded_style();

    // 项目文件（M6.5）。
    void new_project();
    void open_project_dialog();
    void load_project(const std::string& path);
    void save_project();
    void save_project_as_dialog();
    void write_project(const std::string& path);
    // 项目路径变化后同步资源浏览器根目录（空路径回退 cwd）。
    void sync_resource_directory(const std::string& path);

    // 图片导入：上传到图片槽并绑定到选中节点（无选中时用 demo 节点）。
    bool import_image(const std::string& path);
    // 把所有带 texture_path 的 Image 节点重新绑定到纹理槽（重载项目后调用）。
    void rebind_textures();

    void apply_theme();
    void layout();
    void set_status(std::string text);

    ui::UIRoot* root_ = nullptr;
    ui::UISystem* uisys_ = nullptr;
    model::Project project_;
    std::string project_path_;
    std::unique_ptr<model::Player> player_;
    ui::DialogHost* file_dialog_ = nullptr;
    backend::vulkan::Renderer* renderer_ = nullptr;
    TextureCache texture_cache_;
    model::CommandStack stack_{256};
    float pending_before_ = 0.0f;

    ui::MenuBar* menu_ = nullptr;
    ui::Panel* menu_bg_ = nullptr;
    ui::Panel* toolbar_bg_ = nullptr;
    ui::Widget* toolbar_ = nullptr;
    ui::Button* play_button_ = nullptr;

    // 顶层垂直流：菜单 / 工具栏 / 工作区（弹性）/ 状态条。
    // 它是 root 里唯一的 fill 子项（铺满 root），所以不再需要手写 place()。
    ui::Vbox* chrome_ = nullptr;
    ui::Panel* status_row_ = nullptr;

    // 可拖分区：上下（工作区 / 时间轴）、左右（树 / 右区）、左右（预览 / 属性）。
    // 嵌套顺序保证「拖属性条」只改预览与属性的宽度，树宽不变。
    ui::Splitter* root_splitter_ = nullptr;
    ui::Splitter* outer_splitter_ = nullptr;
    ui::Splitter* right_splitter_ = nullptr;
    ui::TreeView* scene_tree_ = nullptr;
    ui::SceneView* preview_ = nullptr;
    ui::PreviewRuler* preview_ruler_ = nullptr;
    PreviewPane* preview_pane_ = nullptr;
    ui::Panel* property_panel_ = nullptr;
    ui::TimelineView* timeline_view_ = nullptr;
    ui::Label* property_label_ = nullptr;
    ui::Label* status_ = nullptr;

    // 独立资源浏览器窗口（默认隐藏）。
    std::unique_ptr<ResourceBrowser> resource_browser_;
    // 设置窗口（默认隐藏）。
    std::unique_ptr<SettingsWindow> settings_window_;
    // EX-5 移植：运行时调试窗口（Widget / Font 两页，默认隐藏）。
    std::unique_ptr<DebugWindow> debug_window_;

    // 属性面板行（M6.2）。
    ui::DragFloat* pos_x_ = nullptr;
    ui::DragFloat* pos_y_ = nullptr;
    ui::DragFloat* rotation_ = nullptr;
    ui::DragFloat* scale_x_ = nullptr;
    ui::DragFloat* scale_y_ = nullptr;
    ui::DragFloat* size_w_ = nullptr;
    ui::DragFloat* size_h_ = nullptr;
    ui::ColorInput* color_ = nullptr;
    ui::DragFloat* color_a_ = nullptr;

    scene::NodeId selected_ = scene::kInvalidNode;
    scene::NodeId demo_card_ = scene::kInvalidNode;

    EditorSettings settings_;
    float time_ = 0.0f;
    int shape_counter_ = 0;
};
} // namespace xel::editor
