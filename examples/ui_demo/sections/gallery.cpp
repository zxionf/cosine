// 可交互控件总览
#include "sections/sections.hpp"
#include "sections/help.hpp"

#include "platform/asset_path.hpp"

#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/radio_group.hpp"
#include "ui/widgets/composites/section.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/grid.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/containers/wrap.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/collapsible_header.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/icon.hpp"
#include "ui/widgets/primitives/image.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/preview_ruler.hpp"
#include "ui/widgets/primitives/progress.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "ui/widgets/primitives/tag.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/primitives/tone_dot.hpp"
#include "ui/widgets/primitives/typography.hpp"
#include "ui/widgets/views/file_browser.hpp"
#include "ui/widgets/views/table.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <memory>
#include <string>
#include <vector>

namespace demo::sections
{
namespace
{
auto button(ui::Hbox& row, Demo& demo, const char* text, const char* help_text)
    -> demo::HelpT<ui::Button>&
{
    auto item = demo::help<ui::Button>(help_text, text);
    auto& ref = *item;
    ref.set_on_click([&demo, text] { demo.note(text); });
    row.add(std::move(item));
    return ref;
}

std::vector<std::vector<std::string>> table_rows()
{
    std::vector<std::vector<std::string>> rows;
    const char* kinds[] = {"image", "audio", "mesh", "shader"};
    for (int i = 0; i < 24; ++i) {
        rows.push_back({"asset_" + std::to_string(i), kinds[i % 4],
                        std::to_string(8 + i * 3) + " KB",
                        (i % 5 == 0) ? "dirty" : "ok"});
    }
    return rows;
}
} // namespace

void build_widgets(Demo& demo, ui::Vbox& column)
{
    const auto& layout_theme = demo.root().ui_theme();
    auto columns = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    columns->set_spacing(layout_theme.section_gap);
    columns->set_cross_align(ui::Align::top_left());
    columns->set_fill(true, false);

    auto left_owner = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    auto right_owner = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    auto* left_column = left_owner.get();
    auto* right_column = right_owner.get();
    for (ui::Vbox* side : {left_column, right_column}) {
        side->set_spacing(layout_theme.section_gap);
        side->set_cross_align(ui::Align::h_stretch());
        side->set_flex_grow(1.0f);
        side->set_fill(true, false);
    }
    columns->add(std::move(left_owner));
    columns->add(std::move(right_owner));
    column.add(std::move(columns));

    // 基础控件
    auto& basic = group(demo, *left_column, "基础控件");
    auto& buttons = row(basic);
    button(buttons, demo, "Button", "Click button");
    auto disabled = demo::help<ui::Button>("Disabled button", "Disabled");
    disabled->set_enabled(false);
    buttons.add(std::move(disabled));
    auto tag_a = demo::help<ui::Tag>("Clickable tag", "Tag");
    buttons.add(std::move(tag_a));
    auto tag_b = demo::help<ui::Tag>("Another tag", "Tag 2");
    buttons.add(std::move(tag_b));

    auto& checks = row(basic);
    checks.add(demo::help<ui::Checkbox>("Checked by default", "Checkbox", true));
    checks.add(demo::help<ui::Checkbox>("Click to check", "Unchecked", false));
    auto disabled_check = demo::help<ui::Checkbox>("Disabled checkbox", "Disabled", true);
    disabled_check->set_enabled(false);
    checks.add(std::move(disabled_check));

    auto& radios = row(basic);
    auto radio_group = demo::help<ui::RadioGroup>("Choose one radio option", 180.0f);
    radio_group->set_align(ui::Align::top_left());
    radio_group->set_options({"Radio A", "Radio B", "Radio C"}, 0);
    radios.add(std::move(radio_group));
    auto radio_group2 = demo::help<ui::RadioGroup>("Second radio group", 140.0f);
    radio_group2->set_align(ui::Align::top_left());
    radio_group2->set_options({"One", "Two"}, 1);
    radios.add(std::move(radio_group2));

    // 输入
    auto& inputs = group(demo, *right_column, "输入");
    auto& numeric = row(inputs);
    auto drag = demo::help<ui::DragFloat>("Drag to change value", "DragFloat", 160.0f);
    drag->set_range(0.0f, 500.0f);
    drag->set_step(1.0f);
    drag->set_precision(0);
    drag->set_suffix(" px");
    drag->set_value(240.0f);
    numeric.add(std::move(drag));
    auto slider = demo::help<ui::Slider>("Drag or use keys to change value", 220.0f);
    slider->set_range(0.0f, 100.0f);
    slider->set_step(5.0f);
    slider->set_value(60.0f);
    numeric.add(std::move(slider));

    auto& pickers = row(inputs);
    auto color = demo::help<ui::ColorInput>("Pick a color", "ColorInput", 260.0f);
    color->set_palette({
        {0.24f, 0.56f, 0.91f, 1.0f},
        {0.91f, 0.44f, 0.32f, 1.0f},
        {0.36f, 0.78f, 0.51f, 1.0f},
        {0.85f, 0.76f, 0.35f, 1.0f},
        {0.66f, 0.47f, 0.87f, 1.0f},
    });
    pickers.add(std::move(color));
    auto dropdown = demo::help<ui::Dropdown>("Open the floating option list",
        std::vector<std::string>{"Dropdown", "Item 2", "Item 3"}, 0);
    pickers.add(std::move(dropdown));

    auto& text_inputs = row(inputs);
    text_inputs.add(demo::help<ui::TextInput>("Type text here", "TextInput", 220.0f));
    auto multiline = demo::help<ui::TextInput>("Multiline text input", "Multiline\nTextInput", 220.0f);
    multiline->set_multiline(true);
    multiline->set_max_height(80.0f);
    text_inputs.add(std::move(multiline));

    // 数据视图
    auto& data = group(demo, column, "数据视图");
    auto table = demo::help<ui::Table>("Click a row to select", 480.0f, 220.0f);
    table->set_min_size({0.0f, 220.0f});
    table->set_max_size({10000.0f, 220.0f});
    table->set_columns({
        {"Name", 0.0f, ui::TableColumn::Align::Left},
        {"Type", 110.0f, ui::TableColumn::Align::Left},
        {"Size", 100.0f, ui::TableColumn::Align::Right},
        {"State", 90.0f, ui::TableColumn::Align::Center},
    });
    table->set_rows(table_rows());
    table->set_stable_gutter(true);
    table->set_striped(true);
    table->set_fill(true, false);
    data.add(std::move(table));

    auto tree = demo::help<ui::TreeView>("Expand or select a tree node", 320.0f, 300.0f);
    tree->set_min_size({0.0f, 300.0f});
    tree->set_max_size({10000.0f, 300.0f});
    ui::TreeNode root;
    root.title = "TreeView";
    root.expanded = true;
    for (const char* name : {"assets", "scenes", "scripts"}) {
        ui::TreeNode child;
        child.title = name;
        child.expanded = true;
        for (const char* leaf : {"a", "b"}) {
            ui::TreeNode item;
            item.title = std::string{name} + "/" + leaf;
            child.children.push_back(std::move(item));
        }
        root.children.push_back(std::move(child));
    }
    tree->set_roots({std::move(root)});
    tree->set_stable_gutter(true);
    tree->set_fill(true, false);
    data.add(std::move(tree));

    auto browser = demo::help<ui::FileBrowser>("Browse the font directory",
                                              glm::vec2{640.0f, 140.0f});
    browser->set_stable_gutter(true);
    browser->set_directory(xel::backend::asset_path("fonts").string());
    data.add(std::move(browser));
}
} // namespace demo::sections
