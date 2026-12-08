#include "xel/version.hpp"
#include "xel_application.hpp"

#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "ui/widgets/views/tree_view.hpp"
#include "graphics/text/text_debug.hpp"

#include <iostream>
#include <memory>

int main()
{
    xel::Application app{{600, 400, "moss"}};

    std::cout << "xel" << xel::version_string() << std::endl;

    xel::ui::Theme base_theme = xel::ui::Theme::dark();
    base_theme = base_theme.with_rounding(false)
        .with_radius_scale(0.0f)
        .with_focus_policy(xel::ui::FocusPolicy::Keyboard)
        .with_transition_ms(60.0f);
    base_theme.scroll_mode = xel::ui::ScrollMode::Smooth;
    base_theme.padding = 2.0f;
    app.ui().root().set_theme(base_theme);
    app.set_ui_scale(2.0f);

    auto panel = std::make_unique<xel::ui::Panel>(20,20, 600,400);
    panel->set_main_align(xel::ui::MainAlign::Center);

    auto color_rect = std::make_unique<xel::ui::ColorRect>(0,0, 300,100, glm::vec4{0,1,1,1});

    auto window = std::make_unique<xel::ui::Window>("xel", glm::vec2{30,30}, glm::vec2{300,200});
    auto scroll_view = std::make_unique<xel::ui::ScrollView>();
    auto color_rect2 = std::make_unique<xel::ui::ColorRect>(0,0, 200,200, glm::vec4{0,1,0,1});
    panel->add(std::move(color_rect));
    panel->add(std::move(color_rect2));
    scroll_view->set_content(std::move(panel));
    scroll_view->set_axis(xel::ui::ScrollView::Axis::Both);
    window->add(std::move(scroll_view));
    window->content()->set_padding(0.0f);

    auto tab_view = std::make_unique<xel::ui::TabView>();
    tab_view->set_pos(20, 20);
    tab_view->set_max_size({300, 200});
    tab_view->add_page("Tab 1", std::make_unique<xel::ui::ColorRect>(0,0, 300,200, glm::vec4{1,0,0,1}));
    tab_view->add_page("Tab 2", std::make_unique<xel::ui::ColorRect>(0,0, 300,200, glm::vec4{0,1,0,1}));
    tab_view->add_page("Tab 3", std::make_unique<xel::ui::ColorRect>(0,0, 300,200, glm::vec4{0,0,1,1}));
    app.ui().root().add(std::move(tab_view));

    auto tree_view = std::make_unique<xel::ui::TreeView>();
    using xel::ui::TreeNode;
    tree_view->add_root(TreeNode{"Root 1", {
        TreeNode{"Child 1.1"},
        TreeNode{"Child 1.2", {
            TreeNode{"Grandchild 1.2.1"},
            TreeNode{"Grandchild 1.2.2"},
            TreeNode{"Grandchild 1.2.3"},
            TreeNode{"Grandchild 1.2.4"},
            TreeNode{"Grandchild 1.2.5"},
            TreeNode{"Grandchild 1.2.6"},
            TreeNode{"Grandchild 1.2.7"},
            TreeNode{"Grandchild 1.2.8"},
        }},
    }});

    tree_view->set_pos(350, 20);
    tree_view->set_max_size({200, 200});
    app.ui().root().add(std::move(tree_view));

    auto debug_window = std::make_unique<xel::ui::DebugWindow>(app.ui().root());
    debug_window->show();

    app.ui().root().add(std::move(window));

    return app.run();
}