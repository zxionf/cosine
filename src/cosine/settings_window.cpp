#include "settings_window.hpp"

#include "app/editor.hpp"
#include "editor_settings.hpp"
#include "model/command.hpp"
#include "xel/version.hpp"

#include "ui/system/root.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace xel::editor
{
SettingsWindow::SettingsWindow(ui::UIRoot& root, Editor& editor) : editor_(&editor)
{
    auto window = std::make_unique<ui::Window>("Settings", glm::vec2{200.0f, 120.0f},
                                               glm::vec2{820.0f, 560.0f});
    window->set_min_size({640.0f, 400.0f});
    window->set_collapsible(false);
    window_ = window.get();
    root.add(std::move(window));
    window_->set_visible(false);
    build();
}

SettingsWindow::~SettingsWindow() = default;

void SettingsWindow::show()
{
    if (window_ != nullptr) window_->set_visible(true);
}

void SettingsWindow::hide()
{
    if (window_ != nullptr) window_->set_visible(false);
}

bool SettingsWindow::visible() const
{
    return window_ != nullptr && window_->visible();
}

void SettingsWindow::select_group(int index)
{
    if (tab_view_ == nullptr) return;
    if (index < 0 || index >= static_cast<int>(groups_.size())) return;
    current_ = index;
    tab_view_->set_selected(index);
}

void SettingsWindow::build()
{
    ui::Vbox* stage = window_->content();
    stage->set_padding(0.0f);
    stage->set_spacing(0.0f);
    stage->set_cross_align(ui::Align::top_left());

    auto view = std::make_unique<ui::TabView>();
    view->set_bar_position(ui::TabView::BarPosition::Left);
    view->set_fill(true, false);
    view->set_flex_grow(1.0f);
    view->set_min_size({0.0f, 0.0f});
    view->set_max_size({10000.0f, 10000.0f});

    // 左侧栏固定 160 宽：TabBar::measure() 会按 min/max 收窄
    ui::TabBar& bar = view->tab_bar();
    bar.set_min_size({160.0f, 0.0f});
    bar.set_max_size({160.0f, 10000.0f});

    ui::TabView* view_ptr = view.get();
    tab_view_ = view_ptr;
    stage->add(std::move(view));
    // Window::add 会经 set_context 重新套 theme padding 这里覆盖回 0
    view_ptr->set_padding(0.0f);
    view_ptr->set_on_change([this](int index) { current_ = index; });

    constexpr const char* kGroupNames[] = {"Appearance", "Preview", "Export", "About"};
    constexpr int kGroupCount = 4;
    for (int i = 0; i < kGroupCount; ++i) {
        auto page = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
        page->set_padding(0.0f);
        page->set_surface_style(ui::Panel::SurfaceStyle::None);
        page->set_min_size({0.0f, 0.0f});
        page->set_max_size({10000.0f, 10000.0f});

        auto group = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
        group->set_padding(ui::theme().page_gutter);
        group->set_spacing(ui::theme().section_gap);
        group->set_cross_align(ui::Align::top_left());
        group->set_fill(true, false);
        group->set_min_size({0.0f, 0.0f});
        group->set_max_size({10000.0f, 10000.0f});

        ui::Vbox* group_ptr = group.get();
        groups_.push_back(group_ptr);
        page->add(std::move(group));
        view_ptr->add_page(kGroupNames[i], std::move(page));

        switch (i) {
            case 0: build_general(*group_ptr); break;
            case 1: build_preview(*group_ptr); break;
            case 2: build_export(*group_ptr); break;
            default: build_about(*group_ptr); break;
        }
    }

    view_ptr->set_selected(0);
}

void SettingsWindow::build_general(ui::Vbox& group)
{
    auto& settings = editor_->settings();
    group.add(std::make_unique<ui::Label>("Appearance", ui::theme().small_text_size,
                                         ui::theme().text_muted));

    auto add_row = [&group](const std::string& text, std::unique_ptr<ui::Node> control) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        // 标签与控件按文字基线对齐：混排字号/控件高度时不会上下错位
        row->set_cross_align(ui::Align::baseline_align());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Label>(text));
        // 标签靠左、控件靠右：中间用可伸缩 Spacer 吃掉剩余宽度
        auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
        push->set_flex_grow(1.0f);
        push->set_align(ui::Align::baseline_align());
        row->add(std::move(push));
        control->set_align(ui::Align::baseline_align());
        row->add(std::move(control));
        group.add(std::move(row));
    };

    auto theme = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Dark", "Light"}, settings.light_theme ? 1 : 0);
    theme->set_min_size({180.0f, 0.0f});
    theme->set_on_change([this](int index) {
        editor_->settings().light_theme = index == 1;
        editor_->apply_settings();
    });
    add_row("Theme", std::move(theme));

    auto pixel_snap = std::make_unique<ui::Checkbox>(
        "", settings.pixel_snap, [this](bool checked) {
            editor_->settings().pixel_snap = checked;
            editor_->apply_settings();
        });
    add_row("Pixel snap", std::move(pixel_snap));

    auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    row->set_padding(0.0f);
    row->set_spacing(8.0f);
    row->set_cross_align(ui::Align::center_left());
    row->set_fill(true, false);
    row->add(std::make_unique<ui::Label>("UI text size"));
    auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push->set_flex_grow(1.0f);
    row->add(std::move(push));
    auto drag = std::make_unique<ui::DragFloat>("", 120.0f);
    drag->set_range(11.0f, 32.0f);
    drag->set_value(settings.ui_text_size);
    drag->set_on_change([this](float value) {
        editor_->settings().ui_text_size = value;
        editor_->apply_settings();
    });
    row->add(std::move(drag));
    group.add(std::move(row));

    auto focus = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Keyboard only", "Always", "Never"},
        std::clamp(settings.focus_policy, 0, 2));
    focus->set_min_size({180.0f, 0.0f});
    focus->set_on_change([this](int index) {
        editor_->settings().focus_policy = index;
        editor_->apply_settings();
    });
    add_row("Focus", std::move(focus));

    auto density = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Compact", "Normal", "Spacious"},
        std::clamp(settings.density, 0, 2));
    density->set_min_size({180.0f, 0.0f});
    density->set_on_change([this](int index) {
        editor_->settings().density = index;
        editor_->apply_settings();
    });
    add_row("Density", std::move(density));

    auto transition = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Off", "120 ms", "240 ms", "Custom"},
        std::clamp(settings.transition, 0, 3));
    transition->set_min_size({180.0f, 0.0f});
    transition->set_on_change([this](int index) {
        editor_->settings().transition = index;
        editor_->apply_settings();
    });
    add_row("Transition", std::move(transition));

    auto custom = std::make_unique<ui::DragFloat>("", 120.0f);
    custom->set_range(0.0f, 600.0f);
    custom->set_value(settings.transition_custom_ms);
    custom->set_on_change([this](float value) {
        editor_->settings().transition_custom_ms = value;
        if (editor_->settings().transition == 3) editor_->apply_settings();
    });
    add_row("Custom ms", std::move(custom));

    auto scroll = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Smooth", "Fast", "Line"},
        std::clamp(settings.scroll_mode, 0, 2));
    scroll->set_min_size({180.0f, 0.0f});
    scroll->set_on_change([this](int index) {
        editor_->settings().scroll_mode = index;
        editor_->apply_settings();
    });
    add_row("Scroll", std::move(scroll));

    auto reset = std::make_unique<ui::Button>("Reset layout", [this] { editor_->reset_layout(); });
    group.add(std::move(reset));
}

namespace
{
bool same_settings(const model::ProjectSettings& a, const model::ProjectSettings& b)
{
    return a.canvas == b.canvas && a.background == b.background && a.export_size == b.export_size
        && a.export_fps == b.export_fps && a.export_background == b.export_background;
}
} // namespace

void SettingsWindow::begin_project_settings_edit()
{
    settings_before_ = editor_->document().project_settings();
}

void SettingsWindow::commit_project_settings_edit()
{
    const model::ProjectSettings after = editor_->document().project_settings();
    if (same_settings(settings_before_, after)) return;
    editor_->document().push(
        std::make_unique<model::SetProjectSettingsCommand>(settings_before_, after));
}

void SettingsWindow::build_preview(ui::Vbox& group)
{
    auto& settings = editor_->settings();
    group.add(std::make_unique<ui::Label>("Preview", ui::theme().small_text_size,
                                         ui::theme().text_muted));

    auto wire_drag = [this](ui::DragFloat* widget,
                            std::function<void(model::ProjectSettings&, float)> write) {
        widget->set_on_drag_begin([this] { begin_project_settings_edit(); });
        widget->set_on_change([this, write](float value) {
            model::ProjectSettings next = editor_->document().project_settings();
            write(next, value);
            editor_->document().set_project_settings(next);
        });
        widget->set_on_drag_end([this] { commit_project_settings_edit(); });
        widget->set_on_commit([this, write](float before, float) {
            const model::ProjectSettings after = editor_->document().project_settings();
            model::ProjectSettings prev = after;
            write(prev, before);
            if (!same_settings(prev, after)) {
                editor_->document().push(
                    std::make_unique<model::SetProjectSettingsCommand>(prev, after));
            }
        });
    };

    auto size_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    size_row->set_padding(0.0f);
    size_row->set_spacing(8.0f);
    size_row->set_cross_align(ui::Align::center_left());
    size_row->set_fill(true, false);
    size_row->add(std::make_unique<ui::Label>("Canvas"));
    auto canvas_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    canvas_push->set_flex_grow(1.0f);
    size_row->add(std::move(canvas_push));
    auto width = std::make_unique<ui::DragFloat>("", 100.0f);
    width->set_range(16.0f, 8192.0f);
    width->set_value(editor_->document().canvas_size().x);
    wire_drag(width.get(), [](model::ProjectSettings& s, float v) { s.canvas.x = v; });
    size_row->add(std::move(width));
    auto height = std::make_unique<ui::DragFloat>("", 100.0f);
    height->set_range(16.0f, 8192.0f);
    height->set_value(editor_->document().canvas_size().y);
    wire_drag(height.get(), [](model::ProjectSettings& s, float v) { s.canvas.y = v; });
    size_row->add(std::move(height));
    group.add(std::move(size_row));

    auto preset_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    preset_row->set_padding(0.0f);
    preset_row->set_spacing(8.0f);
    preset_row->set_cross_align(ui::Align::center_left());
    preset_row->set_fill(true, false);
    preset_row->add(std::make_unique<ui::Label>("Canvas preset"));
    auto preset_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    preset_push->set_flex_grow(1.0f);
    preset_row->add(std::move(preset_push));
    auto preset = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"1280x720", "1920x1080", "1080x1080", "1080x1920", "Custom"}, 0);
    preset->set_min_size({180.0f, 0.0f});
    preset->set_on_change([this](int index) {
        static const glm::vec2 kSizes[] = {{1280.0f, 720.0f}, {1920.0f, 1080.0f},
                                          {1080.0f, 1080.0f}, {1080.0f, 1920.0f}};
        if (index < 0 || index >= 4) return;
        model::ProjectSettings before = editor_->document().project_settings();
        model::ProjectSettings after = before;
        after.canvas = kSizes[index];
        if (!same_settings(before, after)) {
            editor_->document().push(
                std::make_unique<model::SetProjectSettingsCommand>(before, after));
        }
    });
    preset_row->add(std::move(preset));
    group.add(std::move(preset_row));

    auto background = std::make_unique<ui::ColorInput>("Background", 250.0f);
    background->set_value(editor_->document().project_settings().background);
    background->set_on_change([this](glm::vec4 color) {
        model::ProjectSettings next = editor_->document().project_settings();
        next.background = color;
        editor_->document().set_project_settings(next);
    });
    background->set_on_commit([this](glm::vec4 before, glm::vec4) {
        const model::ProjectSettings after = editor_->document().project_settings();
        model::ProjectSettings prev = after;
        prev.background = before;
        if (!same_settings(prev, after)) {
            editor_->document().push(
                std::make_unique<model::SetProjectSettingsCommand>(prev, after));
        }
    });
    group.add(std::move(background));

    group.add(std::make_unique<ui::Checkbox>(
        "Show ruler", settings.show_ruler, [this](bool checked) {
            editor_->settings().show_ruler = checked;
            editor_->apply_settings();
        }));
}

void SettingsWindow::build_export(ui::Vbox& group)
{
    auto& settings = editor_->settings();
    group.add(std::make_unique<ui::Label>("Export", ui::theme().small_text_size,
                                         ui::theme().text_muted));

    auto wire_drag = [this](ui::DragFloat* widget,
                            std::function<void(model::ProjectSettings&, float)> write) {
        widget->set_on_drag_begin([this] { begin_project_settings_edit(); });
        widget->set_on_change([this, write](float value) {
            model::ProjectSettings next = editor_->document().project_settings();
            write(next, value);
            editor_->document().set_project_settings(next);
        });
        widget->set_on_drag_end([this] { commit_project_settings_edit(); });
        widget->set_on_commit([this, write](float before, float) {
            const model::ProjectSettings after = editor_->document().project_settings();
            model::ProjectSettings prev = after;
            write(prev, before);
            if (!same_settings(prev, after)) {
                editor_->document().push(
                    std::make_unique<model::SetProjectSettingsCommand>(prev, after));
            }
        });
    };

    auto size_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    size_row->set_padding(0.0f);
    size_row->set_spacing(8.0f);
    size_row->set_cross_align(ui::Align::center_left());
    size_row->set_fill(true, false);
    size_row->add(std::make_unique<ui::Label>("Size"));
    auto size_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    size_push->set_flex_grow(1.0f);
    size_row->add(std::move(size_push));
    auto width = std::make_unique<ui::DragFloat>("", 100.0f);
    width->set_range(16.0f, 8192.0f);
    width->set_value(editor_->document().project_settings().export_size.x);
    wire_drag(width.get(), [](model::ProjectSettings& s, float v) { s.export_size.x = v; });
    size_row->add(std::move(width));
    auto height = std::make_unique<ui::DragFloat>("", 100.0f);
    height->set_range(16.0f, 8192.0f);
    height->set_value(editor_->document().project_settings().export_size.y);
    wire_drag(height.get(), [](model::ProjectSettings& s, float v) { s.export_size.y = v; });
    size_row->add(std::move(height));
    group.add(std::move(size_row));

    auto fps_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    fps_row->set_padding(0.0f);
    fps_row->set_spacing(8.0f);
    fps_row->set_cross_align(ui::Align::center_left());
    fps_row->set_fill(true, false);
    fps_row->add(std::make_unique<ui::Label>("FPS"));
    auto fps_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    fps_push->set_flex_grow(1.0f);
    fps_row->add(std::move(fps_push));
    auto fps = std::make_unique<ui::DragFloat>("", 100.0f);
    fps->set_range(1.0f, 240.0f);
    fps->set_precision(0);
    fps->set_value(static_cast<float>(editor_->document().project_settings().export_fps));
    wire_drag(fps.get(), [](model::ProjectSettings& s, float v) {
        s.export_fps = static_cast<std::uint32_t>(std::max(1.0f, v + 0.5f));
    });
    fps_row->add(std::move(fps));
    group.add(std::move(fps_row));

    auto background = std::make_unique<ui::ColorInput>("Background", 250.0f);
    background->set_value(editor_->document().project_settings().export_background);
    background->set_on_change([this](glm::vec4 color) {
        model::ProjectSettings next = editor_->document().project_settings();
        next.export_background = color;
        editor_->document().set_project_settings(next);
    });
    background->set_on_commit([this](glm::vec4 before, glm::vec4) {
        const model::ProjectSettings after = editor_->document().project_settings();
        model::ProjectSettings prev = after;
        prev.export_background = before;
        if (!same_settings(prev, after)) {
            editor_->document().push(
                std::make_unique<model::SetProjectSettingsCommand>(prev, after));
        }
    });
    group.add(std::move(background));

    auto dir_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, ui::theme().property_row_height);
    dir_row->set_padding(0.0f);
    dir_row->set_spacing(8.0f);
    dir_row->set_cross_align(ui::Align::center_left());
    dir_row->set_fill(true, false);
    dir_row->add(std::make_unique<ui::Label>("Output"));
    auto dir_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    dir_push->set_flex_grow(1.0f);
    dir_row->add(std::move(dir_push));
    auto directory = std::make_unique<ui::TextInput>(settings.export_directory, 360.0f);
    directory->set_on_change([this](const std::string& text) {
        editor_->settings().export_directory = text;
    });
    dir_row->add(std::move(directory));
    group.add(std::move(dir_row));
}

void SettingsWindow::build_about(ui::Vbox& group)
{
    group.add(std::make_unique<ui::Label>("About", ui::theme().small_text_size,
                                         ui::theme().text_muted));
    group.add(std::make_unique<ui::Label>(
        std::format("cosine {}", xel::version_string())));

#if defined(_WIN32)
    constexpr const char* kPlatform = "Windows";
#elif defined(__APPLE__)
    constexpr const char* kPlatform = "macOS";
#elif defined(__linux__)
    constexpr const char* kPlatform = "Linux";
#else
    constexpr const char* kPlatform = "Unknown";
#endif

#if defined(__clang__)
    const std::string compiler =
        std::format("Clang {}.{}", __clang_major__, __clang_minor__);
#elif defined(__GNUC__)
    const std::string compiler = std::format("GCC {}.{}", __GNUC__, __GNUC_MINOR__);
#elif defined(_MSC_VER)
    const std::string compiler = std::format("MSVC {}", _MSC_VER);
#else
    const std::string compiler = "Unknown";
#endif

#ifdef NDEBUG
    constexpr const char* kBuild = "Release";
#else
    constexpr const char* kBuild = "Debug";
#endif

    group.add(std::make_unique<ui::Label>(std::format("Platform: {}", kPlatform)));
    group.add(std::make_unique<ui::Label>("Compiler: " + compiler));
    group.add(std::make_unique<ui::Label>(std::format("Build: {}", kBuild)));
    const std::string& path = editor_->project_path();
    group.add(std::make_unique<ui::Label>(
        "Project: " + (path.empty() ? std::string{"(unsaved)"} : path)));
}
} // namespace xel::editor
