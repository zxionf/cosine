#include "editor.hpp"

#include "app/project_actions.hpp"
#include "ui/widgets/composites/debug_window.hpp"
#include "resource_browser.hpp"
#include "settings_window.hpp"

#include "ui/node.hpp"
#include "ui/semantics.hpp"
#include "ui/system/ui_system.hpp"

namespace xel::editor
{
void Editor::build_actions()
{
    auto add = [this](std::string id, std::string label, std::string shortcut,
                      std::function<void()> run, std::function<bool()> enabled = {}) {
        actions_.add(Action{std::move(id), std::move(label), std::move(shortcut), std::move(enabled),
                            std::move(run)});
    };

    // File
    add("file.new", "New...", "Ctrl+N", [this] { project_actions_->new_project_dialog(); });
    add("file.new_demo", "New Demo Template", "", [this] { project_actions_->new_demo_project(); });
    add("file.open", "Open...", "Ctrl+O", [this] { project_actions_->open_dialog(); });
    add("file.save", "Save", "Ctrl+S", [this] { project_actions_->save(); });
    add("file.save_as", "Save As...", "Ctrl+Shift+S",
        [this] { project_actions_->save_as_dialog(); });
    add("file.export_png", "Export PNG", "Ctrl+E", [this] { export_current_png(); });
    add("file.export_frames", "Export Frames", "", [this] { export_frame_sequence(); });
    add("file.export_video", "Export Video...", "Ctrl+Shift+E", [this] { open_export_dialog(); });
    add("file.repair_resources", "Repair Missing Resources", "", [this] { repair_missing_resources(); });
    add("file.quit", "Quit", "Ctrl+Q", [this] {
        if (quit_) quit_();
        else set_status("close the window to exit");
    });

    // Edit
    auto has_selection = [this] { return document_.selected() != scene::kInvalidNode; };
    add("edit.undo", "Undo", "Ctrl+Z", [this] { undo(); },
        [this] { return document_.can_undo(); });
    add("edit.redo", "Redo", "Ctrl+Y", [this] { redo(); },
        [this] { return document_.can_redo(); });
    add("edit.copy", "Copy", "Ctrl+C", [this] { copy_selected(); }, has_selection);
    add("edit.paste", "Paste", "Ctrl+V", [this] { paste_clipboard(); });
    add("edit.duplicate", "Duplicate", "Ctrl+D", [this] { duplicate_selected(); }, has_selection);
    add("edit.delete", "Delete", "Delete", [this] { delete_selected(); }, has_selection);
    add("edit.rename", "Rename...", "F2", [this] { rename_selected(); }, has_selection);

    add("node.lock", "Lock / Unlock", "", [this] { toggle_locked_selected(); }, has_selection);
    add("node.hide", "Hide / Show", "", [this] { toggle_visible_selected(); }, has_selection);
    add("node.layer_up", "Layer Up", "", [this] { adjust_layer_selected(1); }, has_selection);
    add("node.layer_down", "Layer Down", "", [this] { adjust_layer_selected(-1); }, has_selection);
    add("node.bring_forward", "Bring Forward", "", [this] { reorder_selected(1); }, has_selection);
    add("node.send_backward", "Send Backward", "", [this] { reorder_selected(-1); }, has_selection);
    add("node.unparent", "Unparent", "", [this] { unparent_selected(); }, has_selection);
    add("node.group", "Group Selected", "", [this] { group_selected(); }, has_selection);

    // Add
    add("node.add_shape", "Add Shape", "Ctrl+1",
        [this] { add_node(scene::NodeType::Shape, "Shape"); });
    add("node.add_group", "Add Group", "Ctrl+2",
        [this] { add_node(scene::NodeType::Group, "Group"); });
    add("node.add_text", "Add Text", "Ctrl+3",
        [this] { add_node(scene::NodeType::Text, "Text"); });

    // View
    add("view.assets", "Assets", "", [this] {
        if (resource_browser_ == nullptr) return;
        if (resource_browser_->visible()) resource_browser_->hide();
        else resource_browser_->show();
    });
    add("view.settings", "Settings...", "", [this] {
        if (settings_window_ == nullptr) return;
        if (settings_window_->visible()) settings_window_->hide();
        else settings_window_->show();
    });
    add("view.debug", "Debug Window", "", [this] {
        if (debug_window_ == nullptr) return;
        if (debug_window_->visible()) debug_window_->hide();
        else debug_window_->show();
    });

    // Playback
    add("play.toggle", "Play / Pause", "Space", [this] { toggle_playback(); });
    add("play.reset", "Reset", "", [this] { reset_time(); });
    add("play.prev", "◀ Frame", "", [this] { step_frame(-1); });
    add("play.next", "Frame ▶", "", [this] { step_frame(1); });
}

bool Editor::handle_key(const event::InputEvent& event)
{
    if (event.type != event::InputEvent::Type::KeyDown) return false;

    const ui::Node* focused = uisys_ != nullptr ? uisys_->focused() : nullptr;
    const ui::NodeRole role = focused != nullptr ? focused->semantics_role() : ui::NodeRole::Custom;

    // 输入框拥有全部按键：快捷键让路（Ctrl+S 之类也先不抢 避免吞字符）
    if (role == ui::NodeRole::TextField) return false;

    // 无修饰键的 Space 会激活聚焦控件 不能全局抢走
    if (event.mods == event::Modifier::None && event.key == event::KeyCode::Space) {
        switch (role) {
            case ui::NodeRole::Button:
            case ui::NodeRole::CheckBox:
            case ui::NodeRole::Radio:
            case ui::NodeRole::Slider:
            case ui::NodeRole::TabView:
            case ui::NodeRole::Menu:
            case ui::NodeRole::MenuItem:
                return false;
            default:
                break;
        }
    }

    return actions_.dispatch(event);
}

} // namespace xel::editor
