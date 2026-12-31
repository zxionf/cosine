#include "inspector_panel.hpp"

#include "model/command.hpp"
#include "shell/metrics.hpp"
#include "views/panel_header.hpp"
#include "views/preview_pane.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/section.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <format>
#include <utility>

namespace xel::editor
{
namespace
{
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
constexpr float kLimit = 4000.0f;

glm::vec2 vec2_or(const model::PropertyValue& value, glm::vec2 fallback)
{
    if (const auto* v = std::get_if<glm::vec2>(&value)) return *v;
    return fallback;
}

glm::vec4 vec4_or(const model::PropertyValue& value, glm::vec4 fallback)
{
    if (const auto* v = std::get_if<glm::vec4>(&value)) return *v;
    return fallback;
}
} // namespace

// 输入框：边输入边改值 失焦时把整次编辑补记成一条事务命令
class CommitTextInput final : public ui::TextInput
{
public:
    using ui::TextInput::TextInput;

    std::function<void()> began;
    std::function<void(const std::string&, const std::string&)> committed;

    void on_focus_gained() override
    {
        before_ = text();
        if (began) began();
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

const scene::Node* InspectorPanel::current_display() const
{
    const scene::NodeId id = document_->selected();
    return id == scene::kInvalidNode ? nullptr : document_->evaluated_scene().find(id);
}

bool InspectorPanel::begin_property_edit(model::PropertyId property, std::string label)
{
    if (property_edit_.active) return false;
    const scene::NodeId id = document_->selected();
    if (id == scene::kInvalidNode || document_->scene().find(id) == nullptr) return false;
    const auto before = document_->evaluated_property(id, property);
    if (!before.has_value()) return false;

    PropertyEdit edit;
    edit.active = true;
    edit.node = id;
    edit.property = property;
    edit.before_value = *before;
    edit.after_value = *before;
    edit.animated = document_->property_animated(id, property);
    edit.time = document_->player().time();
    edit.label = std::move(label);
    if (edit.animated) {
        if (const model::Track* track = document_->timeline().find_track(id, property)) {
            edit.had_track = true;
            if (const model::Keyframe* key = track->find_key(edit.time)) edit.before_key = *key;
        }
    }
    edit.transaction = document_->begin_transaction("edit " + edit.label);
    if (!edit.transaction.active()) return false;
    property_edit_ = std::move(edit);
    return true;
}

void InspectorPanel::preview_property_edit(model::PropertyValue after)
{
    if (!property_edit_.active) return;
    if (document_->scene().find(property_edit_.node) == nullptr) return;
    property_edit_.after_value = after;
    document_->preview_property(property_edit_.node, property_edit_.property, after,
                                property_edit_.time);
    if (on_edited_) on_edited_();
}

void InspectorPanel::commit_property_edit()
{
    if (!property_edit_.active) return;
    PropertyEdit edit = std::move(property_edit_);
    property_edit_ = PropertyEdit{};
    if (model::property_values_equal(edit.before_value, edit.after_value)) {
        edit.transaction.rollback();
        return;
    }

    std::unique_ptr<model::Command> command;
    if (edit.animated) {
        model::Keyframe key;
        key.time = edit.time;
        key.value = edit.after_value;
        if (edit.before_key.has_value()) {
            key.easing = edit.before_key->easing;
            key.custom = edit.before_key->custom;
        }
        command = std::make_unique<model::SetKeyValueCommand>(
            edit.node, edit.property, edit.before_key, edit.had_track, key);
    } else {
        command = std::make_unique<model::SetPropertyValueCommand>(
            edit.node, edit.property, edit.before_value, edit.after_value);
    }
    const std::string label = edit.label;
    edit.transaction.commit(std::move(command));
    if (status_) status_("edited " + label);
}

void InspectorPanel::rollback_property_edit()
{
    if (!property_edit_.active) return;
    PropertyEdit edit = std::move(property_edit_);
    property_edit_ = PropertyEdit{};
    edit.transaction.rollback();
}

void InspectorPanel::set_property_click(model::PropertyId property, model::PropertyValue after,
                                        std::string label)
{
    const scene::NodeId node = document_->selected();
    if (node == scene::kInvalidNode || document_->scene().find(node) == nullptr) return;
    auto before = document_->evaluated_property(node, property);
    if (!before.has_value()) return;
    if (model::property_values_equal(*before, after)) return;

    if (document_->property_animated(node, property)) {
        const float time = document_->player().time();
        std::optional<model::Keyframe> before_key;
        if (const model::Track* track = document_->timeline().find_track(node, property)) {
            if (const model::Keyframe* key = track->find_key(time)) before_key = *key;
        }
        model::Keyframe key;
        key.time = time;
        key.value = after;
        if (before_key.has_value()) {
            key.easing = before_key->easing;
            key.custom = before_key->custom;
        }
        document_->push(std::make_unique<model::SetKeyValueCommand>(
            node, property, before_key, true, key));
    } else {
        const auto base_before = document_->scene().get_property(node, property);
        if (!base_before.has_value()) return;
        document_->push(std::make_unique<model::SetPropertyValueCommand>(
            node, property, *base_before, after));
    }
    if (status_) status_("edited " + label);
}

void InspectorPanel::begin_name_edit()
{
    if (name_edit_.active) return;
    const scene::NodeId id = document_->selected();
    const scene::Node* node = id == scene::kInvalidNode ? nullptr : document_->scene().find(id);
    if (node == nullptr) return;
    NameEdit edit;
    edit.active = true;
    edit.node = id;
    edit.before = node->name;
    edit.transaction = document_->begin_transaction("rename node");
    if (!edit.transaction.active()) return;
    name_edit_ = std::move(edit);
}

void InspectorPanel::preview_name_edit(const std::string& value)
{
    if (!name_edit_.active) return;
    if (scene::Node* node = document_->scene().find(name_edit_.node)) node->name = value;
    if (on_edited_) on_edited_();
}

void InspectorPanel::commit_name_edit(const std::string& before, const std::string& after)
{
    if (!name_edit_.active) return;
    NameEdit edit = std::move(name_edit_);
    name_edit_ = NameEdit{};
    if (before == after) {
        edit.transaction.rollback();
        return;
    }
    edit.transaction.commit(
        std::make_unique<model::RenameNodeCommand>(edit.node, before, after));
    if (status_) status_("renamed node");
}

void InspectorPanel::add_float(
    ui::Section& section, std::string label, float lo, float hi, int precision, std::string unit,
    float fallback, bool resettable, model::PropertyId property,
    std::function<float(const scene::Node&)> read,
    std::function<model::PropertyValue(const model::PropertyValue&, float)> compose)
{
    FloatRow row;
    row.section = &section;
    row.label = label;
    row.lo = lo;
    row.hi = hi;
    row.fallback = fallback;
    row.precision = precision;
    row.unit = unit;
    row.resettable = resettable;
    row.property = property;
    row.read = std::move(read);
    row.compose = std::move(compose);
    rows_.push_back(std::move(row));
    FloatRow* stored = &rows_.back();

    auto row_box = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f,
                                              ui::theme().property_row_height);
    row_box->set_padding(0.0f);
    row_box->set_spacing(8.0f);
    row_box->set_cross_align(ui::Align::center_left());
    row_box->set_fill(true, false);
    auto field_label = std::make_unique<ui::Label>(stored->label);
    field_label->set_text_color(ui::theme().text_muted);
    field_label->set_min_size({104.0f, 0.0f});
    row_box->add(std::move(field_label));

    auto drag = std::make_unique<ui::DragFloat>(stored->label,
                                                metrics::kPropertyRowWidth - 112.0f);
    drag->set_show_label(false);
    drag->set_range(stored->lo, stored->hi);
    drag->set_precision(stored->precision);
    drag->set_suffix(stored->unit);
    drag->set_enabled(false);

    drag->set_on_change([this, stored](float value) {
        if (!property_edit_.active) {
            const scene::NodeId id = document_->selected();
            const auto current = document_->evaluated_property(id, stored->property);
            if (!current.has_value()) return;
            const model::PropertyValue after = stored->compose(*current, value);
            if (model::property_values_equal(*current, after)) return;
            if (!begin_property_edit(stored->property, stored->label)) return;
        }
        if (!property_edit_.active || property_edit_.property != stored->property) return;
        auto current = document_->evaluated_property(property_edit_.node, stored->property);
        if (!current.has_value()) current = property_edit_.after_value;
        preview_property_edit(stored->compose(*current, value));
    });
    drag->set_on_drag_end([this, stored] {
        if (property_edit_.active && property_edit_.property == stored->property) {
            commit_property_edit();
        }
    });
    drag->set_on_commit([this, stored](float, float) {
        if (!property_edit_.active) {
            if (!begin_property_edit(stored->property, stored->label)) return;
        }
        if (property_edit_.active && property_edit_.property == stored->property) {
            commit_property_edit();
        }
    });

    stored->widget = drag.get();
    row_box->add(std::move(drag));
    section.add(std::move(row_box));
}

void InspectorPanel::add_reset_button(ui::Section& section)
{
    auto reset = std::make_unique<ui::Button>("Reset Transform", [this] { reset_transform(); },
                                              ui::ButtonVariant::Ghost);
    reset->set_fill(false, false);
    section.add(std::move(reset));
}

void InspectorPanel::reset_transform()
{
    const scene::NodeId id = document_->selected();
    const scene::Node* base = current();
    if (base == nullptr || id == scene::kInvalidNode) return;

    struct ResetSpec
    {
        model::PropertyId property;
        model::PropertyValue fallback;
    };
    const ResetSpec specs[] = {
        {model::prop::Position, model::PropertyValue{glm::vec2{0.0f, 0.0f}}},
        {model::prop::Rotation, model::PropertyValue{0.0f}},
        {model::prop::Scale, model::PropertyValue{glm::vec2{1.0f, 1.0f}}},
    };

    std::vector<std::unique_ptr<model::Command>> children;
    for (const ResetSpec& spec : specs) {
        const auto current_value = document_->evaluated_property(id, spec.property);
        if (!current_value.has_value()
            || model::property_values_equal(*current_value, spec.fallback)) {
            continue;
        }
        if (document_->property_animated(id, spec.property)) {
            const float time = document_->player().time();
            std::optional<model::Keyframe> before_key;
            if (const model::Track* track =
                    document_->timeline().find_track(id, spec.property)) {
                if (const model::Keyframe* key = track->find_key(time)) before_key = *key;
            }
            model::Keyframe key;
            key.time = time;
            key.value = spec.fallback;
            if (before_key.has_value()) {
                key.easing = before_key->easing;
                key.custom = before_key->custom;
            }
            children.push_back(std::make_unique<model::SetKeyValueCommand>(
                id, spec.property, before_key, true, key));
        } else {
            const auto base_value = document_->scene().get_property(id, spec.property);
            if (!base_value.has_value()) continue;
            children.push_back(std::make_unique<model::SetPropertyValueCommand>(
                id, spec.property, *base_value, spec.fallback));
        }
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
    // 属性面板贴边铺满 内部内容自己留 8px 呼吸空间
    if (panel_->content() != nullptr) panel_->content()->set_padding(10.0f);

    auto hint = std::make_unique<ui::Label>(
        "Select a node in the Scene tree to edit its properties.");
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
    name_input_->began = [this] { begin_name_edit(); };
    name_input_->set_on_change([this](const std::string& value) {
        if (!name_edit_.active) begin_name_edit();
        if (name_edit_.active) preview_name_edit(value);
    });
    name_input_->committed = [this](const std::string& before, const std::string& after) {
        commit_name_edit(before, after);
    };
    node_section_->add(std::move(name));

    auto visible = std::make_unique<ui::Checkbox>("Visible", true, [this](bool value) {
        set_property_click(model::prop::Visible, model::PropertyValue{value}, "Visible");
    });
    visible_box_ = visible.get();
    node_section_->add(std::move(visible));

    // Transform
    transform_section_ = add_section("Transform");
    add_float(*transform_section_, "Pos X", -kLimit, kLimit, 1, " px", 0.0f, true,
              model::prop::Position,
              [](const scene::Node& n) { return n.transform.position.x; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 p = vec2_or(cur, {0.0f, 0.0f});
                  p.x = v;
                  return model::PropertyValue{p};
              });
    add_float(*transform_section_, "Pos Y", -kLimit, kLimit, 1, " px", 0.0f, true,
              model::prop::Position,
              [](const scene::Node& n) { return n.transform.position.y; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 p = vec2_or(cur, {0.0f, 0.0f});
                  p.y = v;
                  return model::PropertyValue{p};
              });
    add_float(*transform_section_, "Rotation", -360.0f, 360.0f, 1, " deg", 0.0f, true,
              model::prop::Rotation,
              [](const scene::Node& n) { return n.transform.rotation * kRadToDeg; },
              [](const model::PropertyValue&, float v) {
                  return model::PropertyValue{v * kDegToRad};
              });
    add_float(*transform_section_, "Scale X", 0.01f, 100.0f, 2, " x", 1.0f, true,
              model::prop::Scale,
              [](const scene::Node& n) { return n.transform.scale.x; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 s = vec2_or(cur, {1.0f, 1.0f});
                  s.x = v;
                  return model::PropertyValue{s};
              });
    add_float(*transform_section_, "Scale Y", 0.01f, 100.0f, 2, " x", 1.0f, true,
              model::prop::Scale,
              [](const scene::Node& n) { return n.transform.scale.y; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 s = vec2_or(cur, {1.0f, 1.0f});
                  s.y = v;
                  return model::PropertyValue{s};
              });
    add_float(*transform_section_, "Size W", 0.0f, kLimit, 1, " px", 0.0f, false,
              model::prop::Size,
              [](const scene::Node& n) { return n.size.x; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 s = vec2_or(cur, {0.0f, 0.0f});
                  s.x = v;
                  return model::PropertyValue{s};
              });
    add_float(*transform_section_, "Size H", 0.0f, kLimit, 1, " px", 0.0f, false,
              model::prop::Size,
              [](const scene::Node& n) { return n.size.y; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec2 s = vec2_or(cur, {0.0f, 0.0f});
                  s.y = v;
                  return model::PropertyValue{s};
              });
    add_reset_button(*transform_section_);

    // Appearance：色板（只改 RGB）+ 独立 alpha
    appearance_section_ = add_section("Appearance");
    auto color = std::make_unique<ui::ColorInput>("Color", metrics::kPropertyRowWidth);
    color_ = color.get();
    color_->set_enabled(false);
    color_->set_on_change([this](glm::vec4 value) {
        const scene::NodeId id = property_edit_.active ? property_edit_.node : document_->selected();
        const auto current = document_->evaluated_property(id, model::prop::Color);
        if (!current.has_value()) return;
        const glm::vec4 base = vec4_or(*current, glm::vec4{1.0f, 1.0f, 1.0f, 1.0f});
        const model::PropertyValue after{glm::vec4{value.r, value.g, value.b, base.a}};
        if (!property_edit_.active) {
            if (model::property_values_equal(*current, after)) return;
            if (!begin_property_edit(model::prop::Color, "Color")) return;
        }
        if (!property_edit_.active || property_edit_.property != model::prop::Color) return;
        preview_property_edit(after);
    });
    color_->set_on_commit([this](glm::vec4, glm::vec4) {
        if (property_edit_.active && property_edit_.property == model::prop::Color) {
            commit_property_edit();
        }
    });
    appearance_section_->add(std::move(color));
    add_float(*appearance_section_, "Alpha", 0.0f, 1.0f, 2, "", 1.0f, false,
              model::prop::Color,
              [](const scene::Node& n) { return n.color.a; },
              [](const model::PropertyValue& cur, float v) {
                  glm::vec4 c = vec4_or(cur, {1.0f, 1.0f, 1.0f, 1.0f});
                  c.a = v;
                  return model::PropertyValue{c};
              });

    // Text：内容 + 字号
    text_section_ = add_section("Text");
    auto content = std::make_unique<CommitTextInput>("", metrics::kPropertyRowWidth);
    content->set_multiline(true);
    content->set_max_height(120.0f);
    content_input_ = content.get();
    content_input_->began = [this] {
        if (!property_edit_.active) begin_property_edit(model::prop::Text, "Text");
    };
    content_input_->set_on_change([this](const std::string& value) {
        if (!property_edit_.active) {
            if (!begin_property_edit(model::prop::Text, "Text")) return;
        }
        if (property_edit_.active && property_edit_.property == model::prop::Text) {
            preview_property_edit(model::PropertyValue{value});
        }
    });
    content_input_->committed = [this](const std::string&, const std::string&) {
        if (property_edit_.active && property_edit_.property == model::prop::Text) {
            commit_property_edit();
        }
    };
    text_section_->add(std::move(content));
    add_float(*text_section_, "Text Size", 4.0f, 256.0f, 1, " px", 16.0f, false,
              model::prop::TextSize,
              [](const scene::Node& n) { return n.text_size; },
              [](const model::PropertyValue&, float v) { return model::PropertyValue{v}; });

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
    auto info = std::make_unique<ui::Label>("(no texture)");
    texture_info_ = info.get();
    image_section_->add(std::move(info));

    // Camera：缩放
    camera_section_ = add_section("Camera");
    add_float(*camera_section_, "Zoom", 0.01f, 100.0f, 2, " x", 1.0f, true,
              model::prop::Zoom,
              [](const scene::Node& n) { return n.zoom; },
              [](const model::PropertyValue&, float v) { return model::PropertyValue{v}; });

    panel_->set_min_size({240.0f, 200.0f});

    auto pane = std::make_unique<PreviewPane>(std::move(panel), nullptr, 0.0f);
    auto header = std::make_unique<PanelHeader>("Properties", metrics::kPanelHeaderHeight);
    title_ = header->title_label();
    pane->set_header(std::move(header), metrics::kPanelHeaderHeight);
    owned_ = std::move(pane);
}

void InspectorPanel::sync()
{
    const scene::NodeId selected = document_->selected();
    if (property_edit_.active && property_edit_.node != selected) rollback_property_edit();
    if (name_edit_.active && name_edit_.node != selected) {
        NameEdit edit = std::move(name_edit_);
        name_edit_ = NameEdit{};
        edit.transaction.rollback();
    }

    const scene::Node* node = current();
    const scene::Node* display = current_display();
    const bool has = node != nullptr && display != nullptr;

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
    if (!name_edit_.active && name_input_->text() != node->name) name_input_->set_text(node->name);
    visible_box_->set_enabled(true);
    visible_box_->set_checked(display->visible);

    for (FloatRow& row : rows_) {
        if (row.widget == nullptr) continue;
        row.widget->set_enabled(true);
        if (property_edit_.active && property_edit_.node == selected
            && property_edit_.property == row.property) {
            continue;
        }
        row.widget->set_value(row.read(*display));
    }

    color_->set_enabled(true);
    if (!(property_edit_.active && property_edit_.node == selected
          && property_edit_.property == model::prop::Color)) {
        color_->set_value(display->color);
    }

    const bool is_text = node->type == scene::NodeType::Text;
    const bool is_shape = node->type == scene::NodeType::Shape;
    const bool is_image = node->type == scene::NodeType::Image;
    const bool is_camera = node->type == scene::NodeType::Camera;

    text_section_->set_visible(is_text);
    if (is_text && !(property_edit_.active && property_edit_.node == selected
                     && property_edit_.property == model::prop::Text)) {
        if (content_input_->text() != display->text) content_input_->set_text(display->text);
    }

    shape_section_->set_visible(is_shape);
    if (is_shape) ellipse_box_->set_checked(node->ellipse);

    image_section_->set_visible(is_image);
    if (is_image) {
        texture_input_->set_enabled(true);
        if (texture_input_->text() != node->texture_path) {
            texture_input_->set_text(node->texture_path);
        }
        texture_info_->set_text(node->texture_id == 0
                                    ? "(no texture)"
                                    : std::format("slot {} gen {}",
                                                  graphics::texture_handle_slot(node->texture_id),
                                                  graphics::texture_handle_generation(node->texture_id)));
    }

    camera_section_->set_visible(is_camera);
}
} // namespace xel::editor
