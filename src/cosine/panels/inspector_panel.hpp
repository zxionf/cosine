#pragma once

#include "document/document.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/section.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_input.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace xel::editor
{
class CommitTextInput;

// 属性检查器：唯一的数据源是 Document 的选中节点。
// 分组（Node / Transform / Appearance / 类型专属）按节点类型显隐；
// 行编辑直接写节点，提交/拖动结束后入命令栈（可撤销）。
class InspectorPanel
{
public:
    InspectorPanel(Document& document, std::function<void()> on_edited,
                   std::function<void(std::string)> status);
    ~InspectorPanel();

    // 交出面板控件（由外壳放进 Splitter）；之后本类只保留观察指针。
    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }

    // 从 Document 的当前选中刷新所有行（订阅变更时也会调用）。
    void sync();

    // 纹理路径提交：由编辑器上传并生成命令；返回是否成功。
    void set_on_texture_path(std::function<bool(scene::NodeId, const std::string&)> handler)
    {
        on_texture_path_ = std::move(handler);
    }

private:
    // 一个 float 字段：元数据 + 读写 + 控件。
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
        std::function<float(const scene::Node&)> read;
        std::function<void(scene::Node&, float)> write;
        ui::DragFloat* widget = nullptr;
    };

    void build();
    void add_float(FloatRow row);
    FloatRow make_row(ui::Section& section, std::string label, float lo, float hi, int precision,
                      std::string unit, float fallback, bool resettable,
                      std::function<float(const scene::Node&)> read,
                      std::function<void(scene::Node&, float)> write);
    void add_reset_button(ui::Section& section);
    void reset_transform();

    scene::Node* current() const;
    void push_field(const FloatRow& row, float before, float after);
    void apply_node_visibility(bool value);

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

    std::vector<FloatRow> rows_;

    // 拖动开始时的值：整次拖动合成一条命令。
    float pending_before_ = 0.0f;
};
} // namespace xel::editor
