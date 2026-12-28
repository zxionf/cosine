#include "editor.hpp"

#include "app/export.hpp"
#include "app/context_menu_builder.hpp"
#include "app/project_actions.hpp"
#include "app/shell.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "platform/asset_path.hpp"
#include "resource_browser.hpp"
#include "settings/settings_io.hpp"
#include "settings_window.hpp"
#include "shell/theme_builder.hpp"

#include "document/autosave.hpp"
#include "model/command.hpp"
#include "model/player.hpp"
#include "model/resources.hpp"
#include "model/timeline.hpp"
#include "ui/node.hpp"
#include "ui/semantics.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/context_menu.hpp"
#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <string_view>
#include <utility>

namespace xel::editor
{
namespace
{
void load_icons(graphics::SdfAtlas& atlas, TextureCache& cache, graphics::TextureHandle* handle)
{
    const auto png = backend::asset_path("sdf/ui_icons.png");
    const auto json = backend::asset_path("sdf/ui_icons.json");
    std::string error;
    if (!atlas.load(png.string(), json.string(), &error)) return;
    // 钉住：切项目时 clear() 不能把图标图集一起释放
    *handle = cache.load(png.string(), true);
}
std::filesystem::path default_autosave_path()
{
    if (const char* env = std::getenv("COSINE_AUTOSAVE_FILE")) {
        if (env[0] != '\0') return std::filesystem::path(env);
    }
    const std::filesystem::path settings = settings_path();
    const std::filesystem::path dir = settings.has_parent_path() ? settings.parent_path()
                                                                  : std::filesystem::path(".");
    return dir / "autosave.cos";
}
} // namespace

Editor::Editor(ui::UIRoot& root, ui::UISystem& uisys, backend::RenderBackend& gfx)
    : root_(&root), uisys_(&uisys), gfx_(&gfx), texture_cache_(gfx)
{
    load_settings(settings_path(), settings_);
    const std::filesystem::path autosave_path = default_autosave_path();
    if (autosave_path.has_parent_path()) {
        std::error_code autosave_ec;
        std::filesystem::create_directories(autosave_path.parent_path(), autosave_ec);
    }
    autosave_ = std::make_unique<AutosaveManager>(autosave_path, 30.0f);

    // 验证用环境变量：启动即套用设置 便于离屏核对
    if (std::getenv("COSINE_EDITOR_ROUNDED") != nullptr) settings_.rounded_style = true;
    if (const char* density = std::getenv("COSINE_EDITOR_DENSITY")) {
        settings_.density = std::clamp(std::atoi(density), 0, 2);
    }
    if (const char* text_size = std::getenv("COSINE_EDITOR_TEXT_SIZE")) {
        const float size = static_cast<float>(std::atof(text_size));
        if (size >= 8.0f && size <= 48.0f) settings_.ui_text_size = size;
    }

    load_icons(icon_atlas_, texture_cache_, &icon_texture_);

    ProjectActions::Hooks hooks;
    hooks.status = [this](std::string text, std::optional<ui::Tone> tone) {
        set_status(std::move(text), tone);
    };
    hooks.on_loaded = [this](const std::string& path) {
        sync_resource_directory(path);
        rebind_textures();
        remember_recent(path);
        if (autosave_) autosave_->clear();
    };
    hooks.on_saved = [this](const std::string& path) {
        remember_recent(path);
        if (autosave_) autosave_->clear();
    };
    hooks.on_reset = [this] {
        sync_resource_directory({});
        if (autosave_) autosave_->clear();
    };
    project_actions_ = std::make_unique<ProjectActions>(*root_, document_, std::move(hooks));

    build_actions();
    ShellLayout layout{settings_.tree_width, settings_.property_width, settings_.timeline_ratio};
    shell_ = std::make_unique<Shell>(
        *root_, document_, actions_, layout, &icon_atlas_, icon_texture_, settings_.recent_files,
        [this](const std::string& path) {
            if (project_actions_) project_actions_->load(path);
        });
    shell_->inspector().set_on_texture_path(
        [this](scene::NodeId node, const std::string& path) { return assign_image(node, path); });
    uisys_->set_global_key_handler([this](const event::InputEvent& event) {
        return handle_key(event);
    });

    // 右键菜单：一个常驻宿主 内容由各视图（场景树 / 预览 / 时间轴）按需组装
    context_menu_ = ui::ContextMenu::attach(*root_, *uisys_);
    bind_context_menus();

    apply_settings();

    resource_browser_ = std::make_unique<ResourceBrowser>(*root_, texture_cache_);
    resource_browser_->set_on_import([this](const std::string& path) { import_image(path); });
    resource_browser_->set_on_status([this](const std::string& text) { set_status(text); });

    settings_window_ = std::make_unique<SettingsWindow>(*root_, *this);
    debug_window_ = std::make_unique<ui::DebugWindow>(*root_);

    if (autosave_ && autosave_->has_recovery_file()) {
        std::string recover_error;
        if (autosave_->recover(document_, &recover_error)) {
            sync_resource_directory(document_.path());
            rebind_textures();
            set_status("recovered autosave", ui::Tone::Warning);
        } else {
            set_status("autosave recovery failed: " + recover_error, ui::Tone::Danger);
        }
    }

    if (std::getenv("COSINE_EDITOR_OPEN") != nullptr) project_actions_->open_dialog();
    if (std::getenv("COSINE_DEBUG_TARGET") != nullptr && debug_window_ != nullptr
        && !root_->children().empty()) {
        debug_window_->set_target(root_->children().front().get());
    }
    if (std::getenv("COSINE_EDITOR_DEBUG") != nullptr && debug_window_ != nullptr) {
        debug_window_->show();
    }
    if (const char* tab = std::getenv("COSINE_DEBUG_TAB")) {
        const std::string_view name(tab);
        const int index = name == "layout" ? 1
            : (name == "font" || name == "text") ? 2
            : name == "stats" ? 3 : 0;
        debug_window_->set_active_tab(index);
    }
    if (const char* image = std::getenv("COSINE_EDITOR_IMAGE")) import_image(image);
    // 离屏导出冒烟：设了环境变量就导出一次（PNG 或帧序列）
    if (std::getenv("COSINE_EXPORT_PROJECT") != nullptr) export_current_png();
    if (std::getenv("COSINE_EXPORT_FRAMES") != nullptr) export_frame_sequence();
}

Editor::~Editor()
{
    if (uisys_ != nullptr) uisys_->set_global_key_handler({});
    // 面板比例随设置一起保存
    if (shell_) {
        const ShellLayout layout = shell_->layout();
        settings_.tree_width = layout.tree_width;
        settings_.property_width = layout.property_width;
        settings_.timeline_ratio = layout.timeline_ratio;
    }
    save_settings(settings_path(), settings_);
}

void Editor::tick(float dt)
{
    if (autosave_) autosave_->tick(dt, document_);
    document_.player().tick(dt);
    shell_->sync_time(document_.player().time());
    if (gfx_ != nullptr) {
        const float ms = gfx_->stats().frame_time_ms;
        shell_->set_fps(ms > 0.0f ? 1000.0f / ms : 0.0f);
    }
    if (debug_window_ != nullptr) {
        if (gfx_ != nullptr) debug_window_->set_frame_stats(gfx_->stats());
        debug_window_->update(*uisys_, dt);
    }
}

void Editor::toggle_playback()
{
    model::Player& player = document_.player();
    player.toggle();
    shell_->set_playing(player.playing());
    set_status(player.playing() ? "playing" : "paused");
}

void Editor::reset_time()
{
    document_.player().seek(0.0f);
    shell_->sync_time(0.0f);
    set_status("reset to 0s");
}

void Editor::step_frame(int direction)
{
    model::Player& player = document_.player();
    const float fps = document_.timeline().fps() > 0.0f ? document_.timeline().fps() : 30.0f;
    const float step = 1.0f / fps;
    const float duration = std::max(document_.timeline().duration(), step);

    // 逐帧先暂停 否则下一轮 tick 会用播放时间覆盖
    player.pause();
    shell_->set_playing(false);

    const float target =
        std::clamp(player.time() + static_cast<float>(direction) * step, 0.0f, duration);
    player.seek(target);
    shell_->sync_time(target);
    set_status(std::format("frame {:.2f}s", target));
}

void Editor::add_node(scene::NodeType type, const std::string& base_name)
{
    int& counter = type == scene::NodeType::Group ? group_counter_
        : type == scene::NodeType::Text             ? text_counter_
                                                    : shape_counter_;

    scene::Node node;
    node.id = document_.scene().next_id();
    node.type = type;
    node.name = base_name + " " + std::to_string(++counter);
    node.parent = document_.scene().root();

    if (type == scene::NodeType::Shape) {
        node.size = {80.0f, 60.0f};
        node.transform.position = {150.0f + 30.0f * static_cast<float>(counter), 320.0f};
        node.color = {0.45f, 0.65f, 0.95f, 1.0f};
    } else if (type == scene::NodeType::Text) {
        node.text = "Text";
        node.text_size = 24.0f;
        node.transform.position = {150.0f + 30.0f * static_cast<float>(counter), 400.0f};
    }

    document_.push(std::make_unique<model::AddNodeCommand>(node));
    document_.select(node.id);
    document_.touch_structure();
    set_status("added node " + std::to_string(node.id));
}

void Editor::delete_selected()
{
    const scene::NodeId id = document_.selected();
    if (id == scene::kInvalidNode) {
        set_status("delete: no selection", ui::Tone::Warning);
        return;
    }
    if (!document_.push(std::make_unique<model::RemoveNodeCommand>(id))) {
        set_status("delete failed", ui::Tone::Danger);
        return;
    }
    document_.select(scene::kInvalidNode);
    document_.touch_structure();
    set_status("deleted node " + std::to_string(id), ui::Tone::Success);
}

void Editor::rename_selected()
{
    const scene::NodeId id = document_.selected();
    const scene::Node* node = id == scene::kInvalidNode ? nullptr : document_.scene().find(id);
    if (node == nullptr || root_ == nullptr || rename_dialog_ != nullptr) return;

    const std::string current = node->name.empty() ? ("node " + std::to_string(id)) : node->name;

    auto dialog = std::make_unique<ui::Dialog>("Rename node", 420.0f);
    ui::Dialog* dialog_ptr = dialog.get();
    auto input = std::make_unique<ui::TextInput>(current, 360.0f);
    ui::TextInput* input_ptr = input.get();
    dialog->add(std::move(input));
    dialog->add_action("Rename", [this, id, input_ptr, dialog_ptr] {
        const std::string name{input_ptr->text()};
        dialog_ptr->dismiss();
        if (name.empty()) return;
        document_.push(std::make_unique<model::RenameNodeCommand>(id, name));
        document_.touch_structure();
        set_status("renamed node " + std::to_string(id));
    }, true);
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });

    rename_dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { rename_dialog_ = nullptr; });
}

void Editor::undo()
{
    if (!document_.undo()) {
        set_status("nothing to undo", ui::Tone::Warning);
        return;
    }
    document_.touch_structure();
    set_status("undo");
}

void Editor::redo()
{
    if (!document_.redo()) {
        set_status("nothing to redo", ui::Tone::Warning);
        return;
    }
    document_.touch_structure();
    set_status("redo");
}

bool Editor::import_image(const std::string& path)
{
    if (path.empty()) {
        set_status("import failed: empty path", ui::Tone::Danger);
        return false;
    }

    // 没有选中时退回演示卡片 保证 COSINE_EDITOR_IMAGE 能直接看到效果
    scene::NodeId target = document_.selected();
    if (target == scene::kInvalidNode) target = document_.demo_card();
    if (document_.scene().find(target) == nullptr) {
        set_status("imported " + path + " (no node to bind)", ui::Tone::Warning);
        return false;
    }
    return assign_image(target, path);
}

bool Editor::assign_image(scene::NodeId node, const std::string& path)
{
    if (path.empty() || document_.scene().find(node) == nullptr) return false;

    const std::string resolved = model::resolve_resource_path(document_.path(), path);
    const std::uint32_t handle = texture_cache_.load(resolved);
    if (handle == 0) {
        set_status("import failed: " + path, ui::Tone::Danger);
        return false;
    }
    const std::string stored = model::normalize_resource_path(document_.path(), resolved);
    const std::uint32_t resource_id =
        model::ensure_resource(document_.project(), model::ResourceType::Image, stored);

    document_.push(std::make_unique<model::SetNodeImageCommand>(node, stored, handle, resource_id));
    document_.touch_structure();
    set_status("imported " + path, ui::Tone::Success);
    return true;
}

void Editor::rebind_textures()
{
    // 旧纹理全部释放（旧句柄随之失效） 再按新项目的路径重新上传
    texture_cache_.clear();
    for (const auto& [id, source] : document_.scene().nodes()) {
        if (source.type != scene::NodeType::Image || source.texture_path.empty()) continue;
        const std::string resolved =
            model::resolve_resource_path(document_.path(), source.texture_path);
        const std::uint32_t handle = texture_cache_.load(resolved);
        if (auto* target = document_.scene().find(id)) target->texture_id = handle;
    }
}

void Editor::sync_resource_directory(const std::string& project_path)
{
    if (resource_browser_ == nullptr) return;
    std::error_code ec;
    std::filesystem::path dir;
    if (project_path.empty()) {
        dir = std::filesystem::current_path(ec);
    } else {
        dir = std::filesystem::path(project_path).parent_path();
    }
    if (dir.empty() || ec) dir = std::filesystem::current_path(ec);
    if (dir.empty()) dir = ".";
    resource_browser_->set_root_directory(dir.string());
}

bool Editor::request_close()
{
    if (!document_.dirty()) return true;
    if (close_dialog_ != nullptr) return false;

    auto dialog = std::make_unique<ui::Dialog>("Unsaved changes", 460.0f);
    ui::Dialog* dialog_ptr = dialog.get();
    dialog->add(std::make_unique<ui::Label>("Discard unsaved changes and quit?", 16.0f));
    dialog->add_action("Discard", [this, dialog_ptr] {
        document_.mark_saved();
        if (autosave_) autosave_->clear();
        dialog_ptr->dismiss();
        if (quit_) quit_();
    }, true);
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });

    close_dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { close_dialog_ = nullptr; });
    return false;
}

void Editor::apply_settings()
{
    apply_theme();
    shell_->preview().set_footer_visible(settings_.show_ruler);
    root_->invalidate_measure();
    root_->mark_layout_dirty();
    save_settings(settings_path(), settings_);
}

void Editor::reset_layout()
{
    if (!shell_) return;
    shell_->apply_layout(ShellLayout{});
    const ShellLayout layout = shell_->layout();
    settings_.tree_width = layout.tree_width;
    settings_.property_width = layout.property_width;
    settings_.timeline_ratio = layout.timeline_ratio;
    save_settings(settings_path(), settings_);
    set_status("layout reset");
}

void Editor::apply_theme()
{
    root_->set_theme(build_theme(settings_));
}

void Editor::set_status(std::string text, std::optional<ui::Tone> tone)
{
    if (shell_) shell_->set_status(std::move(text), tone);
}

void Editor::remember_recent(const std::string& path)
{
    if (path.empty()) return;
    auto& list = settings_.recent_files;
    list.erase(std::remove(list.begin(), list.end(), path), list.end());
    list.insert(list.begin(), path);
    if (list.size() > 8) list.resize(8);
    save_settings(settings_path(), settings_);
}

namespace
{
std::filesystem::path export_directory(const EditorSettings& settings, const Document& document)
{
    if (!settings.export_directory.empty()) return settings.export_directory;
    if (!document.path().empty()) {
        return std::filesystem::path(document.path()).parent_path();
    }
    std::error_code ec;
    const auto cwd = std::filesystem::current_path(ec);
    return ec ? std::filesystem::path(".") : cwd;
}

std::string export_base_name(const Document& document)
{
    std::string base = document.display_name();
    if (base == "untitled") return base;
    const auto dot = base.find_last_of('.');
    if (dot != std::string::npos) base.erase(dot);
    return base.empty() ? "untitled" : base;
}
} // namespace

void Editor::export_current_png()
{
    if (gfx_ == nullptr) return;
    std::error_code ec;
    const auto dir = export_directory(settings_, document_);
    std::filesystem::create_directories(dir, ec);
    const auto path = dir / (export_base_name(document_) + ".png");

    std::string error;
    if (!export_png(*gfx_, document_.project(), path.string(), &error)) {
        set_status("export failed: " + error, ui::Tone::Danger);
        return;
    }
    set_status("exported " + path.string(), ui::Tone::Success);
}

void Editor::export_frame_sequence()
{
    if (gfx_ == nullptr) return;
    const auto dir = export_directory(settings_, document_);
    std::string error;
    std::uint32_t frames = 0;
    if (!export_sequence(*gfx_, document_.project(), dir.string(), export_base_name(document_),
                         &frames, &error)) {
        set_status("export failed: " + error, ui::Tone::Danger);
        return;
    }
    set_status(std::format("exported {} frames to {}", frames, dir.string()),
                   ui::Tone::Success);
}
} // namespace xel::editor
