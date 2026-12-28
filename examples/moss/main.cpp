#include "glm/ext/vector_float4.hpp"
#include "platform/types.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "xel/version.hpp"
#include "xel_application.hpp"

#include "platform/platform.hpp"

#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "ui/widgets/views/tree_view.hpp"

#include <iostream>
#include <memory>

int main()
{
#if defined(_WIN32)
    xel::platform::set_window_backend_preference(xel::platform::WindowBackendPreference::Win32);
#endif
    xel::Application app{{600, 400, "moss"}};

    std::cout << "xel " << xel::version_string() << std::endl;
    std::cout << "window backend: " << app.window().backend_name() << '\n';
    const auto fb = app.window().get_extent();
    const auto win = app.window().get_window_extent();
    const auto fbs = app.window().framebuffer_scale();
    std::cout << "framebuffer: " << fb.width << "x" << fb.height
                << "  window: " << win.width << "x" << win.height
                << "  scale: " << fbs.first << "x" << fbs.second << '\n';
    std::cout << "dpr: " << app.display_scale().dpr
                << "  ui_scale: " << app.ui_scale() << '\n';

    xel::ui::Theme base_theme = xel::ui::Theme::dark();
    base_theme = base_theme.with_rounding(false)
        .with_radius_scale(0.0f)
        .with_focus_policy(xel::ui::FocusPolicy::Keyboard)
        .with_transition_ms(60.0f);
    base_theme.scroll_mode = xel::ui::ScrollMode::Smooth;
    base_theme.padding = 2.0f;
    app.ui().root().set_theme(base_theme);
    app.set_ui_scale(2.0f);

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

    auto scroll_panel = std::make_unique<xel::ui::ScrollPanel>(580, 20, 200, 200);
    scroll_panel->set_min_size({200, 200});
    scroll_panel->set_max_size({200, 200});
    auto color_rect_in_scroll_panel = std::make_unique<xel::ui::ColorRect>(0,0, 180,400, glm::vec4{1,1,1,1});
    scroll_panel->add(std::move(color_rect_in_scroll_panel));
    app.ui().root().add(std::move(scroll_panel));

    auto panel_top_left = std::make_unique<xel::ui::Panel>(800,20, 80,80);
    panel_top_left->set_main_align(xel::ui::MainAlign::Center);
    panel_top_left->set_pos({800, 20});
    panel_top_left->set_min_size({80, 80});
    app.ui().root().add(std::move(panel_top_left));

    auto panel_top_right = std::make_unique<xel::ui::Panel>(900,20, 80,80);
    panel_top_right->set_main_align(xel::ui::MainAlign::Center);
    panel_top_right->set_pos({900, 20});
    panel_top_right->set_min_size({80, 80});
    panel_top_right->set_surface_style(xel::ui::Panel::SurfaceStyle::Window);
    app.ui().root().add(std::move(panel_top_right));

    auto panel_bottom_left = std::make_unique<xel::ui::Panel>(800,120, 80,80);
    panel_bottom_left->set_main_align(xel::ui::MainAlign::Center);
    panel_bottom_left->set_pos({800, 120});
    panel_bottom_left->set_min_size({80, 80});
    panel_bottom_left->set_surface_style(xel::ui::Panel::SurfaceStyle::Elevated);
    app.ui().root().add(std::move(panel_bottom_left));

    auto scroll_view = std::make_unique<xel::ui::ScrollView>();
    scroll_view->set_fill(false, false);
    scroll_view->set_pos(20, 240);
    scroll_view->set_min_size({200, 200});
    scroll_view->set_max_size({200, 200});
    scroll_view->set_axis(xel::ui::ScrollView::Axis::Both);
    auto color_rect_in_scroll_view = std::make_unique<xel::ui::ColorRect>(0,0, 100,300, glm::vec4{0,1,1,1});
    scroll_view->set_content(std::move(color_rect_in_scroll_view));
    app.ui().root().add(std::move(scroll_view));

    // 窗口
    auto panel_in_scroll_view = std::make_unique<xel::ui::Panel>(20,20, 600,400);
    panel_in_scroll_view->set_main_align(xel::ui::MainAlign::Center);
    auto color_rect = std::make_unique<xel::ui::ColorRect>(0,0, 300,100, glm::vec4{0,1,1,1});
    auto window = std::make_unique<xel::ui::Window>("xel", glm::vec2{30,30}, glm::vec2{300,200});
    auto scroll_view_in_window = std::make_unique<xel::ui::ScrollView>();
    auto color_rect2 = std::make_unique<xel::ui::ColorRect>(0,0, 200,200, glm::vec4{0,1,0,1});
    panel_in_scroll_view->add(std::move(color_rect));
    panel_in_scroll_view->add(std::move(color_rect2));
    scroll_view_in_window->set_content(std::move(panel_in_scroll_view));
    scroll_view_in_window->set_axis(xel::ui::ScrollView::Axis::Both);
    window->add(std::move(scroll_view_in_window));
    window->content()->set_padding(0.0f);
    app.ui().root().add(std::move(window));

    auto debug_window = std::make_unique<xel::ui::DebugWindow>(app.ui().root());
    debug_window->show();

    return app.run();
}
