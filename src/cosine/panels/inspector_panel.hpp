#pragma once

#include "document/document.hpp"
#include "model/command.hpp"
#include "model/property.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/section.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace xel::editor
{
class CommitTextInput;

// 属性检查器：唯一的数据源是 Document 的选中节点
// 显示值读 evaluated_scene（动画在当前时间的求值结果） 与预览/导出统一；
// 修改基础属性走 SetPropertyValueCommand 已动画属性在当前时间自动打关键帧。
// 所有手势编辑经 Document transaction 合并为一条命令 取消时回滚。
class InspectorPanel
{
public:
    InspectorPanel(Document& document, std::function<void()> on_edited,
                   std::function<void(std::string)> status);
    ~InspectorPanel();

    // 交出面板控件（由外壳放进 Splitter）；之后本类只保留观察指针
    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }

    // 从 Document 的当前选中刷新所有行（订阅变更时也会调用）
    void sync();

    // 纹理路径提交：由编辑器上传并生成命令；返回是否成功
    void set_on_texture_path(std::function<bool(scene::NodeId, const std::string&)> handler)
    {
        on_texture_path_ = std::move(handler);
    }

private:
    // 一个 float 字段：属性元数据 + 控件
    struct FloatRow
    {
        ui::Section* section = nullptr;
        std::string label;
        float lo = 0.0f;
        float hi = 0.0f;
        float fallback = 0.0f;
        int precision = 1;
        std::string unit;
        bool resettable = false;
        model::PropertyId property = model::kInvalidProperty;
        std::function<float(const scene::Node&)> read;
        // 用当前属性值与新分量生成完整的新属性值（保留兄弟分量）
        std::function<model::PropertyValue(const model::PropertyValue&, float)> compose;
        ui::DragFloat* widget = nullptr;
    };

    // 属性手势编辑（float 拖动 / 色板 / 多行文本）
    struct PropertyEdit
    {
        bool active = false;
        scene::NodeId node = scene::kInvalidNode;
        model::PropertyId property = model::kInvalidProperty;
        model::PropertyValue before_value;
        model::PropertyValue after_value;
        bool animated = false;
        bool had_track = false;
        std::optional<model::Keyframe> before_key;
        float time = 0.0f;
        std::string label;
        Document::Transaction transaction;
    };

    struct NameEdit
    {
        bool active = false;
        scene::NodeId node = scene::kInvalidNode;
        std::string before;
        Document::Transaction transaction;
    };

    void build();
    void add_float(ui::Section& section, std::string label, float lo, float hi, int precision,
                   std::string unit, float fallback, bool resettable,
                   model::PropertyId property, std::function<float(const scene::Node&)> read,
                   std::function<model::PropertyValue(const model::PropertyValue&, float)> compose);
    void add_reset_button(ui::Section& section);
    void reset_transform();

    scene::Node* current() const;
    const scene::Node* current_display() const;

    bool begin_property_edit(model::PropertyId property, std::string label);
    void preview_property_edit(model::PropertyValue after);
    void commit_property_edit();
    void rollback_property_edit();
    void set_property_click(model::PropertyId property, model::PropertyValue after,
                            std::string label);

    void begin_name_edit();
    void preview_name_edit(const std::string& value);
    void commit_name_edit(const std::string& before, const std::string& after);

    Document* document_ = nullptr;
    std::function<void()> on_edited_;
    std::function<void(std::string)> status_;
    std::function<bool(scene::NodeId, const std::string&)> on_texture_path_;

    std::unique_ptr<ui::Node> owned_;
    ui::ScrollPanel* panel_ = nullptr;
    ui::Label* title_ = nullptr;
    ui::Label* hint_ = nullptr;

    ui::Section* node_section_ = nullptr;
    ui::Section* transform_section_ = nullptr;
    ui::Section* appearance_section_ = nullptr;
    ui::Section* text_section_ = nullptr;
    ui::Section* shape_section_ = nullptr;
    ui::Section* image_section_ = nullptr;
    ui::Section* camera_section_ = nullptr;

    CommitTextInput* name_input_ = nullptr;
    ui::Checkbox* visible_box_ = nullptr;
    ui::ColorInput* color_ = nullptr;
    CommitTextInput* content_input_ = nullptr;
    ui::Checkbox* ellipse_box_ = nullptr;
    CommitTextInput* texture_input_ = nullptr;
    ui::Label* texture_info_ = nullptr;

    std::deque<FloatRow> rows_;
    PropertyEdit property_edit_;
    NameEdit name_edit_;
};
} // namespace xel::editor
