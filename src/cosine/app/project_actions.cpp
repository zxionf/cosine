#include "project_actions.hpp"

#include "model/serialize.hpp"
#include "platform/platform.hpp"
#include "ui/widgets/composites/dialog.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "ui/widgets/views/file_browser.hpp"

#include <filesystem>
#include <utility>

namespace xel::editor
{
ProjectActions::ProjectActions(ui::UIRoot& root, Document& document, Hooks hooks)
    : root_(&root), document_(&document), hooks_(std::move(hooks))
{
}

ProjectActions::~ProjectActions() = default;

void ProjectActions::new_project()
{
    document_->reset();
    if (hooks_.on_reset) hooks_.on_reset();
    if (hooks_.status) hooks_.status("new project", std::nullopt);
}

void ProjectActions::new_demo_project()
{
    document_->reset_demo();
    if (hooks_.on_reset) hooks_.on_reset();
    if (hooks_.status) hooks_.status("new demo template", std::nullopt);
}

void ProjectActions::new_project_dialog()
{
    if (root_ == nullptr || new_dialog_ != nullptr) {
        new_project();
        return;
    }
    auto dialog = std::make_unique<ui::Dialog>("New Project", 360.0f);
    ui::Dialog* dialog_ptr = dialog.get();
    dialog->add(std::make_unique<ui::Label>("Choose a project template"));
    dialog->add_action("Empty Project", [this, dialog_ptr] {
        dialog_ptr->dismiss();
        new_project();
    }, true);
    dialog->add_action("Demo Template", [this, dialog_ptr] {
        dialog_ptr->dismiss();
        new_demo_project();
    });
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });
    new_dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { new_dialog_ = nullptr; });
}

void ProjectActions::open_dialog()
{
    if (root_ == nullptr || dialog_ != nullptr) return;

    platform::FileDialogOptions native_options;
    native_options.title = "Open project";
    native_options.filters = {{"Cosine Project (*.cos)", "*.cos"},
                             {"All Files (*.*)", "*.*"}};
    if (!document_->path().empty()) {
        native_options.initial_directory =
            std::filesystem::path(document_->path()).parent_path().string();
    }
    const platform::FileDialogResult native = platform::open_file_dialog(native_options);
    if (native.supported) {
        if (!native.accepted) {
            if (hooks_.status) hooks_.status("open canceled", std::nullopt);
            return;
        }
        load(native.path);
        return;
    }

    auto dialog = std::make_unique<ui::Dialog>("Open project", 640.0f);
    ui::Dialog* dialog_ptr = dialog.get();

    auto browser = std::make_unique<ui::FileBrowser>(glm::vec2{600.0f, 260.0f});
    ui::FileBrowser* browser_ptr = browser.get();
    std::error_code dir_ec;
    const std::filesystem::path cwd = std::filesystem::current_path(dir_ec);
    browser->set_directory(dir_ec ? std::string{"."} : cwd.string());
    browser->set_extension_filter(".cos");

    auto name = std::make_unique<ui::TextInput>("", 400.0f);
    ui::TextInput* name_ptr = name.get();

    browser->set_on_select([browser_ptr, name_ptr] {
        const std::string& picked = browser_ptr->selected_name();
        if (picked.empty() || picked == "..") return;
        name_ptr->set_text(picked);
    });
    browser->set_on_activate([this, dialog_ptr, browser_ptr, name_ptr] {
        const std::string picked = browser_ptr->selected_name();
        if (picked.empty()) return;
        name_ptr->set_text(picked);
        const std::string path = browser_ptr->resolve(picked);
        dialog_ptr->dismiss();
        load(path);
    });
    dialog->add(std::move(browser));

    auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 600.0f, ui::theme().property_row_height);
    row->set_spacing(8.0f);
    row->set_cross_align(ui::Align::center_left());
    auto file_label = std::make_unique<ui::Label>("File");
    file_label->set_text_color(ui::theme().text_muted);
    row->add(std::move(file_label));
    row->add(std::move(name));
    dialog->add(std::move(row));

    dialog->add_action("Open", [this, dialog_ptr, browser_ptr, name_ptr] {
        const std::string path = browser_ptr->resolve(std::string{name_ptr->text()});
        dialog_ptr->dismiss();
        if (path.empty()) {
            if (hooks_.status) hooks_.status("open: no file selected", ui::Tone::Warning);
            return;
        }
        load(path);
    }, true);
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });

    dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { dialog_ = nullptr; });
}

void ProjectActions::save()
{
    if (document_->path().empty()) {
        save_as_dialog();
        return;
    }
    write(document_->path());
}

bool ProjectActions::write(const std::string& path)
{
    document_->project().selected_node = document_->selected();
    std::string error;
    if (!model::save_project_file(path, document_->project(), &error)) {
        if (hooks_.status) hooks_.status("save failed: " + error, ui::Tone::Danger);
        return false;
    }
    document_->set_path(path);
    document_->mark_saved();
    if (hooks_.on_saved) hooks_.on_saved(path);
    if (hooks_.status) hooks_.status("saved " + path, ui::Tone::Success);
    return true;
}

bool ProjectActions::load(const std::string& path)
{
    model::Project loaded;
    std::string error;
    if (!model::load_project_file(path, loaded, &error)) {
        if (hooks_.status) hooks_.status("open failed: " + error, ui::Tone::Danger);
        return false;
    }

    document_->adopt(std::move(loaded), path);
    if (hooks_.on_loaded) hooks_.on_loaded(path);
    if (hooks_.status) hooks_.status("opened " + path, ui::Tone::Success);
    return true;
}

void ProjectActions::save_as_dialog()
{
    if (root_ == nullptr || dialog_ != nullptr) return;

    platform::FileDialogOptions native_options;
    native_options.title = "Save project";
    native_options.default_name = document_->path().empty()
        ? std::string{"untitled.cos"}
        : std::filesystem::path(document_->path()).filename().string();
    native_options.default_extension = "cos";
    native_options.filters = {{"Cosine Project (*.cos)", "*.cos"},
                             {"All Files (*.*)", "*.*"}};
    if (!document_->path().empty()) {
        native_options.initial_directory =
            std::filesystem::path(document_->path()).parent_path().string();
    }
    const platform::FileDialogResult native = platform::save_file_dialog(native_options);
    if (native.supported) {
        if (!native.accepted) {
            if (hooks_.status) hooks_.status("save canceled", std::nullopt);
            return;
        }
        std::string path = native.path;
        if (std::filesystem::path(path).extension().empty()) path += ".cos";
        write(path);
        return;
    }

    auto dialog = std::make_unique<ui::Dialog>("Save project", 640.0f);
    ui::Dialog* dialog_ptr = dialog.get();

    auto browser = std::make_unique<ui::FileBrowser>(glm::vec2{600.0f, 240.0f});
    ui::FileBrowser* browser_ptr = browser.get();
    const std::string start_dir = document_->path().empty()
        ? std::filesystem::current_path().string()
        : std::filesystem::path(document_->path()).parent_path().string();
    browser->set_directory(start_dir);
    browser->set_extension_filter(".cos");

    const std::string initial_name = document_->path().empty()
        ? std::string{"untitled.cos"}
        : std::filesystem::path(document_->path()).filename().string();
    auto name = std::make_unique<ui::TextInput>(initial_name, 400.0f);
    ui::TextInput* name_ptr = name.get();

    browser->set_on_select([browser_ptr, name_ptr] {
        const std::string& picked = browser_ptr->selected_name();
        if (picked.empty() || picked == "..") return;
        name_ptr->set_text(picked);
    });
    dialog->add(std::move(browser));

    auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 600.0f, ui::theme().property_row_height);
    row->set_spacing(8.0f);
    row->set_cross_align(ui::Align::center_left());
    auto name_label = std::make_unique<ui::Label>("Name");
    name_label->set_text_color(ui::theme().text_muted);
    row->add(std::move(name_label));
    row->add(std::move(name));
    dialog->add(std::move(row));

    dialog->add_action("Save", [this, dialog_ptr, browser_ptr, name_ptr] {
        std::string name_text{name_ptr->text()};
        if (name_text.empty()) {
            if (hooks_.status) hooks_.status("save: empty file name", ui::Tone::Warning);
            return;
        }
        if (std::filesystem::path(name_text).extension().empty()) name_text += ".cos";
        const std::string path = browser_ptr->resolve(name_text);
        dialog_ptr->dismiss();
        write(path);
    }, true);
    dialog->add_action("Cancel", [dialog_ptr] { dialog_ptr->dismiss(); });

    dialog_ = ui::show_dialog(*root_, std::move(dialog), [this] { dialog_ = nullptr; });
}
} // namespace xel::editor
