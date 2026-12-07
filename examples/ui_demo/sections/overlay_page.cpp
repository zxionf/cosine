// 浮层页：Window Dialog Menu Dropdown Tooltip DebugWindow
#include "sections/sections.hpp"
#include "sections/help.hpp"

#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/menu_bar.hpp"
#include "ui/widgets/composites/menu_item.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/tag.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/primitives/tone_dot.hpp"

#include <memory>
#include <string>
#include <vector>

namespace demo::sections
{
namespace
{
void open_window(Demo& demo, const std::string& title, glm::vec2 pos, glm::vec2 size,
                 bool modal, bool footer, bool title_bar, bool always_on_top)
{
    auto window = std::make_unique<ui::Window>(title, pos, size);
    window->add(std::make_unique<ui::Label>(title + " content"));
    window->add(std::make_unique<ui::Checkbox>("Window checkbox", true));
    if (!title_bar) {
        window->set_title_bar_visible(false);
        window->set_esc_closable(true);
    }
    if (footer) window->set_footer(std::make_unique<ui::Label>("Window footer"));
    if (always_on_top) window->set_always_on_top(true);
    window->set_modal(modal);
    demo.root().add(std::move(window));
}

// 富内容提示的索引键：factory 按 semantics_help 的内容分派
// 只有带这些键的控件才给富内容 其余控件走纯文字回退
constexpr std::string_view kRichAsset = "help:asset";
constexpr std::string_view kRichMaterial = "help:material";

// 键值行：左侧说明右侧取值
void add_fact(ui::Node& card, const char* key, const char* value)
{
    const auto& t = card.ui_theme();
    auto line = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    // Hbox 默认带上下 4px 内边距 这里要紧凑行 清掉
    line->set_padding(0.0f);
    line->set_spacing(t.spacing);
    line->set_cross_align(ui::Align::center_left());
    auto label = std::make_unique<ui::Label>(key, t.small_text_size, t.text_muted);
    auto text = std::make_unique<ui::Label>(value, t.small_text_size);
    text->set_fill(true, false);
    text->set_text_align(ui::TextAlign::Right);
    line->add(std::move(label));
    line->add(std::move(text));
    card.add(std::move(line));
}

// 一条横向分隔线：只占 1px 高 靠 stretch 布满卡片宽度
void add_divider(ui::Node& card)
{
    const auto& t = card.ui_theme();
    auto line = std::make_unique<ui::ColorRect>(0.0f, 0.0f, 0.0f, 1.0f, t.panel_border);
    line->set_fill(true, false);
    line->set_preferred_size({0.0f, 1.0f});
    card.add(std::move(line));
}

// 富内容工厂：返回 nullptr 表示回退到 semantics_help 的纯文字
// 返回的子树被放进 HoverHelpCard 里 卡片自己负责底与阴影 这里不要再画背景
std::unique_ptr<ui::Node> make_rich_help(ui::Node& hovered)
{
    const std::string_view key = hovered.semantics_help();
    if (key != kRichAsset && key != kRichMaterial) return nullptr;

    const bool asset = key == kRichAsset;
    auto card = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    card->set_padding(0.0f);
    card->set_spacing(4.0f);
    card->set_cross_align(ui::Align::h_stretch());

    // 标题行：状态点 + 名称
    auto title_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    title_row->set_padding(0.0f);
    title_row->set_spacing(6.0f);
    title_row->set_cross_align(ui::Align::center_left());
    auto dot = std::make_unique<ui::ToneDot>(8.0f);
    dot->set_tone(asset ? ui::Tone::Success : ui::Tone::Warning);
    title_row->add(std::move(dot));
    title_row->add(std::make_unique<ui::Heading>(asset ? "asset_07.png" : "mat_metal_brushed", 3));
    card->add(std::move(title_row));

    const auto& t = card->ui_theme();
    auto body = std::make_unique<ui::Label>(asset
        ? "Image asset · 2048x2048 RGBA8 with mip chain"
        : "Material asset · PBR metallic-roughness");
    body->set_text_size(t.small_text_size);
    body->set_text_color(t.text_muted);
    body->set_wrap(true);
    card->add(std::move(body));
    add_divider(*card);

    add_fact(*card, "Size", asset ? "1.2 MB" : "24 KB");
    add_fact(*card, "Imported", asset ? "2024-05-11" : "2024-06-02");
    add_fact(*card, "Refs", asset ? "3" : "12");
    add_divider(*card);

    // 标签行：给一帧视觉分隔与分类暗示
    auto tags = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    tags->set_padding(0.0f);
    tags->set_spacing(4.0f);
    tags->set_cross_align(ui::Align::center_left());
    tags->add(std::make_unique<ui::Tag>(asset ? "textures" : "materials"));
    tags->add(std::make_unique<ui::Tag>(asset ? "dirty" : "clean"));
    card->add(std::move(tags));

    return card;
}
} // namespace

void build_overlays_page(Demo& demo, ui::Vbox& column)
{
    // 富内容由宿主提供 返回 nullptr 时回退到 semantics_help 文字
    demo.set_hover_help_factory(make_rich_help);

    const auto& t = demo.root().ui_theme();
    auto columns = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    columns->set_spacing(t.section_gap);
    columns->set_cross_align(ui::Align::top_left());
    columns->set_fill(true, false);

    auto left_owner = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    auto right_owner = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    auto* left = left_owner.get();
    auto* right = right_owner.get();
    for (ui::Vbox* side : {left, right}) {
        side->set_spacing(t.section_gap);
        side->set_cross_align(ui::Align::h_stretch());
        side->set_flex_grow(1.0f);
        side->set_fill(true, false);
    }
    columns->add(std::move(left_owner));
    columns->add(std::move(right_owner));
    column.add(std::move(columns));

    auto& windows = group(demo, *left, "Window");
    auto& window_row = row(windows);
    auto normal = demo::help<ui::Button>("Open a normal window", "Window");
    normal->set_on_click([&demo] {
        open_window(demo, "Window", {120.0f, 120.0f}, {340.0f, 240.0f},
                    false, false, true, false);
    });
    window_row.add(std::move(normal));

    auto modal = demo::help<ui::Button>("Open a modal window with scrim", "Modal");
    modal->set_on_click([&demo] {
        open_window(demo, "Modal Window", {180.0f, 130.0f}, {360.0f, 240.0f},
                    true, false, true, false);
    });
    window_row.add(std::move(modal));

    auto& window_row2 = row(windows);
    auto footer = demo::help<ui::Button>("Open a window with footer", "Footer");
    footer->set_on_click([&demo] {
        open_window(demo, "Footer Window", {140.0f, 150.0f}, {360.0f, 240.0f},
                    false, true, true, false);
    });
    window_row2.add(std::move(footer));

    auto no_title = demo::help<ui::Button>("Open a window without title bar", "No title");
    no_title->set_on_click([&demo] {
        open_window(demo, "No Title", {160.0f, 170.0f}, {320.0f, 220.0f},
                    false, false, false, false);
    });
    window_row2.add(std::move(no_title));

    auto top = demo::help<ui::Button>("Open an always-on-top window", "On top");
    top->set_on_click([&demo] {
        open_window(demo, "On Top", {120.0f, 190.0f}, {320.0f, 220.0f},
                    false, false, true, true);
    });
    window_row2.add(std::move(top));

    auto& dialogs = group(demo, *left, "Dialog");
    auto& dialog_row = row(dialogs);
    auto simple = demo::help<ui::Button>("Open a confirm dialog", "Dialog");
    simple->set_on_click([&demo] {
        auto dialog = std::make_unique<ui::Dialog>("Delete asset?", 380.0f);
        dialog->set_message("This removes the selected asset. It can be undone.");
        dialog->add_action("Cancel", [] {}, false);
        dialog->add_action("Delete", [] {}, true);
        ui::show_dialog(demo.root(), std::move(dialog));
    });
    dialog_row.add(std::move(simple));

    auto custom = demo::help<ui::Button>("Open a dialog with input body", "Dialog + body");
    custom->set_on_click([&demo] {
        auto dialog = std::make_unique<ui::Dialog>("Rename", 420.0f);
        dialog->add(std::make_unique<ui::TextInput>("new-name", 320.0f));
        dialog->add(std::make_unique<ui::Checkbox>("Keep extension", true));
        dialog->add_action("Cancel", [] {}, false);
        dialog->add_action("Rename", [] {}, true);
        ui::show_dialog(demo.root(), std::move(dialog));
    });
    dialog_row.add(std::move(custom));

    auto& popups = group(demo, *right, "Popup / Menu / 悬停提示");
    auto& popup_row = row(popups);
    auto dropdown = demo::help<ui::Dropdown>("Open the floating dropdown",
        std::vector<std::string>{"Dropdown item", "Second item", "Third item"}, 0);
    popup_row.add(std::move(dropdown));

    auto menu = demo::help<ui::MenuBar>("Open menu and submenu");
    menu->add_menu("Menu", {
        ui::MenuItem::make("Item", [&demo] { demo.note("Menu item"); }),
        ui::MenuItem::separator_item(),
        ui::MenuItem::submenu("Submenu", {
            ui::MenuItem::make("Nested", [&demo] { demo.note("Nested item"); }),
        }),
    });
    popup_row.add(std::move(menu));

    // 四个参数各一个切换按钮：Reveal / Placement / Tracking / Entry
    auto& tuning = group(demo, *right, "悬停提示参数");
    auto& tuning_hint = row(tuning);
    tuning_hint.add(std::make_unique<ui::Label>(
        "四项互相独立 可任意组合",
        demo.root().ui_theme().small_text_size, demo.root().ui_theme().text_muted));

    // 每项用一个 state 记录当前档位 点一下换下一档
    struct Toggles
    {
        int reveal = static_cast<int>(ui::HoverHelpHost::Reveal::Delayed);
        int placement = static_cast<int>(ui::HoverHelpHost::Placement::Follow);
        int tracking = static_cast<int>(ui::HoverHelpHost::Tracking::Live);
        int entry = static_cast<int>(ui::HoverHelpHost::Entry::Blocked);
    };
    auto state = std::make_shared<Toggles>();

    auto& tuning_row = row(tuning);
    // 按钮文字带当前值 点一下换下一档 不用看状态栏
    auto add_toggle = [&](std::string label, std::string first, std::string second, auto apply) {
        auto button = demo::help<ui::Button>((label + " : " + first).c_str(), (label + " : " + first).c_str());
        auto* raw = button.get();
        auto flip = std::make_shared<bool>(false);
        raw->set_on_click([raw, apply, label, first, second, flip] {
            *flip = !*flip;
            apply();
            raw->set_label(label + " : " + (*flip ? second : first));
        });
        tuning_row.add(std::move(button));
    };

    add_toggle("Reveal", "Delayed", "Immediate",
               [state, &demo] {
        state->reveal = (state->reveal + 1) % 2;
        demo.hover_help().set_reveal(static_cast<ui::HoverHelpHost::Reveal>(state->reveal));
    });
    add_toggle("Placement", "Follow", "Anchor",
               [state, &demo] {
        state->placement = (state->placement + 1) % 2;
        demo.hover_help().set_placement(static_cast<ui::HoverHelpHost::Placement>(state->placement));
    });
    add_toggle("Tracking", "Live", "Frozen",
               [state, &demo] {
        state->tracking = (state->tracking + 1) % 2;
        demo.hover_help().set_tracking(static_cast<ui::HoverHelpHost::Tracking>(state->tracking));
    });
    add_toggle("Entry", "Blocked", "Allowed",
               [state, &demo] {
        state->entry = (state->entry + 1) % 2;
        demo.hover_help().set_entry(static_cast<ui::HoverHelpHost::Entry>(state->entry));
    });

    // 富内容悬停提示：文字/富内容由宿主分派 键写在 semantics_help 里
    auto& rich_group = group(demo, *right, "富内容悬停提示");
    auto& rich_hint = row(rich_group);
    rich_hint.add(std::make_unique<ui::Label>(
        "悬停下面两项 卡片由 factory 构造",
        demo.root().ui_theme().small_text_size, demo.root().ui_theme().text_muted));

    auto& rich_row = row(rich_group);
    // help 存的是裸指针 必须传字面量不能传临时 std::string 的 c_str()
    rich_row.add(demo::help<ui::Button>("help:asset", "Image asset"));
    rich_row.add(demo::help<ui::Button>("help:material", "Material asset"));
    // 对照：同一行里没有富内容的控件仍显示纯文字
    rich_row.add(demo::help<ui::Button>("Plain text help only", "Plain"));

    auto& debug_group = group(demo, *right, "DebugWindow");
    auto& debug_row = row(debug_group);
    auto debug = demo::help<ui::Button>("Toggle DebugWindow", "DebugWindow");
    debug->set_on_click([&demo] { demo.toggle_debug_window(); });
    debug_row.add(std::move(debug));
}
} // namespace demo::sections
