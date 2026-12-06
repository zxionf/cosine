#include "xel/version.hpp"
#include "xel_application.hpp"

#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/scroll_view.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/primitives/color_rect.hpp"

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
        .with_focus_policy(xel::ui::FocusPolicy::Always)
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

    app.ui().root().add(std::move(window));

    return app.run();
}