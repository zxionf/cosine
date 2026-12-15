#include "inspector_panel.hpp"

#include "model/command.hpp"
#include "shell/metrics.hpp"
#include "views/preview_pane.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace xel::editor
{
namespace
{
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
constexpr float kLimit = 4000.0f;
} // namespace

// 输入框：边输入边改值 失焦时把整次编辑补记成一条命令
class CommitTextInput final : public ui::TextInput
{
public:
    using ui::TextInput::TextInput;

    std::function<void(const std::string&, const std::string&)> committed;

    void on_focus_gained() override
    {
        before_ = text();
        ui::TextInput::on_focus_gained();
    }

    void on_focus_lost() override
    {
        ui::TextInput::on_focus_lost();
        const std::string after = text();
        if (committed && after != before_) committed(before_, after);
        before_ = after;
    }

private:
    std::string before_;
};

InspectorPanel::InspectorPanel(Document& document, std::function<void()> on_edited,
                               std::function<void(std::string)> status)
    : document_(&document), on_edited_(std::move(on_edited)), status_(std::move(status))
{
    build();

    document_->on_model_changed([this] { sync(); });
    document_->on_selection_changed([this] { sync(); });
    sync();
}

InspectorPanel::~InspectorPanel() = default;

scene::Node* InspectorPanel::current() const
{
    const scene::NodeId id = document_->selected();
    return id == scene::kInvalidNode ? nullptr : document_->scene().find(id);
}

void InspectorPanel::push_field(const FloatRow& row, float before, float after)
{
    const scene::NodeId id = document_->selected();
    if (id == scene::kInvalidNode) return;
    document_->push(
        std::make_unique<model::SetNodeFieldCommand>(id, row.label, row.write, before, after));
}

InspectorPanel::FloatRow InspectorPanel::make_row(
    ui::Section& section, std::string label, float lo, float hi, int precision, std::string unit,
    float fallback, bool resettable, std::function<float(const scene::Node&)> read,
    std::function<void(scene::Node&, float)> write)
{
    const std::string row_label = label;
    auto drag = std::make_unique<ui::DragFloat>(std::move(label), metrics::kPropertyRowWidth);
    drag->set_range(lo, hi);
    drag->set_precision(precision);
    drag->set_suffix(std::move(unit));
    drag->set_enabled(false);

    drag->set_on_drag_begin([this, read] {
        if (const scene::Node* node = current()) pending_before_ = read(*node);
    });
    drag->set_on_change([this, write](float value) {
        if (scene::Node* node = current()) {
            write(*node, value);
            if (on_edited_) on_edited_();
        }
    });

    ui::DragFloat* widget = drag.get();
    drag->set_on_drag_end([this, write, widget, row_label] {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        document_->push(std::make_unique<model::SetNodeFieldCommand>(
            id, row_label, write, pending_before_, widget->value()));
        if (status_) status_("edited " + row_label);
    });
    drag->set_on_commit([this, write, row_label](float before, float after) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        document_->push(
            std::make_unique<model::SetNodeFieldCommand>(id, row_label, write, before, after));
        if (status_) status_("edited " + row_label);
    });

    section.add(std::move(drag));

    FloatRow row;
    row.section = &section;
    row.label = row_label;
    row.lo = lo;
    row.hi = hi;
    row.fallback = fallback;
    row.precision = precision;
    row.resettable = resettable;
    row.read = std::move(read);
    row.write = std::move(write);
    row.widget = widget;
    return row;
}

void InspectorPanel::add_reset_button(ui::Section& section)
{
    auto reset = std::make_unique<ui::Button>("Reset Transform", [this] { reset_transform(); });
    reset->set_fill(true, false);
    section.add(std::move(reset));
}

void InspectorPanel::reset_transform()
{
    scene::Node* node = current();
    const scene::NodeId id = document_->selected();
    if (node == nullptr || id == scene::kInvalidNode) return;

    std::vector<std::unique_ptr<model::Command>> children;
    for (const FloatRow& row : rows_) {
        if (!row.resettable || !row.read) continue;
        const float value = row.read(*node);
        if (std::fabs(value - row.fallback) < 1.0e-4f) continue;
        children.push_back(std::make_unique<model::SetNodeFieldCommand>(
            id, row.label, row.write, value, row.fallback));
    }
    if (children.empty()) {
        if (status_) status_("transform is already default");
        return;
    }
    if (children.size() == 1) {
        document_->push(std::move(children.front()));
    } else {
        document_->push(std::make_unique<model::CompoundCommand>(std::move(children)));
    }
    if (status_) status_("transform reset");
}

void InspectorPanel::build()
{
    auto panel = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, metrics::kPropertyWidth, 400.0f);
    panel_ = panel.get();

    auto hint = std::make_unique<ui::Label>(
        "Select a node in the Scene tree to edit its properties.", 14.0f);
    hint->set_wrap(true);
    hint_ = hint.get();
    panel_->add(std::move(hint));

    auto add_section = [this](const char* name) {
        auto section = std::make_unique<ui::Section>(name);
        ui::Section* raw = section.get();
        panel_->add(std::move(section));
        return raw;
    };

    // Node：名称与可见性
    node_section_ = add_section("Node");
    auto name = std::make_unique<CommitTextInput>("", metrics::kPropertyRowWidth);
    name_input_ = name.get();
    name_input_->set_on_change([this](const std::string& value) {
        if (scene::Node* node = current()) {
            node->name = value;
            if (on_edited_) on_edited_();
        }
    });
    name_input_->committed = [this](const std::string& before, const std::string& after) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode || before == after) return;
        document_->push(std::make_unique<model::RenameNodeCommand>(id, before, after));
        document_->touch_structure();
        if (status_) status_("renamed node");
    };
    node_section_->add(std::move(name));

    auto visible = std::make_unique<ui::Checkbox>("Visible", true, [this](bool value) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        document_->push(std::make_unique<model::SetNodeFlagCommand>(
            id, "set visible", [](const scene::Node& n) { return n.visible; },
            [](scene::Node& n, bool v) { n.visible = v; }, value));
    });
    visible_box_ = visible.get();
    node_section_->add(std::move(visible));

    // Transform
    transform_section_ = add_section("Transform");
    rows_.push_back(make_row(*transform_section_, "Pos X", -kLimit, kLimit, 1, " px", 0.0f, true,
                             [](const scene::Node& n) { return n.transform.position.x; },
                             [](scene::Node& n, float v) { n.transform.position.x = v; }));
    rows_.push_back(make_row(*transform_section_, "Pos Y", -kLimit, kLimit, 1, " px", 0.0f, true,
                             [](const scene::Node& n) { return n.transform.position.y; },
                             [](scene::Node& n, float v) { n.transform.position.y = v; }));
    rows_.push_back(make_row(*transform_section_, "Rotation", -360.0f, 360.0f, 1, " deg", 0.0f,
                             true,
                             [](const scene::Node& n) { return n.transform.rotation * kRadToDeg; },
                             [](scene::Node& n, float v) { n.transform.rotation = v * kDegToRad; }));
    rows_.push_back(make_row(*transform_section_, "Scale X", 0.01f, 100.0f, 2, " x", 1.0f, true,
                             [](const scene::Node& n) { return n.transform.scale.x; },
                             [](scene::Node& n, float v) { n.transform.scale.x = v; }));
    rows_.push_back(make_row(*transform_section_, "Scale Y", 0.01f, 100.0f, 2, " x", 1.0f, true,
                             [](const scene::Node& n) { return n.transform.scale.y; },
                             [](scene::Node& n, float v) { n.transform.scale.y = v; }));
    rows_.push_back(make_row(*transform_section_, "Size W", 0.0f, kLimit, 1, " px", 0.0f, false,
                             [](const scene::Node& n) { return n.size.x; },
                             [](scene::Node& n, float v) { n.size.x = v; }));
    rows_.push_back(make_row(*transform_section_, "Size H", 0.0f, kLimit, 1, " px", 0.0f, false,
                             [](const scene::Node& n) { return n.size.y; },
                             [](scene::Node& n, float v) { n.size.y = v; }));
    add_reset_button(*transform_section_);

    // Appearance：色板（只改 RGB）+ 独立 alpha
    appearance_section_ = add_section("Appearance");
    auto color = std::make_unique<ui::ColorInput>("Color", metrics::kPropertyRowWidth);
    color_ = color.get();
    color_->set_enabled(false);
    color_->set_on_change([this](glm::vec4 value) {
        if (scene::Node* node = current()) {
            node->color = glm::vec4{value.r, value.g, value.b, node->color.a};
            if (on_edited_) on_edited_();
        }
    });
    color_->set_on_commit([this](glm::vec4 before, glm::vec4 after) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        if (const scene::Node* node = document_->scene().find(id)) {
            before.a = node->color.a;
            after.a = node->color.a;
        }
        document_->push(std::make_unique<model::SetNodeColorCommand>(id, before, after));
        if (status_) status_("edited Color");
    });
    appearance_section_->add(std::move(color));
    rows_.push_back(make_row(*appearance_section_, "Alpha", 0.0f, 1.0f, 2, "", 1.0f, false,
                             [](const scene::Node& n) { return n.color.a; },
                             [](scene::Node& n, float v) { n.color.a = v; }));

    // Text：内容 + 字号
    text_section_ = add_section("Text");
    auto content = std::make_unique<CommitTextInput>("", metrics::kPropertyRowWidth);
    content->set_multiline(true);
    content->set_max_height(120.0f);
    content_input_ = content.get();
    content_input_->set_on_change([this](const std::string& value) {
        if (scene::Node* node = current()) {
            node->text = value;
            if (on_edited_) on_edited_();
        }
    });
    content_input_->committed = [this](const std::string& before, const std::string& after) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode || before == after) return;
        document_->push(std::make_unique<model::SetNodeTextCommand>(id, before, after));
        if (status_) status_("edited Text");
    };
    text_section_->add(std::move(content));
    rows_.push_back(make_row(*text_section_, "Text Size", 4.0f, 256.0f, 1, " px", 16.0f, false,
                             [](const scene::Node& n) { return n.text_size; },
                             [](scene::Node& n, float v) { n.text_size = v; }));

    // Shape：椭圆开关
    shape_section_ = add_section("Shape");
    auto ellipse = std::make_unique<ui::Checkbox>("Ellipse", false, [this](bool value) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        document_->push(std::make_unique<model::SetNodeFlagCommand>(
            id, "set ellipse", [](const scene::Node& n) { return n.ellipse; },
            [](scene::Node& n, bool v) { n.ellipse = v; }, value));
    });
    ellipse_box_ = ellipse.get();
    shape_section_->add(std::move(ellipse));

    // Image：纹理路径 + 槽信息
    image_section_ = add_section("Image");
    auto texture = std::make_unique<CommitTextInput>("", metrics::kPropertyRowWidth);
    texture_input_ = texture.get();
    texture_input_->committed = [this](const std::string&, const std::string& after) {
        const scene::NodeId id = document_->selected();
        if (id == scene::kInvalidNode) return;
        if (after.empty() || !on_texture_path_ || !on_texture_path_(id, after)) {
            if (status_) status_("texture not changed");
            sync();
        }
    };
    image_section_->add(std::move(texture));
    auto info = std::make_unique<ui::Label>("(no texture)", 14.0f);
    texture_info_ = info.get();
    image_section_->add(std::move(info));

    // Camera：缩放
    camera_section_ = add_section("Camera");
    rows_.push_back(make_row(*camera_section_, "Zoom", 0.01f, 100.0f, 2, " x", 1.0f, true,
                             [](const scene::Node& n) { return n.zoom; },
                             [](scene::Node& n, float v) { n.zoom = v; }));

    panel_->set_min_size({240.0f, 200.0f});

    auto pane = std::make_unique<PreviewPane>(std::move(panel), nullptr, 0.0f);
    auto header = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 28.0f);
    header->set_padding(8.0f);
    header->set_spacing(6.0f);
    header->set_cross_align(ui::Align::center_left());
    auto title = std::make_unique<ui::Label>("Properties", 14.0f);
    title_ = title.get();
    header->add(std::move(title));
    auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push->set_flex_grow(1.0f);
    header->add(std::move(push));
    pane->set_header(std::move(header), 28.0f);
    owned_ = std::move(pane);
}

void InspectorPanel::sync()
{
    scene::Node* node = current();
    const bool has = node != nullptr;

    hint_->set_visible(!has);
    node_section_->set_visible(has);
    transform_section_->set_visible(has);
    appearance_section_->set_visible(has);

    if (!has) {
        title_->set_text("Properties — no selection");
        for (FloatRow& row : rows_) {
            if (row.widget != nullptr) row.widget->set_enabled(false);
        }
        color_->set_enabled(false);
        name_input_->set_enabled(false);
        visible_box_->set_enabled(false);
        text_section_->set_visible(false);
        shape_section_->set_visible(false);
        image_section_->set_visible(false);
        camera_section_->set_visible(false);
        return;
    }

    const std::string name = node->name.empty() ? ("node " + std::to_string(node->id)) : node->name;
    title_->set_text("Properties — " + name);

    name_input_->set_enabled(true);
    name_input_->set_text(node->name);
    visible_box_->set_enabled(true);
    visible_box_->set_checked(node->visible);

    for (FloatRow& row : rows_) {
        if (row.widget == nullptr) continue;
        row.widget->set_enabled(true);
        row.widget->set_value(row.read(*node));
    }

    color_->set_enabled(true);
    color_->set_value(node->color);

    const bool is_text = node->type == scene::NodeType::Text;
    const bool is_shape = node->type == scene::NodeType::Shape;
    const bool is_image = node->type == scene::NodeType::Image;
    const bool is_camera = node->type == scene::NodeType::Camera;

    text_section_->set_visible(is_text);
    if (is_text) content_input_->set_text(node->text);

    shape_section_->set_visible(is_shape);
    if (is_shape) ellipse_box_->set_checked(node->ellipse);

    image_section_->set_visible(is_image);
    if (is_image) {
        texture_input_->set_enabled(true);
        texture_input_->set_text(node->texture_path);
        texture_info_->set_text(node->texture_id == 0
                                    ? "(no texture)"
                                    : std::format("slot {} gen {}",
                                                  graphics::texture_handle_slot(node->texture_id),
                                                  graphics::texture_handle_generation(node->texture_id)));
    }

    camera_section_->set_visible(is_camera);
}
} // namespace xel::editor
