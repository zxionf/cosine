// 容器 布局 文本与媒体总览
#include "sections/sections.hpp"
#include "sections/help.hpp"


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

namespace demo::sections
{
namespace
{
void button(ui::Hbox& row, Demo& demo, const std::string& text)
{
    auto item = std::make_unique<ui::Button>(text);
    item->set_on_click([&demo, text] { demo.note(text); });
    row.add(std::move(item));
}

void swatch(ui::Node& parent, glm::vec4 color, float w, float h)
{
    parent.add(std::make_unique<ui::ColorRect>(0.0f, 0.0f, w, h, color));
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
} // namespace

void build_layout_page(Demo& demo, ui::Vbox& column)
{
    // 文本
    auto& text = group(demo, column, "文本与显示");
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

    auto& progress = row(text);
    auto determinate = std::make_unique<ui::Progress>(220.0f);
    determinate->set_value(0.42f);
    progress.add(std::move(determinate));
    auto indeterminate = std::make_unique<ui::Progress>(180.0f);
    indeterminate->set_indeterminate(true);
    progress.add(std::move(indeterminate));

    auto& tones = row(text);
    semantic_row(tones, ui::Tone::Success, "Success");
    semantic_row(tones, ui::Tone::Warning, "Warning");
    semantic_row(tones, ui::Tone::Danger, "Danger");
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

    auto section = demo::help<ui::Section>("Click header to collapse", "Section");
    section->add(std::make_unique<ui::Label>("Section content"));
    section->add(std::make_unique<ui::Button>("Section button"));
    layout.add(std::move(section));

    auto tabs = demo::help<ui::TabView>("Switch tab pages");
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

    auto splitter = demo::help<ui::Splitter>("Drag the divider", 0.0f, 0.0f,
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

    auto hscroll = demo::help<ui::ScrollView>("Scroll horizontally");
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
    auto ruler = demo::help<ui::PreviewRuler>("Click or drag to seek");
    ruler->set_duration(10.0f);
    ruler->set_time(3.0f);
    ruler->set_fill(true, false);
    ruler_row.add(std::move(ruler));

    auto& icons = row(media, 12.0f);
    for (const char* name : {"circle", "play", "plus", "gear", "arrow"}) {
        for (const float size : {16.0f, 24.0f, 32.0f, 48.0f}) {
            auto icon = std::make_unique<ui::Icon>(&demo.sdf_atlas(), demo.sdf_texture(),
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
}
} // namespace demo::sections
