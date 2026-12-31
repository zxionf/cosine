#include "shell.hpp"

#include "document/document.hpp"
#include "panels/inspector_panel.hpp"
#include "panels/preview_panel.hpp"
#include "panels/scene_panel.hpp"
#include "panels/timeline_panel.hpp"
#include "shell/metrics.hpp"
#include "shell/status_bar.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/menu_bar.hpp"
#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "views/tool_button.hpp"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace xel::editor
{
Shell::Shell(ui::UIRoot& root, Document& document, const ActionMap& actions, ShellLayout layout,
             const graphics::SdfAtlas* icons, graphics::TextureHandle icon_texture,
             const std::vector<std::string>& recent_files,
             std::function<void(const std::string&)> open_recent)
    : root_(&root), document_(&document), actions_(&actions), icon_atlas_(icons),
      icon_texture_(icon_texture), recent_files_(recent_files), open_recent_(std::move(open_recent))
{
    build();
    apply_layout(layout);
    // 数据变化（含撤销）后：预览重画 + 状态栏项目名/脏标记
    document_->on_model_changed([this] {
        if (status_bar_) status_bar_->set_project(document_->display_name(), document_->dirty());
    });
    // 订阅放在装配之后：首帧不覆盖状态栏的 "ready"
    auto describe_selection = [this]() {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) {
            set_status("scene: no selection");
            return;
        }
        const scene::Node* node = document_->scene().find(id);
        const std::string name =
            node != nullptr && !node->name.empty() ? node->name : std::to_string(id);
        set_status("scene: " + name);
    };
    document_->on_selection_changed(describe_selection);
    if (status_bar_) status_bar_->set_project(document_->display_name(), document_->dirty());
    if (document_->selected() != scene::kInvalidNode) describe_selection();
}

Shell::~Shell() = default;

ui::MenuItem Shell::item(const std::string& id) const
{
    const Action* action = actions_ != nullptr ? actions_->find(id) : nullptr;
    if (action == nullptr) return ui::MenuItem::make(id, [] {});
    // enabled 必须取 Action 的判定：否则“无选中时 Rename/Delete 置灰”这类约束会失效
    const bool enabled = !action->enabled || action->enabled();
    std::function<void()> run = action->run;
    return ui::MenuItem::make(action->label, std::move(run), action->shortcut, enabled);
}
ui::MenuItem Shell::recent_menu() const
{
    std::vector<ui::MenuItem> items;
    for (const std::string& path : recent_files_) {
        const std::string label = std::filesystem::path(path).filename().string();
        auto open = open_recent_;
        items.push_back(ui::MenuItem::make(label.empty() ? path : label,
                                           [open, path] {
                                               if (open) open(path);
                                           }));
    }
    if (items.empty()) {
        items.push_back(ui::MenuItem::make("(empty)", [] {}, "", false));
    }
    return ui::MenuItem::submenu("Open Recent", std::move(items));
}

void Shell::build()
{
    // 顶层垂直外壳：菜单 / 工具栏 / 工作区 / 状态条
    auto chrome = std::make_unique<ui::Vbox>(0.0f, 0.0f, 1280.0f, 840.0f);
    chrome->set_padding(0.0f);
    chrome->set_spacing(0.0f);
    chrome->set_cross_align(ui::Align::h_stretch());
    chrome->set_fill(true, true);
    chrome_ = chrome.get();
    root_->add(std::move(chrome));

    // 菜单 / 工具栏的底色就是它们所在的行
    auto menu_bg = std::make_unique<ui::Panel>(0.0f, 0.0f, 1280.0f, metrics::kMenuHeight);
    menu_bg->set_surface_style(ui::Panel::SurfaceStyle::Chrome);
    menu_bg->set_padding(0.0f);
    menu_bg->set_spacing(0.0f);
    menu_bg->set_min_size({0.0f, metrics::kMenuHeight});
    menu_bg->set_max_size({1.0e6f, metrics::kMenuHeight});
    menu_bg_ = menu_bg.get();
    chrome_->add(std::move(menu_bg));

    auto toolbar_bg = std::make_unique<ui::Panel>(0.0f, 0.0f, 1280.0f, metrics::kToolbarHeight);
    toolbar_bg->set_surface_style(ui::Panel::SurfaceStyle::Chrome);
    toolbar_bg->set_padding(0.0f);
    toolbar_bg->set_spacing(0.0f);
    toolbar_bg->set_min_size({0.0f, metrics::kToolbarHeight});
    toolbar_bg->set_max_size({1.0e6f, metrics::kToolbarHeight});
    toolbar_bg_ = toolbar_bg.get();
    chrome_->add(std::move(toolbar_bg));

    build_menu();
    build_toolbar();
    build_panels();
    build_status();
}

void Shell::build_menu()
{
    auto menu = std::make_unique<ui::MenuBar>();
    menu_ = menu.get();

    menu->add_menu("File", {
        item("file.new"),
        item("file.new_demo"),
        item("file.open"),
        recent_menu(),
        item("file.save"),
        item("file.save_as"),
        ui::MenuItem::separator_item(),
        item("file.export_png"),
        item("file.export_frames"),
        item("file.export_video"),
        item("file.repair_resources"),
        ui::MenuItem::separator_item(),
        item("file.quit"),
    });

    menu->add_menu("Edit", {
        item("edit.undo"),
        item("edit.redo"),
        ui::MenuItem::separator_item(),
        item("edit.copy"),
        item("edit.paste"),
        item("edit.duplicate"),
        item("edit.delete"),
        item("edit.rename"),
    });

    menu->add_menu("Add", {
        item("node.add_shape"),
        item("node.add_group"),
        item("node.add_text"),
    });

    menu->add_menu("Node", {
        item("node.hide"),
        item("node.lock"),
        ui::MenuItem::separator_item(),
        item("node.bring_forward"),
        item("node.send_backward"),
        item("node.layer_up"),
        item("node.layer_down"),
        ui::MenuItem::separator_item(),
        item("node.group"),
        item("node.unparent"),
    });

    menu->add_menu("View", {
        item("view.assets"),
        item("view.settings"),
        item("view.debug"),
    });

    menu->add_menu("Playback", {
        item("play.toggle"),
        item("play.reset"),
    });

    menu->set_absolute_pos({0.0f, 0.0f});
    menu->set_fill(true, true);
    menu_bg_->add(std::move(menu));
}

void Shell::build_toolbar()
{
    auto toolbar = std::make_unique<ui::Hbox>(0.0f, 0.0f, 520.0f, metrics::kToolbarHeight);
    toolbar->set_spacing(4.0f);
    toolbar->set_padding({8.0f, 0.0f, 8.0f, 0.0f});
    toolbar->set_cross_align(ui::Align::center_left());
    toolbar->set_absolute_pos({0.0f, 0.0f});
    toolbar->set_fill(true, true);
    const glm::vec4 sep_color{ui::theme().panel_border.r, ui::theme().panel_border.g,
                              ui::theme().panel_border.b, 0.75f};

    auto add = [&toolbar, this](const std::string& id, const std::string& icon) {
        const Action* action = actions_ != nullptr ? actions_->find(id) : nullptr;
        if (action == nullptr) return;
        auto button = std::make_unique<ToolButton>(icon_atlas_, icon_texture_, icon, action->label,
                                                   action->run);
        if (id == "play.toggle") {
            button->set_label("Pause");
            play_button_ = button.get();
        }
        toolbar->add(std::move(button));
    };
    auto add_sep = [&toolbar, sep_color] {
        auto sep = std::make_unique<ui::ColorRect>(0.0f, 0.0f, 1.0f, 16.0f, sep_color);
        sep->set_min_size({1.0f, 16.0f});
        toolbar->add(std::move(sep));
    };

    add("play.toggle", "play");
    add("play.prev", "");
    add("play.next", "");
    add("play.reset", "circle");
    add_sep();
    add("node.add_shape", "plus");
    add_sep();
    add("view.assets", "rounded_rect");
    add("view.settings", "gear");
    add("view.debug", "arrow");

    toolbar_bg_->add(std::move(toolbar));
}
void Shell::build_panels()
{
    // 预览先建：Inspector 的首次 sync 会触发 on_edited（重画预览）
    auto mark_edited = [this] {
        document_->refresh_evaluation();
    };
    preview_ = std::make_unique<PreviewPanel>(*document_, [this](float seconds) {
        document_->seek(seconds);
        sync_time(seconds);
    });
    scene_panel_ = std::make_unique<ScenePanel>(*document_);
    inspector_ = std::make_unique<InspectorPanel>(
        *document_, mark_edited, [this](std::string text) { set_status(std::move(text)); });
    timeline_ = std::make_unique<TimelinePanel>(
        *document_, mark_edited, [this](std::string text) { set_status(std::move(text)); },
        [this](float seconds) {
            document_->seek(seconds);
            sync_time(seconds);
        });

    // 预览 | 属性 → 树 | 右区 → 工作区 | 时间轴
    auto right = std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    right->set_fixed_second(metrics::kPropertyWidth);
    right->set_panes(preview_->take_widget(), inspector_->take_widget());
    right_split_ = right.get();

    auto outer = std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    outer->set_fixed_first(metrics::kTreeWidth);
    outer->set_panes(scene_panel_->take_widget(), std::move(right));
    outer_split_ = outer.get();

    auto root_split =
        std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Vertical);
    root_split->set_ratio(1.0f - metrics::kTimelineRatio);
    root_split->set_panes(std::move(outer), timeline_->take_widget());
    // 首帧 root 尺寸可能还是 0：给一个非零下限 避免轨道长度为 0
    root_split->set_min_size({400.0f, 300.0f});
    root_split->set_flex_grow(1.0f);
    root_split->set_align(ui::Align::h_stretch());
    chrome_->add(std::move(root_split));
    root_split_ = root_split.get();

    sync_time(document_->player().time());
}

void Shell::build_status()
{
    status_bar_ = std::make_unique<StatusBar>();
    chrome_->add(status_bar_->take_widget());
}

void Shell::set_status(std::string text, std::optional<ui::Tone> tone)
{
    if (status_bar_ != nullptr) status_bar_->set_message(std::move(text), tone);
}

void Shell::set_playing(bool playing)
{
    if (play_button_ != nullptr) play_button_->set_label(playing ? "Pause" : "Play");
}

void Shell::set_fps(float fps)
{
    if (status_bar_ != nullptr) status_bar_->set_fps(fps);
}

void Shell::sync_time(float seconds)
{
    if (timeline_) timeline_->set_time(seconds);
    if (preview_) preview_->set_time(seconds, document_->timeline().duration());
    if (status_bar_) status_bar_->set_time(seconds, document_->timeline().duration());
}

ShellLayout Shell::layout() const
{
    ShellLayout result;
    if (outer_split_ != nullptr && outer_split_->fixed_first() >= 0.0f) {
        result.tree_width = outer_split_->fixed_first();
    }
    if (right_split_ != nullptr && right_split_->fixed_second() >= 0.0f) {
        result.property_width = right_split_->fixed_second();
    }
    if (root_split_ != nullptr) result.timeline_ratio = 1.0f - root_split_->ratio();
    return result;
}

void Shell::apply_layout(ShellLayout layout)
{
    if (outer_split_ != nullptr) {
        outer_split_->set_fixed_first(std::max(160.0f, layout.tree_width));
    }
    if (right_split_ != nullptr) {
        right_split_->set_fixed_second(std::max(240.0f, layout.property_width));
    }
    if (root_split_ != nullptr) {
        root_split_->set_ratio(1.0f - std::clamp(layout.timeline_ratio, 0.1f, 0.8f));
    }
    mark_layout_dirty();
}

void Shell::mark_layout_dirty()
{
    if (chrome_ != nullptr) chrome_->mark_layout_dirty();
}
} // namespace xel::editor
