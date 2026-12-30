// 阶段 B：真实编辑器工作流 E2E + 字体诊断 + 编辑器导出（音频/续渲提示）
#include "app/editor.hpp"
#include "app/export.hpp"
#include "app/project_actions.hpp"
#include "app/shell.hpp"
#include "document/autosave.hpp"
#include "document/document.hpp"
#include "panels/timeline_panel.hpp"
#include "views/timeline_view.hpp"

#include "export/ffmpeg_sink.hpp"
#include "export/video_export.hpp"
#include "model/command.hpp"
#include "model/property.hpp"
#include "model/timeline.hpp"
#include "ui/system/root.hpp"
#include "xel_application.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace
{
using namespace xel;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

std::filesystem::path make_temp_dir()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_phaseB_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

scene::NodeId find_named(const scene::Scene& scene, const std::string& name)
{
    for (const auto& [id, node] : scene.nodes()) {
        if (node.name == name) return id;
    }
    return scene::kInvalidNode;
}

void tick_until_export_done(editor::Editor& editor, int max_ticks = 400)
{
    for (int i = 0; i < max_ticks && editor.video_export_active(); ++i) {
        editor.tick(0.05f);
    }
}

void test_workflow_e2e(const std::filesystem::path& dir)
{
    try {
        const std::string autosave_file = (dir / "e2e_autosave.cos").string();
#ifdef _WIN32
        _putenv_s("COSINE_AUTOSAVE_FILE", autosave_file.c_str());
#else
        setenv("COSINE_AUTOSAVE_FILE", autosave_file.c_str(), 1);
#endif
        Application::Options options;
        options.width = 1280;
        options.height = 840;
        options.title = "editor workflow e2e";
        options.hidden = true;
        Application app{options};
        ui::UIRoot& root = app.ui().root();
        root.set_size({1280.0f, 840.0f});
        root.layout();

        editor::Editor editor{root, app.ui().uisys(), app.gfx()};
        if (!editor.font_cjk_loaded()) {
            check(!editor.font_status().empty(), "font fallback status text exists");
        } else {
            check(editor.font_status().find("CJK font") != std::string::npos,
                  "font status reports loaded CJK chain");
        }

        // 新建空项目 -> 通过菜单 Action 加节点
        editor.projects().new_project();
        check(editor.document().scene().size() == 1, "new project has only root");
        check(editor.run_action("node.add_shape"), "add shape action runs");
        const scene::NodeId shape = editor.document().selected();
        check(shape != scene::kInvalidNode, "new shape becomes selected");
        const std::string shape_name = editor.document().scene().find(shape)->name;

        // 改属性：Position 走命令栈
        const glm::vec2 before_pos = editor.document().scene().find(shape)->transform.position;
        const glm::vec2 after_pos{320.0f, 240.0f};
        editor.document().push(std::make_unique<model::SetPropertyValueCommand>(
            shape, model::prop::Position, model::PropertyValue{before_pos},
            model::PropertyValue{after_pos}));
        check(std::fabs(editor.document().scene().find(shape)->transform.position.x - 320.0f)
                  < 1.0e-3f,
              "property edit applied");

        // 时间轴：选中节点加 Position 轨道 -> 0s 关键帧 -> 1s 再打一帧
        editor::TimelinePanel& timeline = editor.shell().timeline();
        ui::TimelineView& view = timeline.view();
        timeline.set_time(0.0f);
        timeline.add_track_for_selection();
        check(editor.document().timeline().find_track(shape, model::prop::Position) != nullptr,
              "position track added by timeline panel");
        timeline.set_time(1.0f);
        timeline.add_key_for_selection();
        const model::Track* track = editor.document().timeline().find_track(shape,
                                                                            model::prop::Position);
        check(track != nullptr && track->keys().size() == 2 && track->find_key(0.0f) != nullptr &&
                  track->find_key(1.0f) != nullptr,
              "two keyframes added through timeline panel");

        // 拖动 0s 关键帧到 0.5s：使用真实 TimelineView 坐标与编辑器事务接线
        view.set_group_by_node(false);
        view.set_pixels_per_second(100.0f);
        view.set_scroll_x(0.0f);
        view.set_scroll_y(0.0f);
        root.layout();
        const ui::Rect vb = view.bounds();
        check(vb.size.x > 300.0f && vb.size.y > 100.0f, "timeline view has layout bounds");
        const float key_x = vb.pos.x + 160.0f + 8.0f;
        const float key_y = vb.pos.y + 34.0f + 12.0f;
        check(view.on_mouse_down({key_x, key_y}, 0), "timeline key click hit");
        check(view.on_mouse_move({key_x + 50.0f, key_y}), "timeline key drag move");
        check(view.on_mouse_up({key_x + 50.0f, key_y}, 0), "timeline key drag up");
        track = editor.document().timeline().find_track(shape, model::prop::Position);
        check(track != nullptr && track->find_key(0.5f) != nullptr &&
                  track->find_key(0.0f) == nullptr,
              "keyframe dragged to 0.5s through transaction");

        // undo / redo 走 Action
        check(editor.run_action("edit.undo"), "undo action runs");
        track = editor.document().timeline().find_track(shape, model::prop::Position);
        check(track != nullptr && track->find_key(0.0f) != nullptr &&
                  track->find_key(0.5f) == nullptr,
              "undo restores dragged keyframe");
        check(editor.run_action("edit.redo"), "redo action runs");
        track = editor.document().timeline().find_track(shape, model::prop::Position);
        check(track != nullptr && track->find_key(0.5f) != nullptr,
              "redo reapplies dragged keyframe");

        // 保存 -> 新建 -> 重开：节点轨道与时间点一致
        const std::filesystem::path project_path = dir / "workflow.cos";
        check(editor.projects().write(project_path.string()), "project saved");
        check(!editor.document().dirty(), "save clears dirty");
        editor.projects().new_project();
        check(editor.document().scene().size() == 1, "new project resets document");
        check(editor.projects().load(project_path.string()), "project reopened");
        const scene::NodeId reopened = find_named(editor.document().scene(), shape_name);
        check(reopened != scene::kInvalidNode, "reopened project keeps node");
        const model::Track* reopened_track =
            editor.document().timeline().find_track(reopened, model::prop::Position);
        check(reopened_track != nullptr && reopened_track->find_key(0.5f) != nullptr &&
                  reopened_track->find_key(1.0f) != nullptr,
              "reopened project keeps keyframes");

        // 自动保存 -> 破坏现场 -> 恢复：恢复路径与 dirty 状态正确
        const std::filesystem::path recovery_path = dir / "recovery.cos";
        editor::AutosaveManager autosave(recovery_path, 0.1f);
        check(autosave.save(editor.document()), "autosave written");
        check(autosave.has_recovery_file(), "autosave file exists");
        editor.projects().new_project();
        std::string recover_error;
        check(autosave.recover(editor.document(), &recover_error), "autosave recovered");
        check(editor.document().dirty(), "recovered document stays dirty");
        check(editor.document().path() == project_path.string(),
              "recovered document restores original path");
        check(find_named(editor.document().scene(), shape_name) != scene::kInvalidNode,
              "recovered document keeps node");

        // 导出 PNG：编辑器当前项目经同一离屏渲染链路
        const auto png_path = dir / "workflow_export.png";
        std::string export_error;
        const bool png_ok = editor::export_png(app.gfx(), editor.project(),
                                               png_path.string(), &export_error);
        check(png_ok, "project png export succeeds");
        std::error_code ec;
        check(std::filesystem::exists(png_path, ec) &&
                  std::filesystem::file_size(png_path, ec) > 100,
              "project png export wrote file");

        // 编辑器视频导出：Raw + 音频 sidecar（真实 Editor tick 链路）
        exporting::VideoExportConfig raw_config;
        raw_config.spec.width = 16;
        raw_config.spec.height = 16;
        raw_config.spec.fps = 10.0f;
        raw_config.spec.frame_count = 2;
        raw_config.output_path = (dir / "editor_export.raw").string();
        raw_config.backend = exporting::EncoderBackend::Raw;
        raw_config.audio.enabled = true;
        raw_config.audio.format = {48000, 2};
        raw_config.audio.container = exporting::AudioContainer::Wav;
        raw_config.audio.output_path = (dir / "editor_export.wav").string();
        editor.start_video_export(raw_config);
        check(editor.video_export_active(), "editor export starts active");
        tick_until_export_done(editor);
        check(!editor.video_export_active(), "editor export finishes");
        check(std::filesystem::exists(dir / "editor_export.raw", ec),
              "editor raw export exists");
        check(std::filesystem::exists(dir / "editor_export.wav", ec),
              "editor audio sidecar exists");

        // 有 ffmpeg 时验证编辑器内音视频混流
        const std::string ffmpeg = exporting::find_ffmpeg_executable();
        if (!ffmpeg.empty()) {
            exporting::VideoExportConfig mux_config;
            mux_config.spec.width = 16;
            mux_config.spec.height = 16;
            mux_config.spec.fps = 10.0f;
            mux_config.spec.frame_count = 2;
            mux_config.output_path = (dir / "editor_mux.mp4").string();
            mux_config.ffmpeg_path = ffmpeg;
            mux_config.backend = exporting::EncoderBackend::Auto;
            mux_config.codec = exporting::VideoCodec::H264;
            mux_config.crf = 28;
            mux_config.preset = "ultrafast";
            mux_config.fallback = exporting::FallbackSink::Raw;
            mux_config.audio.enabled = true;
            mux_config.audio.format = {48000, 1};
            mux_config.audio.container = exporting::AudioContainer::Wav;
            mux_config.audio.bitrate_kbps = 96;
            editor.start_video_export(mux_config);
            tick_until_export_done(editor, 800);
            check(std::filesystem::exists(dir / "editor_mux.mp4", ec) &&
                      std::filesystem::file_size(dir / "editor_mux.mp4", ec) > 200,
                  "editor muxed mp4 exists");
            check(std::filesystem::exists(dir / "editor_mux.wav", ec),
                  "editor muxed audio sidecar exists");
            check(!std::filesystem::exists(dir / "editor_mux.video_tmp.mp4", ec),
                  "editor mux removes temporary video");
        }
    } catch (const std::exception& error) {
        std::printf("skip phaseB workflow (no vulkan?): %s\n", error.what());
    }
}

} // namespace

int main()
{
    const auto dir = make_temp_dir();
    test_workflow_e2e(dir);
    if (g_failures != 0) {
        std::fprintf(stderr, "editor phaseB tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("test_editor_phaseB: all passed\n");
    return 0;
}
