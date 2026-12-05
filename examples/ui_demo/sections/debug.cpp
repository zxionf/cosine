// DebugWindow section.
#include "sections/sections.hpp"

#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/typography.hpp"

#include <memory>
#include <string>

namespace demo::sections
{
namespace
{
void sync_state(const Demo& demo, ui::Label* state)
{
    if (state != nullptr) {
        state->set_text(demo.debug_window_visible() ? "state: open" : "state: closed");
    }
}
} // namespace

void build_debug(Demo& demo, ui::Vbox& column)
{
    auto& intro = group(column, "内置 DebugWindow");
    hint(intro,
         "调试窗口是 ui/widgets/composites/debug_window.hpp 里的预定义组件。"
         "它不依赖编辑器，任何使用 UIRoot 的应用都可以直接创建。");
    hint(intro,
         "左侧是整棵控件树，可以过滤、展开、悬停拾取或从树中锁定目标。"
         "右侧四个标签页分别展示属性、布局、字体和运行统计。");

    auto& actions = row(intro);
    auto state = std::make_unique<ui::Label>("state: closed");
    auto* state_ptr = state.get();
    auto toggle = std::make_unique<ui::Button>("打开 / 关闭调试窗口");
    toggle->set_on_click([&demo, state_ptr] {
        demo.toggle_debug_window();
        sync_state(demo, state_ptr);
    });
    actions.add(std::move(toggle));
    actions.add(std::move(state));

    auto& tabs = row(intro);
    const auto open_tab = [&demo, state_ptr, &tabs](const std::string& label, int index) {
        auto button = std::make_unique<ui::Button>(label);
        button->set_on_click([&demo, state_ptr, index] {
            demo.show_debug_window(index);
            sync_state(demo, state_ptr);
        });
        tabs.add(std::move(button));
    };
    open_tab("Inspect", 0);
    open_tab("Layout", 1);
    open_tab("Text", 2);
    open_tab("Stats", 3);

    auto& features = group(column, "四个页面");
    hint(features, "Inspect：角色、父节点、地址、位置、尺寸、Z、Flex、Padding、Margin、Visible、Enabled、Debug 等。");
    hint(features, "Layout：bounds、measured、content extent、LayoutSpec、盒模型、display/overflow 状态。");
    hint(features, "Text：字形框、行框、基线、advance、颜色和线宽，可作用于整个 UI 或目标子树。");
    hint(features, "Stats：节点数、隐藏数、树深度、目标子树规模、主题度量、帧时间与 draw stats。");

    auto& tips = group(column, "交互提示");
    hint(tips, "Pick hover：鼠标在控件上停留后自动选中，移入调试窗口本身不会覆盖目标。");
    hint(tips, "选中树中的节点会锁住目标；再次点击 Pick hover 或清空后继续跟随。");
    hint(tips, "F12 或顶栏的「调试」按钮可以随时打开 / 关闭。");
    hint(tips, "调试窗口自身不进入控件树，也不会被自己拾取。");
}
} // namespace demo::sections
