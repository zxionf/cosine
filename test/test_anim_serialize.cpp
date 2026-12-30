#include "model/serialize.hpp"

#include "model/easing.hpp"
#include "model/property.hpp"
#include "model/resources.hpp"
#include "model/scene.hpp"
#include "model/serialize.hpp"
#include "model/timeline.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
namespace ns = xel::scene;
namespace prop = xel::model::prop;
using xel::model::deserialize;
using xel::model::Easing;
using xel::model::Keyframe;
using xel::model::Project;
using xel::model::serialize;

constexpr float kEps = 1.0e-6f;

Project make_sample()
{
    Project p;
    const auto group = p.scene.create(ns::NodeType::Group, "group");
    auto* gnode = p.scene.find(group);
    gnode->transform.position = {10.0f, 20.0f};
    gnode->transform.rotation = 0.5f;
    gnode->transform.scale = {2.0f, 3.0f};

    const auto shape = p.scene.create(ns::NodeType::Shape, "shape");
    p.scene.set_parent(shape, group);
    auto* snode = p.scene.find(shape);
    snode->size = {40.0f, 30.0f};
    snode->color = {1.0f, 0.5f, 0.25f, 1.0f};
    snode->ellipse = true;
    snode->layer = 3;
    snode->locked = true;

    const auto text = p.scene.create(ns::NodeType::Text, "");
    p.scene.set_parent(text, shape);
    auto* tnode = p.scene.find(text);
    tnode->text = "你好\nworld";
    tnode->text_size = 22.0f;
    tnode->visible = false;

    // 1.1 新增的图片字段：路径是稳定标识 texture_id 是运行时槽号
    const auto cover = p.scene.create(ns::NodeType::Image, "cover");
    p.scene.set_parent(cover, group);
    auto* cnode = p.scene.find(cover);
    cnode->size = {64.0f, 48.0f};
    cnode->texture_path = "assets/images/cover.png";
    cnode->texture_id = 3;

    p.timeline.set_duration(3.5f);
    p.timeline.set_fps(30.0f);
    p.timeline.set_loop(false);
    p.timeline.set_time_scale(1.5f);

    auto& position = p.timeline.add_track(shape, prop::Position);
    position.add_key(Keyframe{0.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    Keyframe curved{2.0f, glm::vec2{100.0f, 50.0f}, Easing::CubicBezier};
    curved.custom = {0.2f, 0.6f, 0.8f, 0.1f};
    position.add_key(curved);

    auto& visible = p.timeline.add_track(group, prop::Visible);
    visible.add_key(Keyframe{0.0f, true, Easing::Linear});
    visible.add_key(Keyframe{1.0f, false, Easing::Linear});

    auto& label = p.timeline.add_track(text, prop::Text);
    label.add_key(Keyframe{0.5f, std::string{"phase 1"}, Easing::Linear});

    return p;
}

void test_round_trip()
{
    Project source = make_sample();
    source.settings.canvas = {640.0f, 360.0f};
    source.settings.background = {0.1f, 0.2f, 0.3f, 1.0f};
    source.settings.export_size = {800.0f, 450.0f};
    source.settings.export_fps = 24;
    source.settings.export_background = {0.4f, 0.5f, 0.6f, 1.0f};
    const std::vector<std::uint8_t> bytes = serialize(source);
    assert(bytes.size() > 16);
    assert(std::memcmp(bytes.data(), "CSNP", 4) == 0);
    assert(bytes[8] == xel::model::kFormatMajor && bytes[9] == xel::model::kFormatMinor);

    Project restored;
    std::string error;
    const bool ok = deserialize(bytes, restored, &error);
    if (!ok) std::fprintf(stderr, "round-trip failed: %s\n", error.c_str());
    assert(ok);

    // 图片路径与槽句柄必须原样回来
    const ns::Node* cover_node = nullptr;
    ns::NodeId cover_id = ns::kInvalidNode;
    for (const auto& entry : restored.scene.nodes()) {
        if (entry.second.name != "cover") continue;
        cover_node = &entry.second;
        cover_id = entry.first;
    }
    assert(cover_node != nullptr);
    assert(cover_node->texture_path == "assets/images/cover.png");
    assert(cover_node->texture_id == 3);
    assert(error.empty());

    assert(restored.scene.size() == 5); // root + group + shape + text + cover

    const auto root = static_cast<ns::NodeId>(1);
    const auto group = static_cast<ns::NodeId>(2);
    const auto shape = static_cast<ns::NodeId>(3);
    const auto text = static_cast<ns::NodeId>(4);

    assert(restored.scene.root() == root);

    const auto* r = restored.scene.find(root);
    const auto* g = restored.scene.find(group);
    const auto* s = restored.scene.find(shape);
    const auto* t = restored.scene.find(text);
    assert(r && g && s && t);
    assert(g->parent == root);

    assert(std::fabs(g->transform.position.x - 10.0f) < kEps);
    assert(std::fabs(g->transform.position.y - 20.0f) < kEps);
    assert(std::fabs(g->transform.rotation - 0.5f) < kEps);
    assert(std::fabs(g->transform.scale.x - 2.0f) < kEps);
    assert(std::fabs(g->transform.scale.y - 3.0f) < kEps);

    assert(std::fabs(s->size.x - 40.0f) < kEps);
    assert(std::fabs(s->color.y - 0.5f) < kEps);
    assert(s->ellipse);
    assert(s->layer == 3);
    assert(s->locked);
    assert(s->parent == group);

    assert(t->text == "你好\nworld");
    assert(std::fabs(t->text_size - 22.0f) < kEps);
    assert(!t->visible);
    assert(t->parent == shape);

    // 父子关系与顺序（group 挂在 root 下）
    assert(r->children.size() == 1 && r->children[0] == group);
    assert(g->children.size() == 2 && g->children[0] == shape && g->children[1] == cover_id);
    assert(s->children.size() == 1 && s->children[0] == text);

    // 时间轴元数据
    assert(std::fabs(restored.timeline.duration() - 3.5f) < kEps);
    assert(std::fabs(restored.timeline.fps() - 30.0f) < kEps);
    assert(!restored.timeline.loop());
    assert(std::fabs(restored.timeline.time_scale() - 1.5f) < kEps);

    // 轨道与关键帧
    assert(restored.timeline.tracks().size() == 3);
    const auto* position = restored.timeline.find_track(shape, prop::Position);
    assert(position && position->keys().size() == 2);
    assert(std::fabs(position->keys()[1].time - 2.0f) < kEps);
    assert(position->keys()[1].easing == Easing::CubicBezier);
    assert(std::fabs(position->keys()[1].custom.y2 - 0.1f) < kEps);
    assert(std::get<glm::vec2>(position->keys()[1].value).x == 100.0f);

    const auto* visible = restored.timeline.find_track(group, prop::Visible);
    assert(visible && visible->keys().size() == 2);
    assert(std::get<bool>(visible->keys()[0].value) == true);
    assert(std::get<bool>(visible->keys()[1].value) == false);

    const auto* label = restored.timeline.find_track(text, prop::Text);
    assert(label && label->keys().size() == 1);
    assert(std::get<std::string>(label->keys()[0].value) == "phase 1");

    // 项目设置（v1.2）：画布 / 导出
    assert(restored.settings.canvas == source.settings.canvas);
    assert(restored.settings.background == source.settings.background);
    assert(restored.settings.export_size == source.settings.export_size);
    assert(restored.settings.export_fps == source.settings.export_fps);
    assert(restored.settings.export_background == source.settings.export_background);
}

// 同一项目重复保存必须产生完全相同的字节
void test_deterministic()
{
    Project source = make_sample();
    const auto first = serialize(source);
    Project restored;
    std::string error;
    assert(deserialize(first, restored, &error));
    const auto second = serialize(restored);
    assert(first == second);
}

// 空项目也能往返（0 节点、0 轨道）
void test_empty_round_trip()
{
    Project empty;
    const auto bytes = serialize(empty);
    Project restored;
    std::string error;
    assert(deserialize(bytes, restored, &error));
    assert(restored.scene.size() == 1); // 只有默认 root
    assert(restored.scene.root() == 1);
    assert(restored.timeline.tracks().empty());
    assert(serialize(restored) == bytes);
}

void expect_fail(const std::vector<std::uint8_t>& bytes, const char* needle, int line)
{
    Project out;
    std::string error;
    const bool ok = deserialize(bytes, out, &error);
    if (ok || error.find(needle) == std::string::npos) {
        std::printf("line %d: expected error containing '%s', got '%s'\n", line, needle,
                    error.c_str());
        std::abort();
    }
}

#define EXPECT_FAIL(bytes, needle) expect_fail((bytes), (needle), __LINE__)

// 手工拼一个最小文件：只写节点表 便于构造非法层级
std::vector<std::uint8_t> make_raw(const std::vector<std::pair<std::uint64_t, std::vector<std::uint64_t>>>& nodes)
{
    std::vector<std::uint8_t> out;
    auto u8 = [&out](std::uint8_t v) { out.push_back(v); };
    auto u32 = [&out](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    };
    auto u64 = [&u32](std::uint64_t v) {
        u32(static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
        u32(static_cast<std::uint32_t>((v >> 32) & 0xFFFFFFFFu));
    };
    auto f32 = [&u32](float v) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &v, 4);
        u32(bits);
    };
    auto str = [&u32, &out](const char* s) {
        const auto len = static_cast<std::uint32_t>(std::strlen(s));
        u32(len);
        out.insert(out.end(), s, s + len);
    };

    out.insert(out.end(), {'C', 'S', 'N', 'P'});
    out.insert(out.end(), {0x0D, 0x0A, 0x1A, 0x0A});
    u8(1);
    u8(0);
    out.push_back(0);
    out.push_back(0); // flags
    u32(16);          // header_size

    u32(static_cast<std::uint32_t>(nodes.size()));
    for (const auto& [id, children] : nodes) {
        u64(id);
        u8(0); // Group
        u8(1); // visible
        f32(0.0f);
        f32(0.0f);
        f32(0.0f);
        f32(1.0f);
        f32(1.0f);
        f32(0.0f);
        f32(0.0f);
        for (int i = 0; i < 4; ++i) f32(1.0f);
        f32(16.0f);
        u32(0); // texture_id
        f32(1.0f);
        str("n");
        str("");
        u32(static_cast<std::uint32_t>(children.size()));
        for (std::uint64_t child : children) u64(child);
    }

    f32(5.0f); // duration
    f32(60.0f);
    u8(1);
    f32(1.0f);
    u32(0);       // track_count
    u32(0x21444E45); // end marker
    return out;
}

void test_error_paths()
{
    const auto valid = serialize(make_sample());

    // 空输入 / 截断
    EXPECT_FAIL(std::vector<std::uint8_t>{}, "unexpected end of file");
    {
        auto bytes = valid;
        bytes.resize(valid.size() / 2);
        Project out;
        std::string error;
        assert(!deserialize(bytes, out, &error));
        assert(error.find("unexpected end of file") != std::string::npos
               || error.find("missing end marker") != std::string::npos);
    }

    // 坏魔术
    {
        auto bytes = valid;
        bytes[0] = 'X';
        EXPECT_FAIL(bytes, "bad magic");
    }

    // guard 被文本模式污染
    {
        auto bytes = valid;
        bytes[4] = 0x00;
        EXPECT_FAIL(bytes, "text-mode");
    }

    // 主版本不支持
    {
        auto bytes = valid;
        bytes[8] = 2;
        bytes[9] = 0; // 断言的是 "2.0" 次版本也要对齐
        EXPECT_FAIL(bytes, "unsupported project version 2.0");
    }

    // 次版本比当前新
    {
        auto bytes = valid;
        bytes[9] = static_cast<std::uint8_t>(xel::model::kFormatMinor + 1);
        EXPECT_FAIL(bytes, "newer than this build");
    }

    // 缺结束标记
    {
        auto bytes = valid;
        bytes.resize(bytes.size() - 4);
        Project out;
        std::string error;
        assert(!deserialize(bytes, out, &error));
        assert(error.find("unexpected end of file") != std::string::npos
               || error.find("missing end marker") != std::string::npos);
    }

    // 自引用成环
    EXPECT_FAIL(make_raw({{1, {1}}}), "cycle");

    // 两个节点互相引用
    EXPECT_FAIL(make_raw({{1, {2}}, {2, {1}}}), "cycle");

    // 多重父
    EXPECT_FAIL(make_raw({{1, {3}}, {2, {3}}, {3, {}}}), "multiple parents");

    // 引用不存在的子节点
    EXPECT_FAIL(make_raw({{1, {9}}}), "unknown child");
}

void test_hierarchy_rebuild()
{
    // 合法层级：1 → 2 → 3
    const auto bytes = make_raw({{1, {2}}, {2, {3}}, {3, {}}});
    Project out;
    std::string error;
    assert(deserialize(bytes, out, &error));
    assert(out.scene.size() == 3);
    assert(out.scene.find(2)->parent == 1);
    assert(out.scene.find(3)->parent == 2);
    assert(out.scene.find(1)->children.size() == 1);
}
// 文件级读写：round-trip 一致 且落盘内容与 serialize() 字节相同
void test_file_round_trip()
{
    Project source;
    const auto node = source.scene.create(ns::NodeType::Shape, "Card");
    source.scene.set_parent(node, source.scene.root());
    if (auto* n = source.scene.find(node)) {
        n->transform.position = {12.0f, 34.0f};
        n->size = {80.0f, 40.0f};
    }
    source.timeline.set_duration(3.0f);
    auto& track = source.timeline.add_track(node, prop::Position);
    track.add_key({0.0f, glm::vec2{0.0f, 0.0f}, Easing::Linear});
    track.add_key({1.5f, glm::vec2{100.0f, 0.0f}, Easing::EaseInOut});

    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "cosine_serialize_test.cos";
    std::string error;
    assert(xel::model::save_project_file(path.string(), source, &error));
    assert(error.empty());

    Project loaded;
    assert(xel::model::load_project_file(path.string(), loaded, &error));
    assert(error.empty());
    assert(loaded.scene.size() == source.scene.size());
    const auto* restored = loaded.timeline.find_track(node, prop::Position);
    assert(restored != nullptr && restored->keys().size() == 2);
    assert(std::fabs(restored->keys()[1].time - 1.5f) < 1.0e-6f);

    // 读回字节：必须限定作用域 Windows 下句柄未关时 std::filesystem::remove 会失败（
    // Linux 允许删除打开中的文件 所以这个缺陷以前只在 Windows + assert 生效时才暴露）
    {
        std::ifstream in(path, std::ios::binary);
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                              std::istreambuf_iterator<char>());
        assert(bytes == xel::model::serialize(source));
    }

    std::error_code ec;
    std::filesystem::remove(path, ec);
    assert(!ec);
}

// 打不开的文件要给可读原因 而不是静默失败
void test_file_error_paths()
{
    Project p;
    std::string error;
    assert(!xel::model::save_project_file("/nonexistent-dir-xyz/a.cos", p, &error));
    assert(!error.empty());

    error.clear();
    assert(!xel::model::load_project_file("/nonexistent-file-xyz.cos", p, &error));
    assert(!error.empty());
}

void test_resource_references_and_selection()
{
    Project source;
    const auto a = source.scene.create(ns::NodeType::Image, "a");
    const auto b = source.scene.create(ns::NodeType::Image, "b");
    auto* an = source.scene.find(a);
    auto* bn = source.scene.find(b);
    an->texture_path = "assets/a.png";
    bn->texture_path = "assets/a.png";
    an->texture_resource = xel::model::ensure_resource(source, xel::model::ResourceType::Image,
                                                       an->texture_path);
    bn->texture_resource = an->texture_resource;
    bn->texture_path = "assets/b.png";
    const auto b_ref = xel::model::ensure_resource(source, xel::model::ResourceType::Image,
                                                   bn->texture_path);
    // 让 b 引用自己的资源 验证多节点引用表
    bn->texture_resource = b_ref;
    source.selected_node = b;

    const auto bytes = serialize(source);
    Project loaded;
    std::string error;
    assert(deserialize(bytes, loaded, &error));
    assert(error.empty());
    assert(loaded.resources.size() == 2);
    assert(loaded.resources[0].id == an->texture_resource);
    assert(loaded.resources[0].path == "assets/a.png");
    assert(loaded.resources[1].id == b_ref);
    assert(loaded.resources[1].path == "assets/b.png");
    assert(loaded.selected_node == b);
    const auto* loaded_a = loaded.scene.find(a);
    const auto* loaded_b = loaded.scene.find(b);
    assert(loaded_a != nullptr && loaded_b != nullptr);
    assert(loaded_a->texture_resource == an->texture_resource);
    assert(loaded_a->texture_path == "assets/a.png");
    assert(loaded_b->texture_resource == b_ref);
    assert(loaded_b->texture_path == "assets/b.png");
    assert(serialize(loaded) == bytes);

    // 同一路径自动合并成一个资源引用
    Project dedup;
    const auto n1 = dedup.scene.create(ns::NodeType::Image, "n1");
    const auto n2 = dedup.scene.create(ns::NodeType::Image, "n2");
    dedup.scene.find(n1)->texture_path = "same.png";
    dedup.scene.find(n2)->texture_path = "same.png";
    Project dedup_loaded;
    assert(deserialize(serialize(dedup), dedup_loaded, &error));
    assert(dedup_loaded.resources.size() == 1);
    assert(dedup_loaded.scene.find(n1)->texture_resource ==
           dedup_loaded.scene.find(n2)->texture_resource);
}

void test_relative_resource_and_failure_recovery()
{
    const auto stamp = std::filesystem::file_time_type::clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_r17_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir / "assets", ec);
    assert(!ec);

    Project source;
    const auto image = source.scene.create(ns::NodeType::Image, "image");
    auto* node = source.scene.find(image);
    const std::filesystem::path absolute_asset =
        std::filesystem::absolute(dir / "assets" / "a.png").lexically_normal();
    node->texture_path = absolute_asset.string();
    node->texture_resource = xel::model::ensure_resource(
        source, xel::model::ResourceType::Image, node->texture_path);
    source.selected_node = image;

    const std::filesystem::path project_path = dir / "project.cos";
    std::string error;
    assert(xel::model::save_project_file(project_path.string(), source, &error));
    assert(error.empty());
    assert(std::filesystem::exists(project_path, ec));
    assert(!std::filesystem::exists(project_path.string() + ".tmp", ec));

    Project loaded;
    assert(xel::model::load_project_file(project_path.string(), loaded, &error));
    assert(loaded.resources.size() == 1);
    assert(loaded.resources[0].path == "assets/a.png");
    assert(loaded.selected_node == image);
    const auto* loaded_node = loaded.scene.find(image);
    assert(loaded_node != nullptr && loaded_node->texture_path == "assets/a.png");
    const std::string resolved =
        xel::model::resolve_resource_path(project_path.string(), loaded_node->texture_path);
    assert(std::filesystem::path(resolved).lexically_normal() == absolute_asset);

    // 资源路径在项目目录外时保留原路径
    auto outside = loaded;
    outside.resources[0].path = (dir.parent_path() / "outside_asset.png").generic_string();
    outside.scene.find(image)->texture_path = outside.resources[0].path;
    const auto outside_path = dir / "outside.cos";
    assert(xel::model::save_project_file(outside_path.string(), outside, &error));
    Project outside_loaded;
    assert(xel::model::load_project_file(outside_path.string(), outside_loaded, &error));
    assert(outside_loaded.resources.size() == 1);
    assert(std::filesystem::path(outside_loaded.resources[0].path).is_absolute());

    // 损坏文件读取失败且不覆盖已有 Project
    const auto corrupt_path = dir / "corrupt.cos";
    {
        std::ofstream corrupt(corrupt_path, std::ios::binary | std::ios::trunc);
        corrupt << "not a cosine project";
    }
    Project existing = loaded;
    existing.selected_node = image;
    error.clear();
    assert(!xel::model::load_project_file(corrupt_path.string(), existing, &error));
    assert(!error.empty());
    assert(existing.selected_node == image);
    assert(existing.scene.find(image)->texture_path == "assets/a.png");

    // 原子保存失败不留下临时文件且原文件保留
    const auto directory_target = dir / "as_directory.cos";
    std::filesystem::create_directories(directory_target, ec);
    assert(xel::model::save_project_file(directory_target.string(), source, &error) == false);
    assert(!error.empty());
    assert(std::filesystem::is_directory(directory_target, ec));
    assert(!std::filesystem::exists(directory_target.string() + ".tmp", ec));

    // 损坏恢复文件不覆盖现有内存 Project
    assert(xel::model::load_project_file(corrupt_path.string(), existing, &error) == false);
    assert(existing.scene.find(image) != nullptr);
    std::filesystem::remove_all(dir, ec);
}
} // namespace

int main()
{
    test_round_trip();
    test_deterministic();
    test_empty_round_trip();
    test_error_paths();
    test_hierarchy_rebuild();
    test_file_round_trip();
    test_file_error_paths();
    test_resource_references_and_selection();
    test_relative_resource_and_failure_recovery();
    std::printf("test_anim_serialize: all passed\n");
    return 0;
}
