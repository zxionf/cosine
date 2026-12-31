#include "app/export_dialog.hpp"

#include "export/video_export.hpp"

#include "ui/system/root.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/window.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/drag_float.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/text_input.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace xel::editor
{
namespace
{
bool parse_hex_color(const std::string& text, glm::vec4& out)
{
    std::string value = text;
    if (!value.empty() && value.front() == '#') value.erase(value.begin());
    if (value.size() != 6 && value.size() != 8) return false;
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    int values[4] = {0, 0, 0, 255};
    for (std::size_t i = 0; i < value.size() / 2; ++i) {
        const int hi = hex(value[i * 2]);
        const int lo = hex(value[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        values[i] = hi * 16 + lo;
    }
    out = {values[0] / 255.0f, values[1] / 255.0f, values[2] / 255.0f, values[3] / 255.0f};
    return true;
}
} // namespace

ExportDialog::ExportDialog(ui::UIRoot& root) : root_(&root)
{
    auto window = std::make_unique<ui::Window>("Export Video", glm::vec2{300.0f, 100.0f},
                                               glm::vec2{660.0f, 620.0f});
    window->set_min_size({520.0f, 420.0f});
    window->set_collapsible(false);
    window_ = window.get();
    root.add(std::move(window));
    window_->set_visible(false);
    build();
}

ExportDialog::~ExportDialog() = default;

void ExportDialog::show()
{
    if (window_ != nullptr) window_->set_visible(true);
}

void ExportDialog::hide()
{
    if (window_ != nullptr) window_->set_visible(false);
}

bool ExportDialog::visible() const
{
    return window_ != nullptr && window_->visible();
}

void ExportDialog::set_visible_widgets_for_tests(bool visible)
{
    if (window_ != nullptr) window_->set_visible(visible);
}

void ExportDialog::set_on_start(std::function<void(const exporting::VideoExportConfig&)> handler)
{
    on_start_ = std::move(handler);
}

void ExportDialog::set_on_cancel(std::function<void()> handler)
{
    on_cancel_ = std::move(handler);
}

void ExportDialog::set_on_open_output(std::function<void()> handler)
{
    on_open_output_ = std::move(handler);
}

void ExportDialog::set_default_output_path(const std::string& path)
{
    if (output_ == nullptr) return;
    if (output_->text().empty() || output_->text() == "export.mp4") output_->set_text(path);
}

void ExportDialog::set_project_defaults(float width, float height, float fps, float frames)
{
    if (width_ != nullptr) width_->set_value(std::max(16.0f, width));
    if (height_ != nullptr) height_->set_value(std::max(16.0f, height));
    if (fps_ != nullptr) fps_->set_value(std::max(1.0f, fps));
    if (frames_ != nullptr) frames_->set_value(std::max(1.0f, frames));
    if (duration_ != nullptr) duration_->set_value(std::max(0.1f, frames / std::max(1.0f, fps)));
}

void ExportDialog::build()
{
    ui::Vbox* stage = window_->content();
    stage->set_padding(0.0f);
    stage->set_spacing(0.0f);
    stage->set_cross_align(ui::Align::top_left());

    auto page = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    page_ = page.get();
    page_->set_padding(0.0f);
    page_->set_surface_style(ui::Panel::SurfaceStyle::None);
    page_->set_min_size({0.0f, 0.0f});
    page_->set_max_size({10000.0f, 10000.0f});
    // 视口占满窗口内容区 内容超出时由内部 ScrollView 滚动
    page_->set_fill(true, true);
    page_->set_flex_grow(1.0f);
    auto content = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    content_ = content.get();
    content_->set_padding(12.0f);
    content_->set_spacing(12.0f);
    content_->set_cross_align(ui::Align::top_left());
    content_->set_fill(true, false);
    content_->set_min_size({0.0f, 0.0f});
    content_->set_max_size({10000.0f, 10000.0f});
    page_->add(std::move(content));
    stage->add(std::move(page));

    ui::Vbox* target = content_;
    const ui::Theme& t = ui::theme();
    const float row_h = t.property_row_height;
    auto add_section = [this, &target, &t](const char* title) {
        auto group = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
        group->set_padding(0.0f);
        group->set_spacing(6.0f);
        group->set_cross_align(ui::Align::top_left());
        group->set_fill(true, false);
        group->set_min_size({0.0f, 0.0f});
        group->set_max_size({10000.0f, 10000.0f});
        auto header = std::make_unique<ui::Label>(title);
        header->set_text_size(t.small_text_size);
        header->set_text_color(t.text_muted);
        group->add(std::move(header));
        target = group.get();
        content_->add(std::move(group));
    };
    auto add_text_row = [&target, row_h](const char* label, std::unique_ptr<ui::TextInput> input) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, row_h);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto text = std::make_unique<ui::Label>(label);
        text->set_text_color(ui::theme().text_muted);
        row->add(std::move(text));
        auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
        push->set_flex_grow(1.0f);
        row->add(std::move(push));
        row->add(std::move(input));
        target->add(std::move(row));
    };
    auto add_drag_row = [&target, row_h](const char* label, std::unique_ptr<ui::DragFloat> drag) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, row_h);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto text = std::make_unique<ui::Label>(label);
        text->set_text_color(ui::theme().text_muted);
        row->add(std::move(text));
        auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
        push->set_flex_grow(1.0f);
        row->add(std::move(push));
        row->add(std::move(drag));
        target->add(std::move(row));
    };
    auto add_dropdown_row = [&target, row_h](const char* label,
                                             std::unique_ptr<ui::Dropdown> dropdown) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, row_h);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto text = std::make_unique<ui::Label>(label);
        text->set_text_color(ui::theme().text_muted);
        row->add(std::move(text));
        auto push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
        push->set_flex_grow(1.0f);
        row->add(std::move(push));
        row->add(std::move(dropdown));
        target->add(std::move(row));
    };

    add_section("Output");

    auto output = std::make_unique<ui::TextInput>("export.mp4", 420.0f);
    output_ = output.get();
    add_text_row("Output", std::move(output));

    auto width = std::make_unique<ui::DragFloat>("", 100.0f);
    width->set_range(16.0f, 8192.0f);
    width->set_precision(0);
    width->set_value(1920.0f);
    width_ = width.get();
    add_drag_row("Width", std::move(width));
    auto height = std::make_unique<ui::DragFloat>("", 100.0f);
    height->set_range(16.0f, 8192.0f);
    height->set_precision(0);
    height->set_value(1080.0f);
    height_ = height.get();
    add_drag_row("Height", std::move(height));

    auto fps = std::make_unique<ui::DragFloat>("", 100.0f);
    fps->set_range(1.0f, 240.0f);
    fps->set_precision(0);
    fps->set_value(30.0f);
    fps_ = fps.get();
    add_drag_row("FPS", std::move(fps));

    auto duration = std::make_unique<ui::DragFloat>("", 100.0f);
    duration->set_range(0.1f, 3600.0f);
    duration->set_precision(2);
    duration->set_suffix(" s");
    duration->set_value(2.0f);
    duration_ = duration.get();
    add_drag_row("Duration", std::move(duration));

    auto frames = std::make_unique<ui::DragFloat>("", 100.0f);
    frames->set_range(1.0f, 100000.0f);
    frames->set_precision(0);
    frames->set_value(60.0f);
    frames_ = frames.get();
    add_drag_row("Frames", std::move(frames));

    duration_->set_on_change([this](float value) {
        if (updating_frames_ || frames_ == nullptr || fps_ == nullptr) return;
        updating_frames_ = true;
        frames_->set_value(std::max(1.0f, std::ceil(value * fps_->value())));
        updating_frames_ = false;
    });
    frames_->set_on_change([this](float value) {
        if (updating_frames_ || duration_ == nullptr || fps_ == nullptr) return;
        updating_frames_ = true;
        duration_->set_value(value / std::max(1.0f, fps_->value()));
        updating_frames_ = false;
    });
    fps_->set_on_change([this](float value) {
        if (updating_frames_ || frames_ == nullptr || duration_ == nullptr) return;
        updating_frames_ = true;
        frames_->set_value(std::max(1.0f, std::ceil(duration_->value() * value)));
        updating_frames_ = false;
    });

    add_section("Advanced");
    auto start_frame = std::make_unique<ui::DragFloat>("", 100.0f);
    start_frame->set_range(0.0f, 100000.0f);
    start_frame->set_precision(0);
    start_frame_ = start_frame.get();
    add_drag_row("Start frame", std::move(start_frame));

    auto resume = std::make_unique<ui::Checkbox>("Resume", false, nullptr);
    resume_ = resume.get();
    auto resume_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, row_h);
    resume_row->set_spacing(8.0f);
    resume_row->set_cross_align(ui::Align::center_left());
    resume_row->add(std::make_unique<ui::Label>("Existing output"));
    auto resume_push = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    resume_push->set_flex_grow(1.0f);
    resume_row->add(std::move(resume_push));
    resume_row->add(std::move(resume));
    target->add(std::move(resume_row));

    add_section("Encoding");
    auto backend = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Auto", "FFmpeg", "Builtin AVI", "MediaFoundation", "Raw", "PNG sequence"}, 0);
    backend->set_min_size({170.0f, 0.0f});
    backend_ = backend.get();
    add_dropdown_row("Backend", std::move(backend));

    auto codec = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"H.264", "H.265", "VP9"}, 0);
    codec->set_min_size({170.0f, 0.0f});
    codec_ = codec.get();
    add_dropdown_row("Codec", std::move(codec));

    auto crf = std::make_unique<ui::DragFloat>("", 100.0f);
    crf->set_range(0.0f, 51.0f);
    crf->set_precision(0);
    crf->set_value(20.0f);
    crf_ = crf.get();
    add_drag_row("CRF", std::move(crf));
    auto bitrate = std::make_unique<ui::DragFloat>("", 100.0f);
    bitrate->set_range(0.0f, 200000.0f);
    bitrate->set_precision(0);
    bitrate->set_suffix(" kbps");
    bitrate->set_value(0.0f);
    bitrate_ = bitrate.get();
    add_drag_row("Bitrate (0=CRF)", std::move(bitrate));
    auto preset = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"ultrafast", "superfast", "veryfast", "faster", "fast",
                                 "medium", "slow", "slower", "veryslow"}, 5);
    preset->set_min_size({170.0f, 0.0f});
    preset_ = preset.get();
    add_dropdown_row("Preset", std::move(preset));

    auto hardware = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"None", "Auto", "NVENC", "AMF", "QSV"}, 0);
    hardware->set_min_size({170.0f, 0.0f});
    hardware_ = hardware.get();
    add_dropdown_row("Hardware", std::move(hardware));

    auto hw_fallback = std::make_unique<ui::Checkbox>("Hardware fallback", true, nullptr);
    hardware_fallback_ = hw_fallback.get();
    target->add(std::move(hw_fallback));

    auto ffmpeg = std::make_unique<ui::TextInput>("", 300.0f);
    ffmpeg_path_ = ffmpeg.get();
    add_text_row("FFmpeg (optional)", std::move(ffmpeg));

    add_section("Audio");
    auto audio = std::make_unique<ui::Checkbox>("Audio", false, nullptr);
    audio_enabled_ = audio.get();
    target->add(std::move(audio));
    auto audio_format = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"WAV", "PCM16"}, 0);
    audio_format->set_min_size({170.0f, 0.0f});
    audio_format_ = audio_format.get();
    add_dropdown_row("Audio format", std::move(audio_format));
    auto audio_rate = std::make_unique<ui::DragFloat>("", 100.0f);
    audio_rate->set_range(1000.0f, 384000.0f);
    audio_rate->set_precision(0);
    audio_rate->set_value(48000.0f);
    audio_rate_ = audio_rate.get();
    add_drag_row("Audio rate", std::move(audio_rate));
    auto audio_channels = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Mono", "Stereo"}, 1);
    audio_channels->set_min_size({170.0f, 0.0f});
    audio_channels_ = audio_channels.get();
    add_dropdown_row("Audio channels", std::move(audio_channels));
    auto audio_bitrate = std::make_unique<ui::DragFloat>("", 100.0f);
    audio_bitrate->set_range(16.0f, 2000.0f);
    audio_bitrate->set_precision(0);
    audio_bitrate->set_value(128.0f);
    audio_bitrate_ = audio_bitrate.get();
    add_drag_row("Audio bitrate", std::move(audio_bitrate));

    add_section("Color");
    auto matrix = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"BT.601", "BT.709", "BT.2020"}, 1);
    matrix->set_min_size({170.0f, 0.0f});
    color_matrix_ = matrix.get();
    add_dropdown_row("Color matrix", std::move(matrix));
    auto range = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Limited", "Full"}, 0);
    range->set_min_size({170.0f, 0.0f});
    color_range_ = range.get();
    add_dropdown_row("Color range", std::move(range));
    auto primaries = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Auto", "BT.709", "BT.2020", "Display P3"}, 1);
    primaries->set_min_size({170.0f, 0.0f});
    color_primaries_ = primaries.get();
    add_dropdown_row("Color primaries", std::move(primaries));
    auto transfer = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Auto", "sRGB", "BT.709", "Linear", "PQ", "HLG"}, 2);
    transfer->set_min_size({170.0f, 0.0f});
    color_transfer_ = transfer.get();
    add_dropdown_row("Color transfer", std::move(transfer));
    auto alpha = std::make_unique<ui::Dropdown>(
        std::vector<std::string>{"Preserve", "Composite", "Opaque"}, 0);
    alpha->set_min_size({170.0f, 0.0f});
    alpha_ = alpha.get();
    add_dropdown_row("Alpha", std::move(alpha));

    auto background = std::make_unique<ui::TextInput>("#000000", 200.0f);
    background_ = background.get();
    add_text_row("Background", std::move(background));

    add_section("Metadata");
    auto title = std::make_unique<ui::TextInput>("", 300.0f);
    meta_title_ = title.get();
    add_text_row("Title", std::move(title));
    auto comment = std::make_unique<ui::TextInput>("", 300.0f);
    meta_comment_ = comment.get();
    add_text_row("Comment", std::move(comment));
    auto timecode = std::make_unique<ui::TextInput>("", 300.0f);
    meta_timecode_ = timecode.get();
    add_text_row("Timecode", std::move(timecode));
    auto language = std::make_unique<ui::TextInput>("und", 200.0f);
    meta_language_ = language.get();
    add_text_row("Language", std::move(language));

    // 固定 footer：进度/结果/按钮条不随字段滚动
    auto footer = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    footer->set_surface_style(ui::Panel::SurfaceStyle::Chrome);
    footer->set_padding({12.0f, 8.0f, 12.0f, 10.0f});
    footer->set_spacing(6.0f);
    footer->set_cross_align(ui::Align::top_left());
    footer->set_fill(true, false);

    auto progress = std::make_unique<ui::Label>("idle");
    progress->set_text_color(ui::theme().text_muted);
    progress->set_wrap(true);
    progress->set_max_size({616.0f, 40.0f});
    progress_label_ = progress.get();
    footer->add(std::move(progress));

    auto result = std::make_unique<ui::Label>("");
    result->set_wrap(true);
    result->set_max_size({616.0f, 60.0f});
    result_label_ = result.get();
    footer->add(std::move(result));

    auto buttons = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 30.0f);
    buttons->set_spacing(8.0f);
    buttons->set_cross_align(ui::Align::center_left());
    buttons->set_fill(true, false);
    auto push_buttons = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    push_buttons->set_flex_grow(1.0f);
    buttons->add(std::move(push_buttons));
    auto open_button = std::make_unique<ui::Button>("Open Output", [this] {
        if (on_open_output_) on_open_output_();
    }, ui::ButtonVariant::Ghost);
    open_button_ = open_button.get();
    open_button_->set_enabled(false);
    buttons->add(std::move(open_button));
    auto retry_button = std::make_unique<ui::Button>("Retry", [this] {
        if (on_start_) on_start_(build_config());
    });
    retry_button_ = retry_button.get();
    retry_button_->set_enabled(false);
    buttons->add(std::move(retry_button));
    auto cancel_button = std::make_unique<ui::Button>("Cancel", [this] {
        if (on_cancel_) on_cancel_();
    });
    cancel_button_ = cancel_button.get();
    cancel_button_->set_enabled(false);
    buttons->add(std::move(cancel_button));
    auto export_button = std::make_unique<ui::Button>("Export", [this] {
        if (on_start_) on_start_(build_config());
    }, ui::ButtonVariant::Primary);
    export_button_ = export_button.get();
    buttons->add(std::move(export_button));
    footer->add(std::move(buttons));
    window_->set_footer(std::move(footer));
}

exporting::VideoExportConfig ExportDialog::read_config() const
{
    exporting::VideoExportConfig config;
    config.output_path = output_ ? output_->text() : "export.mp4";
    config.spec.width = static_cast<std::uint32_t>(std::clamp(width_ ? width_->value() : 1920.0f, 16.0f, 8192.0f));
    config.spec.height = static_cast<std::uint32_t>(std::clamp(height_ ? height_->value() : 1080.0f, 16.0f, 8192.0f));
    config.spec.fps = std::max(1.0f, fps_ ? fps_->value() : 30.0f);
    config.spec.frame_count = static_cast<std::uint32_t>(std::max(1.0f, frames_ ? frames_->value() : 60.0f));
    config.start_frame = static_cast<std::uint32_t>(std::max(0.0f, start_frame_ ? start_frame_->value() : 0.0f));
    config.resume = resume_ && resume_->checked();

    const int backend = backend_ ? backend_->selected() : 0;
    switch (backend) {
        case 1: config.backend = exporting::EncoderBackend::Ffmpeg; break;
        case 2: config.backend = exporting::EncoderBackend::Builtin; break;
        case 3: config.backend = exporting::EncoderBackend::MediaFoundation; break;
        case 4: config.backend = exporting::EncoderBackend::Raw; break;
        case 5: config.backend = exporting::EncoderBackend::PngSequence; break;
        default: config.backend = exporting::EncoderBackend::Auto; break;
    }
    switch (codec_ ? codec_->selected() : 0) {
        case 1: config.codec = exporting::VideoCodec::H265; break;
        case 2: config.codec = exporting::VideoCodec::Vp9; break;
        default: config.codec = exporting::VideoCodec::H264; break;
    }
    switch (hardware_ ? hardware_->selected() : 0) {
        case 1: config.hardware = exporting::HardwareEncoder::Auto; break;
        case 2: config.hardware = exporting::HardwareEncoder::Nvenc; break;
        case 3: config.hardware = exporting::HardwareEncoder::Amf; break;
        case 4: config.hardware = exporting::HardwareEncoder::Qsv; break;
        default: config.hardware = exporting::HardwareEncoder::None; break;
    }
    config.hardware_fallback = !hardware_fallback_ || hardware_fallback_->checked();
    config.crf = static_cast<int>(std::clamp(crf_ ? crf_->value() : 20.0f, 0.0f, 51.0f));
    config.bitrate_kbps = static_cast<int>(
        std::clamp(bitrate_ ? bitrate_->value() : 0.0f, 0.0f, 200000.0f));
    static constexpr const char* kPresets[] = {
        "ultrafast", "superfast", "veryfast", "faster", "fast",
        "medium", "slow", "slower", "veryslow"};
    config.preset = kPresets[std::clamp(preset_ ? preset_->selected() : 5, 0, 8)];
    config.ffmpeg_path = ffmpeg_path_ ? ffmpeg_path_->text() : "";
    config.fallback = exporting::FallbackSink::Png;
    config.queue_capacity = 4;
    config.spec.pixel_scale = 1.0f;
    config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};

    config.audio.enabled = audio_enabled_ && audio_enabled_->checked();
    config.audio.output_path.clear();
    config.audio.container = (audio_format_ && audio_format_->selected() == 1)
        ? exporting::AudioContainer::Pcm16 : exporting::AudioContainer::Wav;
    config.audio.format.sample_rate = static_cast<std::uint32_t>(
        std::clamp(audio_rate_ ? audio_rate_->value() : 48000.0f, 1000.0f, 384000.0f));
    config.audio.format.channels = (audio_channels_ && audio_channels_->selected() == 0) ? 1u : 2u;
    config.audio.bitrate_kbps = static_cast<int>(
        std::clamp(audio_bitrate_ ? audio_bitrate_->value() : 128.0f, 10.0f, 2000.0f));

    config.color.matrix = static_cast<exporting::ColorMatrix>(color_matrix_ ? color_matrix_->selected() : 1);
    config.color.range = static_cast<exporting::ColorRange>(color_range_ ? color_range_->selected() : 0);
    switch (color_primaries_ ? color_primaries_->selected() : 1) {
        case 0: config.color.primaries = exporting::ColorPrimaries::Auto; break;
        case 2: config.color.primaries = exporting::ColorPrimaries::Bt2020; break;
        case 3: config.color.primaries = exporting::ColorPrimaries::DisplayP3; break;
        default: config.color.primaries = exporting::ColorPrimaries::Bt709; break;
    }
    switch (color_transfer_ ? color_transfer_->selected() : 2) {
        case 0: config.color.transfer = exporting::ColorTransfer::Auto; break;
        case 1: config.color.transfer = exporting::ColorTransfer::Srgb; break;
        case 3: config.color.transfer = exporting::ColorTransfer::Linear; break;
        case 4: config.color.transfer = exporting::ColorTransfer::Pq; break;
        case 5: config.color.transfer = exporting::ColorTransfer::Hlg; break;
        default: config.color.transfer = exporting::ColorTransfer::Bt709; break;
    }
    switch (alpha_ ? alpha_->selected() : 0) {
        case 1: config.color.alpha = exporting::AlphaMode::Composite; break;
        case 2: config.color.alpha = exporting::AlphaMode::Opaque; break;
        default: config.color.alpha = exporting::AlphaMode::Preserve; break;
    }
    glm::vec4 bg{0.0f, 0.0f, 0.0f, 1.0f};
    if (background_ && parse_hex_color(background_->text(), bg)) config.color.background = bg;
    config.metadata.title = meta_title_ ? meta_title_->text() : "";
    config.metadata.comment = meta_comment_ ? meta_comment_->text() : "";
    config.metadata.timecode = meta_timecode_ ? meta_timecode_->text() : "";
    config.metadata.video_language = meta_language_ ? meta_language_->text() : "und";
    config.max_attempts = 1;
    return config;
}

exporting::VideoExportConfig ExportDialog::build_config() const
{
    return read_config();
}

void ExportDialog::set_progress(const exporting::ExportProgress& progress, bool active,
                                const std::string& message, bool can_retry, bool can_open)
{
    if (export_button_) export_button_->set_enabled(!active);
    if (cancel_button_) cancel_button_->set_enabled(active);
    if (retry_button_) retry_button_->set_enabled(!active && can_retry);
    if (open_button_) open_button_->set_enabled(!active && can_open);

    const int percent = static_cast<int>(std::clamp(progress.fraction(), 0.0, 1.0) * 100.0);
    if (progress_label_) {
        progress_label_->set_text(std::format("{}  {}/{}  {}%  {:.2f}s",
            progress.stage == exporting::ExportStage::Rendering ? "Rendering"
                : progress.stage == exporting::ExportStage::Encoding ? "Encoding"
                : progress.stage == exporting::ExportStage::Finalizing ? "Finalizing"
                : progress.stage == exporting::ExportStage::Completed ? "Completed" : "Idle",
            progress.frames_completed, progress.frames_total, percent, progress.elapsed_seconds));
    }
    if (result_label_ && message != last_message_) {
        last_message_ = message;
        result_label_->set_text(message);
    }
}
} // namespace xel::editor
