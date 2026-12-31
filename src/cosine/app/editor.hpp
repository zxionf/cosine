#pragma once

#include "app/action.hpp"
#include "backend/render_backend.hpp"
#include "document/document.hpp"
#include "editor_settings.hpp"
#include "graphics/text/sdf_atlas.hpp"
#include "util/texture_cache.hpp"
#include "ui/style/style_types.hpp"
#include "ui/widgets/composites/menu_item.hpp"

#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <cstddef>
#include <utility>

namespace xel::ui
{
class UIRoot;
class UISystem;
class DialogHost;
class DebugWindow;
class ContextMenu;
} // namespace xel::ui

namespace xel::exporting
{
struct VideoExportConfig;
}

namespace xel::editor
{
class Shell;
class ProjectActions;
class ResourceBrowser;
class SettingsWindow;
class AutosaveManager;
class ExportDialog;

// 编辑器组合根：拥有文档、动作表、外壳、工具窗与纹理缓存
class Editor
{
public:
    Editor(ui::UIRoot& root, ui::UISystem& uisys, backend::RenderBackend& gfx);
    ~Editor();

    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    // 每帧：推进播放器 把时间同步到面板与标尺
    void tick(float dt);

    Document& document() { return document_; }
    const Document& document() const { return document_; }
    model::Project& project() { return document_.project(); }
    const model::Project& project() const { return document_.project(); }

    EditorSettings& settings() { return settings_; }
    const EditorSettings& settings() const { return settings_; }
    const std::string& project_path() const { return document_.path(); }
    bool font_cjk_loaded() const { return gfx_ == nullptr || gfx_->font_cjk_loaded(); }
    std::string font_status() const { return gfx_ ? gfx_->font_status() : std::string{}; }
    // 自动化与集成测试入口：与菜单/快捷键执行同一份 Action
    bool run_action(std::string_view id) { return actions_.run(id); }
    Shell& shell();
    ProjectActions& projects();

    void apply_settings();
    void remember_recent(const std::string& path);
    // 恢复默认面板比例（设置窗口“Reset layout”）
    void reset_layout();

    // 窗口关闭回调：有未保存修改时先弹确认 返回 false 阻止关闭
    bool request_close();
    // 确认丢弃后如何真正退出（由 main 注入 Application::request_quit）
    void set_quit_callback(std::function<void()> callback) { quit_ = std::move(callback); }
    // 主动请求重绘（播放等持续动画由宿主 Application::request_redraw 驱动）
    void set_redraw_callback(std::function<void()> callback) { request_redraw_ = std::move(callback); }

    // 导出 UI 与编辑器内视频导出
    void open_export_dialog();
    void repair_missing_resources();
    void start_video_export(const exporting::VideoExportConfig& config);
    void cancel_video_export();
    bool video_export_active() const;
    void open_export_output();

    // 图片导入（资源浏览器回调）
    bool import_image(const std::string& path);
    // 把指定节点绑定到一张图片（检查器改路径用）
    bool assign_image(scene::NodeId node, const std::string& path);

private:
    void build_actions();
    bool handle_key(const event::InputEvent& event);

    // 右键菜单：视图上报位置/对象 内容在这里按 ActionMap 组装
    void bind_context_menus();
    std::vector<ui::MenuItem> scene_menu(scene::NodeId node);
    std::vector<ui::MenuItem> timeline_menu(bool on_key, std::size_t selected_keys);
    std::vector<ui::MenuItem> preview_menu(scene::NodeId node);

    void toggle_playback();
    void reset_time();
    void step_frame(int direction);
    void delete_selected();
    void rename_selected();
    void copy_selected();
    void paste_clipboard();
    void duplicate_selected();
    void toggle_locked_selected();
    void toggle_visible_selected();
    void adjust_layer_selected(int delta);
    void reorder_selected(int direction);
    void unparent_selected();
    void group_selected();
    void add_node(scene::NodeType type, const std::string& base_name);
    void undo();
    void redo();

    void apply_theme();
    void set_status(std::string text, std::optional<ui::Tone> tone = std::nullopt);
    void sync_resource_directory(const std::string& project_path);
    void rebind_textures();
    void export_current_png();
    void export_frame_sequence();
    void tick_video_export();

    ui::UIRoot* root_ = nullptr;
    ui::UISystem* uisys_ = nullptr;
    backend::RenderBackend* gfx_ = nullptr;

    Document document_;
    ActionMap actions_;
    EditorSettings settings_;
    TextureCache texture_cache_;
    graphics::SdfAtlas icon_atlas_;
    graphics::TextureHandle icon_texture_ = graphics::kNoTexture;

    std::unique_ptr<ProjectActions> project_actions_;
    std::unique_ptr<AutosaveManager> autosave_;
    std::unique_ptr<Shell> shell_;

    // 所有权在 root 这里只持裸指针（与 DebugWindow 等浮动窗口同一规则）
    ui::ContextMenu* context_menu_ = nullptr;
    std::unique_ptr<ResourceBrowser> resource_browser_;
    std::unique_ptr<SettingsWindow> settings_window_;
    std::unique_ptr<ExportDialog> export_dialog_;
    struct VideoExportState;
    std::unique_ptr<VideoExportState> video_export_;
    std::unique_ptr<ui::DebugWindow> debug_window_;

    std::function<void()> quit_;
    std::function<void()> request_redraw_;
    ui::DialogHost* close_dialog_ = nullptr;
    ui::DialogHost* rename_dialog_ = nullptr;
    ui::DialogHost* recovery_dialog_ = nullptr;
    ui::DialogHost* font_dialog_ = nullptr;

    std::vector<scene::Node> clipboard_nodes_;
    std::vector<scene::NodeId> clipboard_roots_;

    std::vector<scene::NodeId> selected_top_level() const;
    std::vector<scene::NodeId> clone_nodes(const std::vector<scene::Node>& source,
                                          const std::vector<scene::NodeId>& roots,
                                          scene::NodeId target_parent, float offset,
                                          const std::string& transaction_name);

    // 性能诊断：COSINE_EDITOR_PERF_LOG 指定输出文件 退出时写入帧耗时汇总
    std::string perf_log_path_;
    std::uint64_t perf_frames_ = 0;
    double perf_total_ms_ = 0.0;
    double perf_max_ms_ = 0.0;

    int shape_counter_ = 0;
    int group_counter_ = 0;
    int text_counter_ = 0;
};
} // namespace xel::editor
