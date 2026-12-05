#include "events/event.hpp"
#include "ui/system/root.hpp"
#include "ui/system/ui_system.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <cassert>
#include <memory>
#include <vector>

using namespace xel;

namespace
{
void move(ui::UISystem& system, glm::vec2 pos)
{
    event::InputEvent event;
    event.type = event::InputEvent::Type::MouseMove;
    event.mouse_pos = pos;
    system.dispatch(event);
}
} // namespace

int main()
{
    auto root = std::make_unique<ui::UIRoot>(0.0f, 0.0f, 900.0f, 600.0f);
    auto button = std::make_unique<ui::Button>("Target");
    button->set_pos(600.0f, 40.0f);
    button->set_size(120.0f, 32.0f);
    ui::Button* target = button.get();
    root->add(std::move(button));

    ui::UISystem system(std::move(root));
    system.tick();

    ui::DebugWindow::Options options;
    options.position = {20.0f, 20.0f};
    options.size = {560.0f, 360.0f};
    options.visible = true;
    options.hover_delay = 0.0f;
    ui::DebugWindow debug(*system.root(), options);
    system.tick();

    assert(debug.visible());
    assert(debug.window() != nullptr);
    assert(debug.tree_view() != nullptr);
    assert(debug.tabs() != nullptr);
    assert(debug.tabs()->page_count() == 4);
    debug.set_active_tab(3);
    assert(debug.active_tab() == 3);
    debug.set_active_tab(0);
    assert(debug.filter_input() != nullptr);

    debug.set_target(target);
    assert(debug.target() == target);
    assert(debug.tree_view()->selected_path() == std::vector<int>({0, 0}));

    debug.set_filter("Target");
    assert(debug.tree_view()->roots().size() == 1);
    debug.set_filter("");
    assert(debug.target() == target);

    debug.tabs()->set_selected(2);
    assert(debug.tabs()->selected() == 2);

    debug.hide();
    assert(!debug.visible());
    debug.show();
    assert(debug.visible());

    debug.set_target(nullptr);
    debug.set_follow_hover(true);
    move(system, {650.0f, 55.0f});
    system.tick();
    debug.update(system, 0.0f);
    assert(debug.target() == target);

    system.root()->remove(target);
    system.tick();
    debug.update(system, 0.0f);
    assert(debug.target() == nullptr);

    const std::size_t before = system.root()->child_count();
    {
        ui::DebugWindow temporary(*system.root(), options);
        system.tick();
        assert(system.root()->child_count() == before + 1);
    }
    system.tick();
    assert(system.root()->child_count() == before);

    return 0;
}
