// 单页控件总览 按控件类别分组
#include "sections/sections.hpp"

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
#include "ui/widgets/primitives/tooltip.hpp"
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
ui::Button& button(ui::Hbox& row, Demo& demo, const std::string& text)
{
    auto item = std::make_unique<ui::Button>(text);
    auto& ref = *item;
    ref.set_on_click([&demo, text] { demo.note(text); });
    row.add(std::move(item));
    return ref;
}

ui::ColorRect& swatch(ui::Node& parent, glm::vec4 color, float w, float h)
{
    auto item = std::make_unique<ui::ColorRect>(0.0f, 0.0f, w, h, color);
    auto& ref = *item;
    parent.add(std::move(item));
    return ref;
}

void semantic_row(ui::Node& parent, ui::Tone tone, const std::string& text)
{
    auto dot = std::make_unique<ui::ToneDot>(10.0f);
    dot->set_tone(tone);
    parent.add(std::move(dot));
    auto item = std::make_unique<ui::Label>(text);
    item->set_text_tone(tone);
    parent.add(std::move(item));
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
    button(buttons, demo, "Button");
    auto disabled = std::make_unique<ui::Button>("Disabled");
    disabled->set_enabled(false);
    buttons.add(std::move(disabled));
    buttons.add(std::make_unique<ui::Tag>("Tag"));
    buttons.add(std::make_unique<ui::Tag>("Tag 2"));

    auto& checks = row(basic);
    checks.add(std::make_unique<ui::Checkbox>("Checkbox", true));
    checks.add(std::make_unique<ui::Checkbox>("Unchecked", false));
    auto disabled_check = std::make_unique<ui::Checkbox>("Disabled", true);
    disabled_check->set_enabled(false);
    checks.add(std::move(disabled_check));

    auto& radios = row(basic);
    auto radio_group = std::make_unique<ui::RadioGroup>(180.0f);
    radio_group->set_align(ui::Align::top_left());
    radio_group->set_options({"Radio A", "Radio B", "Radio C"}, 0);
    radios.add(std::move(radio_group));
    auto radio_group2 = std::make_unique<ui::RadioGroup>(140.0f);
    radio_group2->set_align(ui::Align::top_left());
    radio_group2->set_options({"One", "Two"}, 1);
    radios.add(std::move(radio_group2));

    auto& progress = row(basic);
    auto determinate = std::make_unique<ui::Progress>(220.0f);
    determinate->set_value(0.42f);
    progress.add(std::move(determinate));
    auto indeterminate = std::make_unique<ui::Progress>(180.0f);
    indeterminate->set_indeterminate(true);
    progress.add(std::move(indeterminate));

    auto& tones = row(basic);
    semantic_row(tones, ui::Tone::Success, "Success");
    semantic_row(tones, ui::Tone::Warning, "Warning");
    semantic_row(tones, ui::Tone::Danger, "Danger");

    // 文本
    auto& text = group(demo, *right_column, "文本");
    text.add(std::make_unique<ui::Heading>("Heading 1", 1));
    text.add(std::make_unique<ui::Heading>("Heading 2", 2));
    text.add(std::make_unique<ui::Heading>("Heading 3", 3));
    text.add(std::make_unique<ui::Paragraph>(
        "Paragraph 中文 ABC 0123456789 这是一段用于演示自动换行的长文本"));
    text.add(std::make_unique<ui::Label>("Label"));
    auto ellipsis = std::make_unique<ui::Label>(
        "Label ellipsis XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX");
    ellipsis->set_max_lines(1);
    ellipsis->set_ellipsis(true);
    ellipsis->set_fill(true, false);
    text.add(std::move(ellipsis));

    auto& text_inputs = row(text);
    text_inputs.add(std::make_unique<ui::TextInput>("TextInput", 220.0f));
    auto multiline = std::make_unique<ui::TextInput>("Multiline\nTextInput", 220.0f);
    multiline->set_multiline(true);
    multiline->set_max_height(80.0f);
    text_inputs.add(std::move(multiline));

    // 输入
    auto& inputs = group(demo, *right_column, "输入");
    auto& numeric = row(inputs);
    auto drag = std::make_unique<ui::DragFloat>("DragFloat", 160.0f);
    drag->set_range(0.0f, 500.0f);
    drag->set_step(1.0f);
    drag->set_precision(0);
    drag->set_suffix(" px");
    drag->set_value(240.0f);
    numeric.add(std::move(drag));
    auto slider = std::make_unique<ui::Slider>(220.0f);
    slider->set_range(0.0f, 100.0f);
    slider->set_step(5.0f);
    slider->set_value(60.0f);
    numeric.add(std::move(slider));

    auto& pickers = row(inputs);
    auto color = std::make_unique<ui::ColorInput>("ColorInput", 260.0f);
    color->set_palette({
        {0.24f, 0.56f, 0.91f, 1.0f},
        {0.91f, 0.44f, 0.32f, 1.0f},
        {0.36f, 0.78f, 0.51f, 1.0f},
        {0.85f, 0.76f, 0.35f, 1.0f},
        {0.66f, 0.47f, 0.87f, 1.0f},
    });
    pickers.add(std::move(color));
    auto dropdown = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Dropdown", "Item 2", "Item 3"}, 0);
    pickers.add(std::move(dropdown));

    // 布局与容器
    auto& layout = group(demo, column, "布局与容器");
    auto grid = std::make_unique<ui::Grid>(0.0f, 0.0f, 0.0f, 0.0f);
    grid->set_columns(6);
    grid->set_spacing(6.0f, 6.0f);
    grid->set_fill(true, false);
    for (int i = 0; i < 12; ++i) {
        grid->add(std::make_unique<ui::ColorRect>(
            0.0f, 0.0f, 0.0f, 24.0f,
            glm::vec4{0.24f + 0.04f * static_cast<float>(i), 0.5f, 0.9f, 1.0f}));
    }
    layout.add(std::move(grid));

    auto wrap = std::make_unique<ui::Wrap>(0.0f, 0.0f, 0.0f, 0.0f);
    wrap->set_spacing(6.0f, 6.0f);
    wrap->set_fill(true, false);
    for (int i = 0; i < 16; ++i) {
        swatch(*wrap, glm::vec4{0.36f, 0.62f, 1.0f, 1.0f}, 48.0f, 20.0f);
    }
    layout.add(std::move(wrap));

    auto nested = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    nested->set_padding(8.0f);
    nested->set_spacing(4.0f);
    nested->set_cross_align(ui::Align::top_left());
    nested->set_fill(true, false);
    nested->add(std::make_unique<ui::Label>("Panel / Vbox / Hbox"));
    auto& nested_row = row(*nested);
    button(nested_row, demo, "Nested Button");
    nested_row.add(std::make_unique<ui::Spacer>(12.0f, 24.0f));
    nested_row.add(std::make_unique<ui::Label>("Spacer"));
    layout.add(std::move(nested));

    auto header = std::make_unique<ui::CollapsibleHeader>("CollapsibleHeader");
    layout.add(std::move(header));

    auto section = std::make_unique<ui::Section>("Section");
    section->add(std::make_unique<ui::Label>("Section content"));
    section->add(std::make_unique<ui::Button>("Section button"));
    layout.add(std::move(section));

    auto tabs = std::make_unique<ui::TabView>();
    tabs->set_fill(true, false);
    tabs->set_min_size({0.0f, 150.0f});
    tabs->set_page_fill(false);
    auto page_one = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    page_one->set_padding(8.0f);
    page_one->add(std::make_unique<ui::Label>("TabView page 1"));
    page_one->add(std::make_unique<ui::Button>("Page 1 button"));
    tabs->add_page("Tab 1", std::move(page_one));
    auto page_two = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    page_two->set_padding(8.0f);
    page_two->add(std::make_unique<ui::Label>("TabView page 2"));
    page_two->add(std::make_unique<ui::ColorRect>(0.0f, 0.0f, 120.0f, 24.0f,
                                                  glm::vec4{0.91f, 0.55f, 0.26f, 1.0f}));
    tabs->add_page("Tab 2", std::move(page_two));
    layout.add(std::move(tabs));

    auto splitter = std::make_unique<ui::Splitter>(0.0f, 0.0f,
                                                    ui::Splitter::Orientation::Horizontal);
    splitter->set_fill(true, false);
    splitter->set_min_size({0.0f, 110.0f});
    splitter->set_ratio(0.4f);
    auto left = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 110.0f);
    left->set_padding(8.0f);
    left->add(std::make_unique<ui::Label>("Splitter left"));
    auto right = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 110.0f);
    right->set_padding(8.0f);
    right->add(std::make_unique<ui::Label>("Splitter right"));
    splitter->set_panes(std::move(left), std::move(right));
    layout.add(std::move(splitter));

    auto hscroll = std::make_unique<ui::ScrollView>();
    hscroll->set_axis(ui::ScrollView::Axis::Both);
    hscroll->set_fill(true, false);
    hscroll->set_min_size({0.0f, 110.0f});
    hscroll->set_max_size({10000.0f, 110.0f});
    auto hcontent = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    hcontent->set_spacing(6.0f);
    for (int i = 0; i < 20; ++i) {
        swatch(*hcontent, glm::vec4{0.36f, 0.78f, 0.51f, 1.0f}, 80.0f, 80.0f);
    }
    hscroll->set_content(std::move(hcontent));
    layout.add(std::move(hscroll));

    // 数据视图
    auto& data = group(demo, column, "数据视图");
    auto table = std::make_unique<ui::Table>(480.0f, 220.0f);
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

    auto tree = std::make_unique<ui::TreeView>(320.0f, 300.0f);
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

    auto browser = std::make_unique<ui::FileBrowser>(glm::vec2{640.0f, 140.0f});
    browser->set_stable_gutter(true);
    browser->set_directory(xel::backend::asset_path("fonts").string());
    data.add(std::move(browser));

    // 媒体与图标
    auto& media = group(demo, column, "媒体与图标");
    auto& images = row(media);
    auto placeholder = std::make_unique<ui::Image>(160.0f, 96.0f);
    placeholder->set_background_visible(true);
    placeholder->set_border_visible(true);
    images.add(std::move(placeholder));
    auto contain = std::make_unique<ui::Image>(120.0f, 96.0f);
    contain->set_fit(ui::Image::Fit::Contain);
    contain->set_background_visible(true);
    images.add(std::move(contain));
    auto cover = std::make_unique<ui::Image>(120.0f, 96.0f);
    cover->set_fit(ui::Image::Fit::Cover);
    cover->set_background_visible(true);
    images.add(std::move(cover));

    auto& ruler_row = row(media);
    auto ruler = std::make_unique<ui::PreviewRuler>();
    ruler->set_duration(10.0f);
    ruler->set_time(3.0f);
    ruler->set_fill(true, false);
    ruler_row.add(std::move(ruler));

    auto& icons = row(media, 12.0f);
    for (const char* name : {"circle", "play", "plus", "gear", "arrow"}) {
        for (const float size : {16.0f, 24.0f, 32.0f, 48.0f}) {
            auto icon = std::make_unique<ui::Icon>(&demo.sdf_atlas(), demo.sdf_slot(),
                                                    name, size);
            icon->set_color(icons.ui_theme().text);
            icons.add(std::move(icon));
        }
    }

    auto& palette = row(media);
    for (int i = 0; i < 8; ++i) {
        const float t = static_cast<float>(i) / 7.0f;
        swatch(palette, glm::vec4{0.24f + t * 0.5f, 0.56f - t * 0.3f,
                                  0.91f - t * 0.4f, 1.0f}, 44.0f, 26.0f);
    }

    // 浮层
    auto& overlays = group(demo, *left_column, "浮层");
    auto& overlay_buttons = row(overlays);
    auto open_window = std::make_unique<ui::Button>("Window");
    open_window->set_on_click([&demo] {
        auto window = std::make_unique<ui::Window>("Window", glm::vec2{120.0f, 120.0f},
                                                   glm::vec2{320.0f, 220.0f});
        window->add(std::make_unique<ui::Label>("Window content"));
        demo.root().add(std::move(window));
    });
    overlay_buttons.add(std::move(open_window));

    auto modal = std::make_unique<ui::Button>("Modal Window");
    modal->set_on_click([&demo] {
        auto window = std::make_unique<ui::Window>("Modal Window", glm::vec2{200.0f, 140.0f},
                                                   glm::vec2{340.0f, 200.0f});
        window->add(std::make_unique<ui::Label>("Modal content"));
        window->set_modal(true);
        demo.root().add(std::move(window));
    });
    overlay_buttons.add(std::move(modal));

    auto dialog_button = std::make_unique<ui::Button>("Dialog");
    dialog_button->set_on_click([&demo] {
        auto dialog = std::make_unique<ui::Dialog>("Dialog", 360.0f);
        dialog->set_message("Dialog message");
        dialog->add_action("Cancel", [] {}, false);
        dialog->add_action("OK", [] {}, true);
        ui::show_dialog(demo.root(), std::move(dialog));
    });
    overlay_buttons.add(std::move(dialog_button));

    auto tooltip_button = std::make_unique<ui::Button>("Tooltip");
    tooltip_button->set_on_click([&demo] {
        auto item = std::make_unique<ui::Tooltip>("Tooltip");
        item->show_at({320.0f, 96.0f});
        demo.root().add(std::move(item));
    });
    overlay_buttons.add(std::move(tooltip_button));

    auto debug = std::make_unique<ui::Button>("DebugWindow");
    debug->set_on_click([&demo] { demo.toggle_debug_window(); });
    overlay_buttons.add(std::move(debug));
}
} // namespace demo::sections
