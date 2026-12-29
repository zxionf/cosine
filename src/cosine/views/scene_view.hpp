#pragma once

#include "model/scene.hpp"
#include "ui/geom/rect.hpp"
#include "ui/input/cursor.hpp"
#include "ui/node.hpp"

#include <glm/glm.hpp>

#include <functional>
#include <utility>

namespace xel::ui
{
// 场景预览：把 scene::Scene 渲染成 DrawList 并提供相机、命中与选区叠加
//
// 相机：fit 模式随控件尺寸自动适配画布；一旦缩放/平移就转为手动模式
// 交互：滚轮缩放（以光标为锚点）、中键拖拽平移、左键点选、双击适配
class SceneView : public Node
{
public:
    explicit SceneView(const scene::Scene* scene = nullptr);

    void set_scene(const scene::Scene* scene);
    const scene::Scene* scene() const { return scene_; }

    void set_canvas_size(glm::vec2 size);
    glm::vec2 canvas_size() const { return canvas_; }

    // 画布底色；letterbox 默认用主题 window_bg 导出时可单独指定
    void set_background(glm::vec4 color);
    void set_letterbox_color(glm::vec4 color);
    glm::vec4 background() const { return background_; }

    void set_selection(scene::NodeId id) { selection_ = id; }
    scene::NodeId selection() const { return selection_; }

    // ── 相机 ──
    void fit();
    bool fitted() const { return fitted_; }
    float zoom() const;
    void set_zoom(float zoom);          // 以视图中心为锚点
    void zoom_by(float factor);         // 以视图中心缩放
    glm::vec2 pan() const { return pan_; }
    void set_pan(glm::vec2 pan);
    void zoom_at(glm::vec2 view_pos, float factor);

    Rect canvas_rect() const;           // 画布在视图坐标里的矩形
    glm::vec2 scene_to_view(glm::vec2 scene_pos) const;
    glm::vec2 view_to_scene(glm::vec2 view_pos) const;

    // 命中：返回画布上最上层的节点；空白/画布外返回 kInvalidNode
    scene::NodeId node_at(glm::vec2 view_pos) const;

    void set_show_grid(bool show) { show_grid_ = show; }
    bool show_grid() const { return show_grid_; }
    void set_show_safe_area(bool show) { show_safe_area_ = show; }
    bool show_safe_area() const { return show_safe_area_; }

    void set_on_pick(std::function<void(scene::NodeId)> handler) { on_pick_ = std::move(handler); }
    void set_on_view_changed(std::function<void()> handler) { on_view_changed_ = std::move(handler); }
    // 右键上报：id 是画布命中到的节点（空白处为 kInvalidNode）
    void set_on_context_menu(std::function<void(scene::NodeId id, glm::vec2 pos)> handler)
    {
        on_context_menu_ = std::move(handler);
    }

    glm::vec2 measure(glm::vec2 constraints) override;
    void paint(PaintContext& ctx) const override;

    bool on_mouse_down(glm::vec2 pos, int button) override;
    bool on_mouse_move(glm::vec2 pos) override;
    bool on_mouse_up(glm::vec2 pos, int button) override;
    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override;
    bool on_right_click(glm::vec2 pos) override;
    bool on_double_click(glm::vec2 pos, int button) override;
    CursorShape cursor_at(glm::vec2 pos) const override;

private:
    struct World
    {
        glm::vec2 pos{0.0f, 0.0f};
        glm::vec2 scale{1.0f, 1.0f};
        float rotation = 0.0f;
    };

    float fit_scale() const;
    void notify_view_changed();

    World child_world(const scene::Node& node, const World& parent) const;
    Rect world_bounds(scene::NodeId id, const World& parent) const;
    scene::NodeId hit_node(scene::NodeId id, const World& parent, glm::vec2 scene_pos) const;
    void draw_node(graphics::DrawList& list, scene::NodeId id, const World& parent) const;

    const scene::Scene* scene_ = nullptr;
    glm::vec2 canvas_{1280.0f, 720.0f};
    glm::vec4 background_{0.06f, 0.07f, 0.08f, 1.0f};
    glm::vec4 letterbox_{0.0f, 0.0f, 0.0f, 0.0f};
    scene::NodeId selection_ = scene::kInvalidNode;

    bool fitted_ = true;
    float zoom_ = 1.0f;
    glm::vec2 pan_{0.0f, 0.0f};

    bool show_grid_ = false;
    bool show_safe_area_ = false;

    bool panning_ = false;
    bool pressing_ = false;
    bool moved_ = false;
    glm::vec2 press_pos_{0.0f, 0.0f};
    glm::vec2 pan_grab_{0.0f, 0.0f};
    glm::vec2 pan_start_{0.0f, 0.0f};

    std::function<void(scene::NodeId)> on_pick_;
    std::function<void()> on_view_changed_;
    std::function<void(scene::NodeId, glm::vec2)> on_context_menu_;
};
} // namespace xel::ui
