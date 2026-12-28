// 阶段 5.1：自动保存 / 崩溃恢复与原项目路径 / 选择状态测试
#include "cosine/document/autosave.hpp"
#include "cosine/document/document.hpp"

#include "model/command.hpp"
#include "model/resources.hpp"
#include "model/serialize.hpp"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int main()
{
    using namespace xel;
    using editor::AutosaveManager;
    using editor::Document;
    using editor::RecoveryInfo;

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_autosave_test_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    assert(!ec);

    Document document;
    const scene::NodeId card = document.demo_card();
    assert(card != scene::kInvalidNode);
    const scene::NodeId image_id = document.scene().create(scene::NodeType::Shape, "ImageNode");
    document.select(image_id);
    assert(document.project().selected_node == image_id);

    const std::filesystem::path original_path = dir / "project.cos";
    document.set_path(original_path.string());

    const std::filesystem::path asset_path =
        std::filesystem::absolute(dir / "assets" / "cover.png").lexically_normal();
    const std::uint32_t resource_id = model::ensure_resource(
        document.project(), model::ResourceType::Image, asset_path.string());
    document.push(std::make_unique<model::SetNodeImageCommand>(
        image_id, asset_path.string(), 42, resource_id));
    document.push(std::make_unique<model::SetPropertyCommand>(
        image_id, model::prop::Position, glm::vec2{321.0f, 123.0f}));
    assert(document.scene().find(image_id)->transform.position.x == 321.0f);
    assert(document.scene().find(image_id)->texture_resource == resource_id);
    assert(document.dirty());

    AutosaveManager autosave(dir / "autosave.cos", 1.0f);
    autosave.tick(0.5f, document);
    assert(!autosave.has_recovery_file());
    autosave.tick(0.5f, document);
    assert(autosave.has_recovery_file());
    assert(std::filesystem::exists(autosave.metadata_path(), ec));
    std::string error;
    assert(autosave.save(document, &error));
    assert(error.empty());

    RecoveryInfo info;
    assert(autosave.read_info(info, &error));
    assert(info.present && info.original_path == original_path.string());

    // 恢复：新文档 保留项目路径 / 脏状态 / 选择 / 资源引用 / 属性修改
    Document recovered;
    assert(autosave.recover(recovered, &error));
    assert(error.empty());
    assert(recovered.path() == original_path.string());
    assert(recovered.dirty());
    assert(recovered.selected() == image_id);
    assert(recovered.project().selected_node == image_id);
    const auto* recovered_image = recovered.scene().find(image_id);
    assert(recovered_image != nullptr &&
           recovered_image->transform.position.x == 321.0f &&
           recovered_image->type == scene::NodeType::Image &&
           recovered_image->texture_resource == resource_id);
    assert(recovered.project().resources.size() == 1);
    assert(recovered.project().resources[0].path == "assets/cover.png");
    assert(recovered_image->texture_path == "assets/cover.png");
    const std::string resolved = model::resolve_resource_path(
        recovered.path(), recovered_image->texture_path);
    assert(std::filesystem::path(resolved).lexically_normal() ==
           std::filesystem::absolute(dir / "assets" / "cover.png").lexically_normal());

    // clear 清理恢复文件和元数据
    assert(autosave.clear(&error));
    assert(!autosave.has_recovery_file());
    assert(!std::filesystem::exists(autosave.metadata_path(), ec));

    // 未修改文档不会写恢复文件
    Document clean;
    clean.set_path(original_path.string());
    autosave.tick(5.0f, clean);
    assert(!autosave.has_recovery_file());

    // 损坏恢复文件恢复失败且不改动已有 Document
    const auto corrupt_path = dir / "corrupt_autosave.cos";
    {
        std::ofstream corrupt(corrupt_path, std::ios::binary | std::ios::trunc);
        corrupt << "broken recovery";
    }
    AutosaveManager corrupt_autosave(corrupt_path, 1.0f);
    Document intact;
    const scene::NodeId marker = intact.scene().create(scene::NodeType::Group, "Marker");
    intact.select(marker);
    error.clear();
    assert(!corrupt_autosave.recover(intact, &error));
    assert(!error.empty());
    assert(intact.scene().find(marker) != nullptr);
    assert(intact.selected() == marker);

    // 选择状态经 .cosine 保存/读取往返
    const auto save_path = dir / "selection.cos";
    document.project().selected_node = document.selected();
    assert(model::save_project_file(save_path.string(), document.project(), &error));
    model::Project selection_loaded;
    assert(model::load_project_file(save_path.string(), selection_loaded, &error));
    Document selection_document;
    selection_document.adopt(std::move(selection_loaded), save_path.string());
    assert(selection_document.selected() == image_id);

    // 保存失败路径：目录目标不覆盖且不留下 tmp
    const auto target_dir = dir / "directory.cos";
    std::filesystem::create_directories(target_dir, ec);
    assert(!model::save_project_file(target_dir.string(), document.project(), &error));
    assert(!error.empty());
    assert(!std::filesystem::exists(target_dir.string() + ".tmp", ec));

    std::filesystem::remove_all(dir, ec);
    std::printf("test_editor_autosave: all passed\n");
    return 0;
}
