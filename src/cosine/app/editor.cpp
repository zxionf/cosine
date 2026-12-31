#include "editor.hpp"

#include "app/export.hpp"
#include "app/export_dialog.hpp"
#include "app/project_actions.hpp"
#include "app/shell.hpp"
#include "panels/inspector_panel.hpp"
#include "panels/preview_panel.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "platform/asset_path.hpp"
#include "platform/platform.hpp"
#include "resource_browser.hpp"
#include "settings/settings_io.hpp"
#include "settings_window.hpp"
#include "shell/theme_builder.hpp"

#include "document/autosave.hpp"
#include "model/command.hpp"
#include "export/audio.hpp"
#include "export/color.hpp"
#include "export/ffmpeg_mux.hpp"
#include "export/frame_sink.hpp"
#include "export/video_export.hpp"
#include "model/player.hpp"
#include "model/resources.hpp"
#include "model/timeline.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/context_menu.hpp"
#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <format>
#include <atomic>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace xel::editor
{
struct Editor::VideoExportState
{
    exporting::VideoExportConfig config;
    exporting::SinkSelection selection;
    std::unique_ptr<exporting::AsyncSinkWriter> writer;
    std::shared_ptr<std::atomic_bool> cancel_token;
    exporting::ExportProgress progress;
    std::uint32_t processed = 0;
    std::uint32_t resumed = 0;
    bool active = false;
    bool success = false;
    bool failed = false;
    bool can_open = false;
    std::string output_path;
    std::string final_output_path;
    std::string temp_video_path;
    std::string audio_path;
    std::string ffmpeg_executable;
    bool mux_possible = false;
    std::string message;
};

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
    if (const char* perf_log = std::getenv("COSINE_EDITOR_PERF_LOG"); perf_log && *perf_log) {
        perf_log_path_ = perf_log;
    }
    const std::filesystem::path autosave_path = default_autosave_path();
    if (autosave_path.has_parent_path()) {
        std::error_code autosave_ec;
        std::filesystem::create_directories(autosave_path.parent_path(), autosave_ec);
    }
    autosave_ = std::make_unique<AutosaveManager>(autosave_path, 30.0f);

    // 验证用环境变量：启动即套用设置 便于离屏核对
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
    export_dialog_ = std::make_unique<ExportDialog>(*root_);
    export_dialog_->set_on_start([this](const exporting::VideoExportConfig& config) {
        start_video_export(config);
    });
    export_dialog_->set_on_cancel([this] { cancel_video_export(); });
    export_dialog_->set_on_open_output([this] { open_export_output(); });
    debug_window_ = std::make_unique<ui::DebugWindow>(*root_);

    if (autosave_ && autosave_->has_recovery_file()) {
        auto dialog = std::make_unique<ui::Dialog>("Recover Autosave", 460.0f);
        ui::Dialog* dialog_ptr = dialog.get();
        dialog->add(std::make_unique<ui::Label>("An autosave recovery file was found. Recover it?"));
        dialog->add_action("Recover", [this, dialog_ptr] {
            dialog_ptr->dismiss();
            std::string recover_error;
            if (autosave_->recover(document_, &recover_error)) {
                sync_resource_directory(document_.path());
                rebind_textures();
                set_status("recovered autosave", ui::Tone::Warning);
            } else {
                set_status("autosave recovery failed: " + recover_error, ui::Tone::Danger);
            }
        }, true);
        auto* discard = dialog->add_action("Discard", [this, dialog_ptr] {
            dialog_ptr->dismiss();
            if (autosave_) autosave_->clear();
            set_status("autosave discarded");
        });
        discard->set_variant(ui::ButtonVariant::Danger);
        recovery_dialog_ = ui::show_dialog(*root_, std::move(dialog),
                                          [this] { recovery_dialog_ = nullptr; });
    }

    if (std::getenv("COSINE_EDITOR_OPEN") != nullptr) project_actions_->open_dialog();
    // 视觉验收辅助：按需打开固定窗口/场景 配合 COSINE_EXPORT_PNG 导出
    if (std::getenv("COSINE_EDITOR_EMPTY_PROJECT") != nullptr && project_actions_ != nullptr) {
        project_actions_->new_project();
    }
    if (std::getenv("COSINE_EDITOR_SHOW_SETTINGS") != nullptr && settings_window_ != nullptr) {
        settings_window_->show();
    }
    if (std::getenv("COSINE_EDITOR_SHOW_EXPORT") != nullptr && export_dialog_ != nullptr) {
        export_dialog_->show();
    }
    if (std::getenv("COSINE_EDITOR_SHOW_ASSETS") != nullptr && resource_browser_ != nullptr) {
        resource_browser_->show();
    }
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

    // 字体加载失败明确提示：状态栏常驻警告 + 启动对话框说明回退行为
    if (gfx_ != nullptr && (!gfx_->font_cjk_loaded() || !gfx_->font_warning().empty())) {
        std::string message = gfx_->font_cjk_loaded()
            ? "Font loading completed with warnings."
            : "CJK font unavailable. Falling back to default8 ASCII bitmap font.";
        if (!gfx_->font_warning().empty()) message += "\n\n" + gfx_->font_warning();
        set_status("font warning: CJK font unavailable (ASCII fallback)", ui::Tone::Warning);
        auto font_dialog = std::make_unique<ui::Dialog>("Font Loading Warning", 560.0f);
        ui::Dialog* dialog_ptr = font_dialog.get();
        auto warning = std::make_unique<ui::Label>(message);
        warning->set_wrap(true);
        warning->set_max_size({520.0f, 360.0f});
        dialog_ptr->add(std::move(warning));
        dialog_ptr->add_action("OK", [dialog_ptr] { dialog_ptr->dismiss(); }, true);
        font_dialog_ = ui::show_dialog(*root_, std::move(font_dialog),
                                       [this] { font_dialog_ = nullptr; });
    }

    // 离屏导出冒烟：设了环境变量就导出一次（PNG 或帧序列）
    if (std::getenv("COSINE_EXPORT_PROJECT") != nullptr) export_current_png();
    if (std::getenv("COSINE_EXPORT_FRAMES") != nullptr) export_frame_sequence();
}

Editor::~Editor()
{
    if (!perf_log_path_.empty() && perf_frames_ > 0 && gfx_ != nullptr) {
        std::ofstream out(perf_log_path_, std::ios::trunc);
        if (out) {
            const double avg = perf_total_ms_ / static_cast<double>(perf_frames_);
            out << "frames=" << perf_frames_ << '\n'
                << "avg_ms=" << avg << '\n'
                << "max_ms=" << perf_max_ms_ << '\n'
                << "fps=" << (avg > 0.0 ? 1000.0 / avg : 0.0) << '\n'
                << "font=" << gfx_->font_status() << '\n'
                << "draw_calls=" << gfx_->stats().draw.draw_calls << '\n';
        }
    }
    if (video_export_ && video_export_->active && video_export_->writer) {
        video_export_->writer->cancel();
        video_export_->active = false;
    }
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
    document_.tick(dt);
    tick_video_export();
    if (document_.player().playing() && request_redraw_) request_redraw_();
    shell_->sync_time(document_.player().time());
    if (gfx_ != nullptr) {
        const double ms = gfx_->stats().frame_time_ms;
        shell_->set_fps(ms > 0.0 ? static_cast<float>(1000.0 / ms) : 0.0f);
        if (!perf_log_path_.empty() && ms > 0.0) {
            ++perf_frames_;
            perf_total_ms_ += ms;
            if (ms > perf_max_ms_) perf_max_ms_ = ms;
        }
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
    document_.seek(0.0f);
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
    document_.seek(target);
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
    set_status("added node " + std::to_string(node.id));
}

void Editor::delete_selected()
{
    const auto roots = selected_top_level();
    if (roots.empty()) {
        set_status("delete: no selection", ui::Tone::Warning);
        return;
    }
    auto transaction = document_.begin_transaction("delete nodes");
    if (!transaction.active()) return;
    int removed = 0;
    for (scene::NodeId id : roots) {
        if (document_.scene().destroy(id)) ++removed;
    }
    if (removed == 0) {
        transaction.rollback();
        set_status("delete failed", ui::Tone::Danger);
        return;
    }
    transaction.commit();
    document_.select(scene::kInvalidNode);
    set_status("deleted " + std::to_string(removed) + " node(s)", ui::Tone::Success);
}

std::vector<scene::NodeId> Editor::selected_top_level() const
{
    const scene::Scene& scene = document_.scene();
    std::vector<scene::NodeId> selected;
    for (scene::NodeId id : document_.selected_nodes()) {
        const scene::Node* node = scene.find(id);
        if (node == nullptr || id == scene.root()) continue;
        if (std::find(selected.begin(), selected.end(), id) == selected.end()) {
            selected.push_back(id);
        }
    }
    std::vector<scene::NodeId> top;
    for (scene::NodeId id : selected) {
        bool has_selected_ancestor = false;
        scene::NodeId parent = scene.find(id)->parent;
        while (parent != scene::kInvalidNode) {
            if (std::find(selected.begin(), selected.end(), parent) != selected.end()) {
                has_selected_ancestor = true;
                break;
            }
            const scene::Node* pnode = scene.find(parent);
            parent = pnode != nullptr ? pnode->parent : scene::kInvalidNode;
        }
        if (!has_selected_ancestor) top.push_back(id);
    }
    return top;
}

std::vector<scene::NodeId> Editor::clone_nodes(const std::vector<scene::Node>& source,
                                              const std::vector<scene::NodeId>& roots,
                                              scene::NodeId target_parent, float offset,
                                              const std::string& transaction_name)
{
    std::vector<scene::NodeId> new_roots;
    if (source.empty()) return new_roots;
    auto transaction = document_.begin_transaction(transaction_name);
    if (!transaction.active()) return new_roots;
    scene::Scene& scene = document_.scene();
    scene::NodeId base = scene.next_id();
    std::unordered_map<scene::NodeId, scene::NodeId> id_map;
    std::unordered_map<scene::NodeId, bool> root_set;
    for (const scene::Node& node : source) id_map[node.id] = base++;
    for (scene::NodeId root : roots) root_set[root] = true;
    for (const scene::Node& node : source) {
        scene::Node copy = node;
        copy.id = id_map[node.id];
        copy.parent = scene::kInvalidNode;
        copy.children.clear();
        if (root_set.count(node.id) != 0 && offset != 0.0f) {
            copy.transform.position += glm::vec2{offset, offset};
        }
        scene.insert(copy);
    }
    for (const scene::Node& node : source) {
        const scene::NodeId new_parent = id_map[node.id];
        for (scene::NodeId old_child : node.children) {
            const auto it = id_map.find(old_child);
            if (it != id_map.end()) scene.set_parent(it->second, new_parent);
        }
    }
    if (target_parent == scene::kInvalidNode || scene.find(target_parent) == nullptr) {
        target_parent = scene.root();
    }
    for (scene::NodeId old_root : roots) {
        const auto it = id_map.find(old_root);
        if (it == id_map.end()) continue;
        if (scene.find(target_parent) == nullptr) target_parent = scene.root();
        scene.set_parent(it->second, target_parent);
        new_roots.push_back(it->second);
    }
    if (!new_roots.empty()) {
        transaction.commit();
        document_.set_selection(new_roots);
    } else {
        transaction.rollback();
    }
    return new_roots;
}

void Editor::copy_selected()
{
    const std::vector<scene::NodeId> roots = selected_top_level();
    if (roots.empty()) {
        set_status("copy: no selection", ui::Tone::Warning);
        return;
    }
    clipboard_nodes_.clear();
    clipboard_roots_ = roots;
    for (scene::NodeId root : roots) {
        const scene::Node* start = document_.scene().find(root);
        if (start == nullptr) continue;
        std::vector<scene::NodeId> stack{root};
        while (!stack.empty()) {
            const scene::NodeId current = stack.back();
            stack.pop_back();
            const scene::Node* node = document_.scene().find(current);
            if (node == nullptr) continue;
            clipboard_nodes_.push_back(*node);
            for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
                stack.push_back(*it);
            }
        }
    }
    set_status("copied " + std::to_string(clipboard_roots_.size()) + " node(s)");
}

void Editor::paste_clipboard()
{
    if (clipboard_nodes_.empty()) {
        set_status("paste: clipboard empty", ui::Tone::Warning);
        return;
    }
    scene::NodeId parent = document_.scene().root();
    if (const scene::Node* selected = document_.scene().find(document_.selected());
        selected != nullptr && selected->type == scene::NodeType::Group) {
        parent = selected->id;
    }
    if (!clone_nodes(clipboard_nodes_, clipboard_roots_, parent, 0.0f, "paste nodes").empty()) {
        set_status("pasted node(s)");
    }
}

void Editor::duplicate_selected()
{
    const std::vector<scene::NodeId> roots = selected_top_level();
    if (roots.empty()) {
        set_status("duplicate: no selection", ui::Tone::Warning);
        return;
    }
    std::vector<scene::Node> source;
    std::vector<scene::NodeId> root_ids;
    for (scene::NodeId root : roots) {
        const scene::Node* start = document_.scene().find(root);
        if (start == nullptr) continue;
        root_ids.push_back(root);
        std::vector<scene::NodeId> stack{root};
        while (!stack.empty()) {
            const scene::NodeId current = stack.back();
            stack.pop_back();
            const scene::Node* node = document_.scene().find(current);
            if (node == nullptr) continue;
            source.push_back(*node);
            for (auto it = node->children.rbegin(); it != node->children.rend(); ++it) {
                stack.push_back(*it);
            }
        }
    }
    scene::NodeId parent = document_.scene().root();
    if (!roots.empty()) {
        const scene::Node* root_node = document_.scene().find(roots.front());
        if (root_node != nullptr && document_.scene().find(root_node->parent) != nullptr) {
            parent = root_node->parent;
        }
    }
    if (!clone_nodes(source, root_ids, parent, 10.0f, "duplicate nodes").empty()) {
        set_status("duplicated node(s)");
    }
}

void Editor::toggle_locked_selected()
{
    const auto ids = document_.selected_nodes();
    if (ids.empty()) return;
    auto transaction = document_.begin_transaction("toggle lock");
    if (!transaction.active()) return;
    bool any_unlocked = false;
    for (scene::NodeId id : ids) {
        if (const scene::Node* node = document_.scene().find(id); node && !node->locked) {
            any_unlocked = true;
            break;
        }
    }
    for (scene::NodeId id : ids) {
        if (scene::Node* node = document_.scene().find(id)) node->locked = any_unlocked;
    }
    transaction.commit();
    set_status(any_unlocked ? "locked selection" : "unlocked selection");
}

void Editor::toggle_visible_selected()
{
    const auto ids = document_.selected_nodes();
    if (ids.empty()) return;
    auto transaction = document_.begin_transaction("toggle visible");
    if (!transaction.active()) return;
    bool any_visible = false;
    for (scene::NodeId id : ids) {
        if (const scene::Node* node = document_.scene().find(id); node && node->visible) {
            any_visible = true;
            break;
        }
    }
    for (scene::NodeId id : ids) {
        if (scene::Node* node = document_.scene().find(id)) node->visible = !any_visible;
    }
    transaction.commit();
    set_status(any_visible ? "hid selection" : "showed selection");
}

void Editor::adjust_layer_selected(int delta)
{
    const auto ids = document_.selected_nodes();
    if (ids.empty()) return;
    auto transaction = document_.begin_transaction("adjust layer");
    if (!transaction.active()) return;
    for (scene::NodeId id : ids) {
        if (scene::Node* node = document_.scene().find(id)) node->layer += delta;
    }
    transaction.commit();
    set_status("layer adjusted");
}

void Editor::reorder_selected(int direction)
{
    const auto roots = selected_top_level();
    if (roots.empty()) return;
    auto transaction = document_.begin_transaction("reorder nodes");
    if (!transaction.active()) return;
    bool changed = false;
    scene::Scene& scene = document_.scene();
    std::unordered_set<scene::NodeId> selected(roots.begin(), roots.end());
    scene::NodeId parent_id = scene::kInvalidNode;
    if (const scene::Node* first = scene.find(roots.front())) parent_id = first->parent;
    scene::Node* parent = scene.find(parent_id);
    if (parent != nullptr) {
        auto& children = parent->children;
        if (direction > 0) {
            for (int i = static_cast<int>(children.size()) - 2; i >= 0; --i) {
                if (selected.count(children[static_cast<std::size_t>(i)]) != 0
                    && selected.count(children[static_cast<std::size_t>(i + 1)]) == 0) {
                    std::swap(children[static_cast<std::size_t>(i)],
                              children[static_cast<std::size_t>(i + 1)]);
                    changed = true;
                }
            }
        } else {
            for (int i = 1; i < static_cast<int>(children.size()); ++i) {
                if (selected.count(children[static_cast<std::size_t>(i)]) != 0
                    && selected.count(children[static_cast<std::size_t>(i - 1)]) == 0) {
                    std::swap(children[static_cast<std::size_t>(i)],
                              children[static_cast<std::size_t>(i - 1)]);
                    changed = true;
                }
            }
        }
    }
    if (changed) {
        transaction.commit();
        set_status("z-order changed");
    } else {
        transaction.rollback();
    }
}

void Editor::unparent_selected()
{
    const auto roots = selected_top_level();
    if (roots.empty()) return;
    auto transaction = document_.begin_transaction("unparent nodes");
    if (!transaction.active()) return;
    bool changed = false;
    const scene::NodeId scene_root = document_.scene().root();
    for (scene::NodeId id : roots) {
        if (id == scene_root) continue;
        const scene::Node* node = document_.scene().find(id);
        if (node != nullptr && node->parent != scene_root) {
            changed |= document_.scene().set_parent(id, scene_root);
        }
    }
    if (changed) {
        transaction.commit();
        set_status("moved to root");
    } else {
        transaction.rollback();
    }
}

void Editor::group_selected()
{
    const auto roots = selected_top_level();
    if (roots.empty()) return;
    auto transaction = document_.begin_transaction("group nodes");
    if (!transaction.active()) return;
    scene::Scene& scene = document_.scene();
    const scene::NodeId group = scene.create(scene::NodeType::Group,
                                             "Group " + std::to_string(++group_counter_));
    if (group == scene::kInvalidNode) {
        transaction.rollback();
        return;
    }
    scene.set_parent(group, scene.root());
    for (scene::NodeId id : roots) {
        if (id != group) scene.set_parent(id, group);
    }
    transaction.commit();
    document_.select(group);
    set_status("grouped nodes");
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
    set_status("undo");
}

void Editor::redo()
{
    if (!document_.redo()) {
        set_status("nothing to redo", ui::Tone::Warning);
        return;
    }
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
    dialog->add(std::make_unique<ui::Label>("Discard unsaved changes and quit?"));
    dialog->add_action("Save & Quit", [this, dialog_ptr] {
        if (project_actions_ == nullptr) return;
        if (document_.path().empty()) {
            dialog_ptr->dismiss();
            project_actions_->save_as_dialog();
            return;
        }
        if (project_actions_->write(document_.path())) {
            if (autosave_) autosave_->clear();
            dialog_ptr->dismiss();
            if (quit_) quit_();
        }
    }, true);
    auto* discard = dialog->add_action("Discard", [this, dialog_ptr] {
        document_.mark_saved();
        if (autosave_) autosave_->clear();
        dialog_ptr->dismiss();
        if (quit_) quit_();
    });
    discard->set_variant(ui::ButtonVariant::Danger);
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });

    close_dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { close_dialog_ = nullptr; });
    return false;
}

Shell& Editor::shell()
{
    return *shell_;
}

ProjectActions& Editor::projects()
{
    return *project_actions_;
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

void Editor::repair_missing_resources()
{
    scene::NodeId target = scene::kInvalidNode;
    std::string missing;
    for (const auto& [id, node] : document_.scene().nodes()) {
        if (node.type != scene::NodeType::Image || node.texture_path.empty()) continue;
        const std::string resolved = model::resolve_resource_path(document_.path(), node.texture_path);
        std::error_code ec;
        if (node.texture_id == 0 || !std::filesystem::exists(resolved, ec)) {
            target = id;
            missing = node.texture_path;
            break;
        }
    }
    if (target == scene::kInvalidNode) {
        set_status("resources: no missing image");
        return;
    }
    platform::FileDialogOptions options;
    options.title = "Repair missing resource";
    options.filters = {{"Image Files", "*.png;*.jpg;*.jpeg;*.bmp;*.tga"}, {"All Files (*.*)", "*.*"}};
    const std::string resolved = model::resolve_resource_path(document_.path(), missing);
    if (std::filesystem::path(resolved).has_parent_path()) {
        options.initial_directory = std::filesystem::path(resolved).parent_path().string();
    }
    const platform::FileDialogResult result = platform::open_file_dialog(options);
    if (result.supported && result.accepted && !result.path.empty()) {
        if (assign_image(target, result.path)) set_status("resource repaired", ui::Tone::Success);
    } else {
        set_status("repair canceled: missing " + missing, ui::Tone::Warning);
    }
}

void Editor::open_export_dialog()
{
    if (!export_dialog_) return;
    const auto dir = export_directory(settings_, document_);
    const auto default_path = (dir / (export_base_name(document_) + ".mp4")).string();
    export_dialog_->set_default_output_path(default_path);
    const model::ProjectSettings& settings = document_.project_settings();
    const float fps = settings.export_fps > 0.0f ? settings.export_fps : 30.0f;
    const float frames = std::max(1.0f, std::ceil(document_.timeline().duration() * fps));
    export_dialog_->set_project_defaults(settings.export_size.x, settings.export_size.y, fps,
                                         frames);
    export_dialog_->show();
}

bool Editor::video_export_active() const
{
    return video_export_ && video_export_->active;
}

void Editor::cancel_video_export()
{
    if (!video_export_ || !video_export_->active) return;
    if (video_export_->cancel_token) video_export_->cancel_token->store(true);
}

void Editor::start_video_export(const exporting::VideoExportConfig& input)
{
    if (gfx_ == nullptr) {
        set_status("export failed: no graphics backend", ui::Tone::Danger);
        return;
    }
    if (video_export_ && video_export_->active && video_export_->writer) {
        if (video_export_->cancel_token) video_export_->cancel_token->store(true);
        video_export_->writer->cancel();
        video_export_->active = false;
    }
    auto state = std::make_unique<VideoExportState>();
    state->config = input;
    state->cancel_token = std::make_shared<std::atomic_bool>(false);
    state->config.cancel_token = state->cancel_token;
    state->config.progress = {};
    state->progress.frames_total = state->config.spec.frame_count;
    state->progress.attempt = 1;
    state->progress.attempts = 1;
    state->final_output_path = state->config.output_path;

    std::string extension = std::filesystem::path(state->config.output_path).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    state->ffmpeg_executable = exporting::find_ffmpeg_executable(state->config.ffmpeg_path);
    const bool mux_backend = state->config.backend == exporting::EncoderBackend::Auto ||
                             state->config.backend == exporting::EncoderBackend::Ffmpeg ||
                             state->config.backend == exporting::EncoderBackend::MediaFoundation;
    state->mux_possible = state->config.audio.enabled && mux_backend &&
                          !state->ffmpeg_executable.empty() && extension != ".raw";
    if (state->mux_possible) {
        const std::filesystem::path final_path(state->final_output_path);
        std::string stem = final_path.stem().string();
        if (stem.empty()) stem = "video";
        const std::filesystem::path temp_path =
            final_path.parent_path() / (stem + ".video_tmp" + final_path.extension().string());
        state->temp_video_path = temp_path.string();
        state->config.output_path = state->temp_video_path;
    }

    std::string error;
    if (!exporting::valid_color_config(state->config.color, &error)
        || !exporting::create_video_sink(state->config, state->selection, error)) {
        state->failed = true;
        state->message = error.empty() ? "cannot create export sink" : error;
        if (export_dialog_) {
            export_dialog_->set_progress(state->progress, false, state->message, true, false);
        }
        set_status("export failed: " + state->message, ui::Tone::Danger);
        video_export_ = std::move(state);
        return;
    }
    state->output_path = state->mux_possible ? state->final_output_path
                                              : state->selection.actual_output_path;
    exporting::VideoMetadata metadata;
    metadata.width = state->config.spec.width;
    metadata.height = state->config.spec.height;
    metadata.fps = state->config.spec.fps;
    metadata.frame_count = state->config.spec.frame_count;
    metadata.premultiplied_alpha = true;
    state->writer = std::make_unique<exporting::AsyncSinkWriter>(
        *state->selection.sink, state->config.queue_capacity);
    if (!state->writer->start(metadata)) {
        state->failed = true;
        state->message = state->writer->error().empty() ? "sink start failed"
                                                         : state->writer->error();
        if (export_dialog_) {
            export_dialog_->set_progress(state->progress, false, state->message, true, false);
        }
        set_status("export failed: " + state->message, ui::Tone::Danger);
        video_export_ = std::move(state);
        return;
    }
    state->resumed = std::min(state->selection.sink->resume_frame_index(),
                             state->config.spec.frame_count);
    state->active = true;
    std::string start_message = "exporting " + state->output_path;
    if (state->resumed > 0) start_message += " (resumed " + std::to_string(state->resumed) + " frames)";
    if (!state->selection.message.empty()) start_message += "; " + state->selection.message;
    if (export_dialog_) {
        export_dialog_->set_progress(state->progress, true, start_message, false, false);
    }
    set_status(start_message, ui::Tone::Warning);
    video_export_ = std::move(state);
}

void Editor::tick_video_export()
{
    if (!video_export_ || !video_export_->active) return;
    VideoExportState& state = *video_export_;
    auto fail_export = [&](std::string message) {
        if (state.writer) state.writer->cancel();
        std::error_code cleanup_ec;
        if (!state.temp_video_path.empty()) {
            std::filesystem::remove(state.temp_video_path, cleanup_ec);
        }
        if (!state.audio_path.empty()) {
            std::filesystem::remove(state.audio_path, cleanup_ec);
        }
        state.active = false;
        state.failed = true;
        state.success = false;
        state.can_open = false;
        state.message = std::move(message);
        if (export_dialog_) {
            export_dialog_->set_progress(state.progress, false, state.message, true, false);
        }
        set_status("export failed: " + state.message, ui::Tone::Danger);
    };
    if (exporting::export_cancel_requested(state.cancel_token)) {
        if (state.writer) state.writer->cancel();
        state.active = false;
        state.failed = true;
        state.success = false;
        state.can_open = false;
        state.message = "export canceled";
        if (state.config.backend == exporting::EncoderBackend::PngSequence) {
            state.message += "; enable Resume to continue";
        }
        std::error_code cleanup_ec;
        if (!state.temp_video_path.empty()) {
            std::filesystem::remove(state.temp_video_path, cleanup_ec);
        }
        if (export_dialog_) {
            export_dialog_->set_progress(state.progress, false, state.message, true, false);
        }
        set_status(state.message, ui::Tone::Warning);
        return;
    }
    if (state.writer && state.writer->failed()) {
        fail_export(state.writer->error().empty() ? "encoder failed" : state.writer->error());
        return;
    }
    const std::uint32_t total = state.config.spec.frame_count;
    if (state.processed < state.resumed) {
        ++state.processed;
        state.progress.frames_completed = state.processed;
        state.progress.resumed_frames = state.resumed;
        state.progress.frames_written = state.writer->frames_written();
        if (export_dialog_) {
            export_dialog_->set_progress(state.progress, true, state.message, false, false);
        }
        return;
    }
    if (state.processed < total) {
        const std::uint32_t frame_index = state.config.start_frame + state.processed;
        const float time = static_cast<float>(frame_index) / state.config.spec.fps;
        const glm::vec4 clear = document_.project_settings().export_background;
        const glm::vec4 bg = document_.project_settings().background;
        graphics::FrameBuffer frame = render_project_frame(*gfx_, document_.project(), time,
            state.config.spec.width, state.config.spec.height, clear, bg);
        if (!frame.valid()) {
            fail_export("offscreen capture failed at frame " + std::to_string(frame_index));
            return;
        }
        exporting::apply_alpha_mode(frame, state.config.color,
                                   state.selection.sink->supports_alpha());
        if (!state.writer->submit(std::move(frame))) {
            fail_export(state.writer->error().empty() ? "sink writer rejected frame"
                                                      : state.writer->error());
            return;
        }
        ++state.processed;
        state.progress.stage = exporting::ExportStage::Rendering;
        state.progress.frames_total = total;
        state.progress.frames_completed = state.processed;
        state.progress.resumed_frames = state.resumed;
        state.progress.frames_written = state.resumed + state.writer->frames_written();
        state.message = "exporting " + state.output_path;
        if (export_dialog_) {
            export_dialog_->set_progress(state.progress, true, state.message, false, false);
        }
        return;
    }
    state.progress.stage = exporting::ExportStage::Finalizing;
    if (export_dialog_) {
        export_dialog_->set_progress(state.progress, true, "finalizing " + state.output_path,
                                     false, false);
    }
    if (!state.writer->finish()) {
        fail_export(state.writer->error().empty() ? "sink close failed" : state.writer->error());
        return;
    }
    if (!state.mux_possible) state.output_path = state.selection.actual_output_path;
    std::string result_message = "exported " + state.output_path;
    if (state.resumed > 0) {
        result_message += "; resumed from frame " + std::to_string(state.resumed);
    }
    if (!state.selection.message.empty()) result_message += "; " + state.selection.message;
    if (state.config.audio.enabled) {
        std::string audio_path = state.config.audio.output_path;
        if (audio_path.empty()) {
            std::filesystem::path p(state.final_output_path);
            const char* ext = state.config.audio.container == exporting::AudioContainer::Pcm16
                ? ".pcm" : ".wav";
            if (p.has_extension()) p.replace_extension(ext);
            else p += ext;
            audio_path = p.string();
        }
        state.audio_path = audio_path;
        exporting::AudioBuffer buffer;
        std::string audio_error;
        if (!exporting::render_audio_timeline(state.config.audio.format,
                state.config.spec.fps, total, {}, buffer, audio_error)
            || !exporting::write_audio_file(audio_path, buffer,
                state.config.audio.container, audio_error)) {
            fail_export(audio_error.empty() ? "audio export failed" : audio_error);
            return;
        }
        if (state.mux_possible) {
            exporting::FfmpegMuxOptions mux;
            mux.executable = state.ffmpeg_executable;
            mux.audio_bitrate_kbps = state.config.audio.bitrate_kbps;
            mux.metadata = state.config.metadata;
            std::string mux_error;
            if (!exporting::mux_audio_video(mux, state.selection.actual_output_path, audio_path,
                                            state.final_output_path, mux_error)) {
                std::error_code ec;
                std::filesystem::remove(state.selection.actual_output_path, ec);
                fail_export(mux_error.empty() ? "audio/video mux failed" : mux_error);
                return;
            }
            std::error_code ec;
            std::filesystem::remove(state.selection.actual_output_path, ec);
            state.output_path = state.final_output_path;
            result_message = "exported " + state.output_path;
            if (state.resumed > 0) {
                result_message += "; resumed from frame " + std::to_string(state.resumed);
            }
            if (!state.selection.message.empty()) result_message += "; " + state.selection.message;
            result_message += "; muxed audio: " + audio_path;
        } else {
            result_message += "; audio: " + audio_path;
        }
    }
    state.progress.stage = exporting::ExportStage::Completed;
    state.progress.frames_completed = total;
    state.progress.frames_written = total;
    state.active = false;
    state.success = true;
    state.can_open = true;
    state.message = result_message;
    if (export_dialog_) {
        export_dialog_->set_progress(state.progress, false, result_message, true, true);
    }
    set_status(result_message, ui::Tone::Success);
}

void Editor::open_export_output()
{
    if (!video_export_ || !video_export_->can_open || video_export_->output_path.empty()) return;
    const std::string& path = video_export_->output_path;
#if defined(_WIN32)
    ShellExecuteA(nullptr, "open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    set_status("output: " + path, ui::Tone::Success);
#endif
}
} // namespace xel::editor
