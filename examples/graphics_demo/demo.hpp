// 交互外壳：窗口、输入、每帧只画当前页，以及离屏导出。

#pragma once

#include "canvas.hpp"
#include "scene.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace xel
{
class Application;
}

namespace xel::event
{
struct InputEvent;
}

namespace gdemo
{
class Demo
{
public:
    explicit Demo(xel::Application& app);

    void run();

    void select_page(int index);
    void select_page(std::string_view id);
    void step_page(int delta);
    void fit_view();

    const Camera& camera() const { return camera_; }
    const SceneOptions& options() const { return options_; }
    int current_page() const { return options_.page; }
    bool hud_visible() const { return show_hud_; }

private:
    void sync_viewport();
    void handle_event(const xel::event::InputEvent& event);
    void upload_demo_images();
    void frame(float dt);
    void export_png();

    xel::Application* app_ = nullptr;
    Canvas canvas_{};
    Camera camera_{};
    SceneOptions options_{};
    std::vector<graphics::TextureResource> textures_;
    glm::vec2 viewport_{0.0f, 0.0f};
    glm::vec2 drag_anchor_{0.0f, 0.0f};
    std::string export_path_;
    float export_scale_ = 1.0f;
    float time_ = 0.0f;
    bool fitted_ = false;
    bool show_hud_ = true;
    bool dragging_ = false;
    bool exported_ = false;
};
} // namespace gdemo
