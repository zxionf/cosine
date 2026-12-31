#include "preview_panel.hpp"

#include "document/document.hpp"
#include "shell/metrics.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/color_rect.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/preview_ruler.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "views/preview_pane.hpp"
#include "views/scene_view.hpp"

#include <format>
#include <utility>

namespace xel::editor
{
PreviewPanel::PreviewPanel(Document& document, std::function<void(float)> on_seek)
    : document_(&document)
{
    auto scene = std::make_unique<ui::SceneView>(&document.evaluated_scene());
    scene_ = scene.get();
    scene_->set_min_size({200.0f, 150.0f});
    scene_->set_canvas_size(document.canvas_size());
    scene_->set_selections(document.selected_nodes());
    scene_->set_on_pick([this](scene::NodeId id) { document_->select(id); });
    scene_->set_on_select_many([this](const std::vector<scene::NodeId>& ids) {
        document_->set_selection(ids);
    });
    scene_->set_on_transform_begin([this] {
        if (transform_transaction_.active()) transform_transaction_.rollback();
        transform_transaction_ = document_->begin_transaction("canvas transform");
    });
    scene_->set_on_transform_preview([this](const std::vector<ui::CanvasNodeEdit>& edits) {
        if (!transform_transaction_.active()) return;
        const float time = document_->player().time();
        for (const ui::CanvasNodeEdit& edit : edits) {
            if (edit.position.has_value()) {
                document_->preview_property(edit.node, model::prop::Position,
                                            model::PropertyValue{*edit.position}, time);
            }
            if (edit.size.has_value()) {
                document_->preview_property(edit.node, model::prop::Size,
                                            model::PropertyValue{*edit.size}, time);
            }
            if (edit.rotation.has_value()) {
                document_->preview_property(edit.node, model::prop::Rotation,
                                            model::PropertyValue{*edit.rotation}, time);
            }
        }
    });
    scene_->set_on_transform_end([this](const std::vector<ui::CanvasNodeEdit>& edits) {
        (void)edits;
        if (!transform_transaction_.active()) return;
        transform_transaction_.commit();
        document_->refresh_evaluation();
    });
    scene_->set_on_view_changed([this] { update_zoom_label(); });

    auto ruler = std::make_unique<ui::PreviewRuler>();
    ruler_ = ruler.get();
    ruler_->set_duration(document.timeline().duration());
    ruler_->set_on_seek(std::move(on_seek));

    auto pane = std::make_unique<PreviewPane>(std::move(scene), std::move(ruler),
                                              metrics::kPreviewRulerHeight);
    pane_ = pane.get();
    build_toolbar();
    owned_ = std::move(pane);

    document.on_model_changed([this] { sync_from_document(); });
    document.on_selection_changed([this] { sync_from_document(); });
    update_zoom_label();
}

PreviewPanel::~PreviewPanel() = default;

void PreviewPanel::build_toolbar()
{
    auto bar = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, metrics::kToolbarHeight);
    bar->set_spacing(4.0f);
    bar->set_padding({8.0f, 0.0f, 8.0f, 0.0f});
    bar->set_cross_align(ui::Align::center_left());
    const glm::vec4 sep_color{ui::theme().panel_border.r, ui::theme().panel_border.g,
                              ui::theme().panel_border.b, 0.75f};

    auto add_button = [&bar](std::string label, std::function<void()> run) {
        bar->add(std::make_unique<ui::Button>(std::move(label), std::move(run),
                                              ui::ButtonVariant::Ghost));
    };
    auto add_sep = [&bar, sep_color] {
        auto sep = std::make_unique<ui::ColorRect>(0.0f, 0.0f, 1.0f, 16.0f, sep_color);
        sep->set_min_size({1.0f, 16.0f});
        bar->add(std::move(sep));
    };

    add_button("Fit", [this] { scene_->fit(); });
    add_button("100%", [this] { scene_->set_zoom(1.0f); });
    add_button("-", [this] { scene_->zoom_by(1.0f / 1.25f); });
    add_button("+", [this] { scene_->zoom_by(1.25f); });
    add_sep();

    auto grid = std::make_unique<ui::Checkbox>("Grid", false, [this](bool value) {
        if (scene_) scene_->set_show_grid(value);
    });
    bar->add(std::move(grid));

    auto snap = std::make_unique<ui::Checkbox>("Snap", false, [this](bool value) {
        if (scene_) scene_->set_snap_grid(value);
    });
    bar->add(std::move(snap));

    auto pixel = std::make_unique<ui::Checkbox>("Pixel", true, [this](bool value) {
        if (scene_) scene_->set_snap_pixel(value);
    });
    bar->add(std::move(pixel));
    add_sep();

    auto safe = std::make_unique<ui::Checkbox>("Safe", false, [this](bool value) {
        if (scene_) scene_->set_show_safe_area(value);
    });
    bar->add(std::move(safe));

    auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push->set_flex_grow(1.0f);
    bar->add(std::move(push));

    auto zoom = std::make_unique<ui::Label>("100%");
    zoom->set_text_color(ui::theme().text_muted);
    zoom_label_ = zoom.get();
    bar->add(std::move(zoom));

    pane_->set_header(std::move(bar), metrics::kToolbarHeight);
}

void PreviewPanel::sync_from_document()
{
    if (scene_ == nullptr) return;
    scene_->set_canvas_size(document_->canvas_size());
    scene_->set_background(document_->project_settings().background);
    scene_->set_selections(document_->selected_nodes());
    if (ruler_ != nullptr) {
        const float duration = document_->timeline().duration();
        if (ruler_->duration() != duration) ruler_->set_duration(duration);
    }
    update_zoom_label();
}

void PreviewPanel::update_zoom_label()
{
    if (zoom_label_ == nullptr || scene_ == nullptr) return;
    zoom_label_->set_text(std::format("{:.0f}%", scene_->zoom() * 100.0f));
}

void PreviewPanel::set_background(glm::vec4 color)
{
    if (scene_ != nullptr) scene_->set_background(color);
}

void PreviewPanel::set_footer_visible(bool visible)
{
    if (pane_ != nullptr) pane_->set_footer_visible(visible);
}

void PreviewPanel::set_time(float seconds, float duration)
{
    if (ruler_ == nullptr) return;
    if (ruler_->duration() != duration) ruler_->set_duration(duration);
    ruler_->set_time(seconds);
    // 布局完成后 fit 比例才会变：每帧顺带刷新百分比
    update_zoom_label();
}
} // namespace xel::editor
