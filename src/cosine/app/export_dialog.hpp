#pragma once

#include "export/video_export.hpp"

#include <functional>
#include <memory>
#include <string>

namespace xel::ui
{
class UIRoot;
class Window;
class Vbox;
class ScrollPanel;
class ScrollView;
class Button;
class Checkbox;
class TextInput;
class DragFloat;
class Dropdown;
class Label;
}

namespace xel::editor
{
// 编辑器内导出配置窗口：字段全部映射到 cosine_export::VideoExportConfig
class ExportDialog
{
public:
    explicit ExportDialog(ui::UIRoot& root);
    ~ExportDialog();

    void show();
    void hide();
    bool visible() const;
    void set_visible_widgets_for_tests(bool visible);
    ui::ScrollPanel* page_for_tests() const { return page_; }

    void set_on_start(std::function<void(const exporting::VideoExportConfig&)> handler);
    void set_on_cancel(std::function<void()> handler);
    void set_on_open_output(std::function<void()> handler);
    void set_default_output_path(const std::string& path);
    void set_project_defaults(float width, float height, float fps, float frames);
    void set_progress(const exporting::ExportProgress& progress, bool active,
                      const std::string& message, bool can_retry, bool can_open);

    exporting::VideoExportConfig build_config() const;

private:
    void build();
    exporting::VideoExportConfig read_config() const;
    void set_progress_text(const std::string& text);

    ui::UIRoot* root_ = nullptr;
    ui::Window* window_ = nullptr;
    ui::ScrollPanel* page_ = nullptr;
    ui::Vbox* content_ = nullptr;

    ui::TextInput* output_ = nullptr;
    ui::DragFloat* width_ = nullptr;
    ui::DragFloat* height_ = nullptr;
    ui::DragFloat* fps_ = nullptr;
    ui::DragFloat* duration_ = nullptr;
    ui::DragFloat* frames_ = nullptr;
    ui::DragFloat* start_frame_ = nullptr;
    ui::DragFloat* crf_ = nullptr;
    ui::DragFloat* bitrate_ = nullptr;
    ui::DragFloat* audio_rate_ = nullptr;
    ui::DragFloat* audio_bitrate_ = nullptr;

    ui::Dropdown* backend_ = nullptr;
    ui::Dropdown* codec_ = nullptr;
    ui::Dropdown* preset_ = nullptr;
    ui::Dropdown* hardware_ = nullptr;
    ui::Dropdown* audio_format_ = nullptr;
    ui::Dropdown* audio_channels_ = nullptr;
    ui::Dropdown* color_matrix_ = nullptr;
    ui::Dropdown* color_range_ = nullptr;
    ui::Dropdown* color_primaries_ = nullptr;
    ui::Dropdown* color_transfer_ = nullptr;
    ui::Dropdown* alpha_ = nullptr;

    ui::Checkbox* hardware_fallback_ = nullptr;
    ui::Checkbox* audio_enabled_ = nullptr;
    ui::Checkbox* resume_ = nullptr;

    ui::TextInput* ffmpeg_path_ = nullptr;
    ui::TextInput* background_ = nullptr;
    ui::TextInput* meta_title_ = nullptr;
    ui::TextInput* meta_comment_ = nullptr;
    ui::TextInput* meta_timecode_ = nullptr;
    ui::TextInput* meta_language_ = nullptr;

    ui::Button* export_button_ = nullptr;
    ui::Button* cancel_button_ = nullptr;
    ui::Button* retry_button_ = nullptr;
    ui::Button* open_button_ = nullptr;
    ui::Label* progress_label_ = nullptr;
    ui::Label* result_label_ = nullptr;

    std::function<void(const exporting::VideoExportConfig&)> on_start_;
    std::function<void()> on_cancel_;
    std::function<void()> on_open_output_;

    bool updating_frames_ = false;
    std::string last_message_;
};
} // namespace xel::editor
