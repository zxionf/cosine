#pragma once

#include "document/document.hpp"
#include "views/preview_pane.hpp"
#include "views/scene_view.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/preview_ruler.hpp"

#include <functional>
#include <memory>

namespace xel::editor
{
// 预览面板：相机工具条 + SceneView（弹性）+ 底部时间标尺。
class PreviewPanel
{
public:
    PreviewPanel(Document& document, std::function<void(float)> on_seek);
    ~PreviewPanel();

    std::unique_ptr<ui::Node> take_widget() { return std::move(owned_); }

    void set_background(glm::vec4 color);
    void set_footer_visible(bool visible);
    // 同步播放时间；duration 变化时顺便刷新标尺量程。
    void set_time(float seconds, float duration);
    ui::SceneView& view() { return *scene_; }

private:
    void build_toolbar();
    void sync_from_document();
    void update_zoom_label();

    Document* document_ = nullptr;
    std::unique_ptr<ui::Node> owned_;
    PreviewPane* pane_ = nullptr;
    ui::SceneView* scene_ = nullptr;
    ui::PreviewRuler* ruler_ = nullptr;
    ui::Label* zoom_label_ = nullptr;
};
} // namespace xel::editor
