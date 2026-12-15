#pragma once

// ── XEL UI Demo 三页控件总览 ──────────────────────────────────────
//
// 外壳 顶栏菜单 + 三标签 TabView + 状态栏
// 控件页 = gallery.cpp 布局页 = layout_page.cpp 浮层页 = overlay_page.cpp

#include "graphics/frame_stats.hpp"
#include "graphics/text/sdf_atlas.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/composites/tab_view.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/typography.hpp"
#include "ui/node.hpp"
#include "ui/style/theme.hpp"
#include "ui/system/root.hpp"
#include "ui/widgets/composites/hover_help_host.hpp"
namespace xel::ui
{
class UISystem;
class DebugWindow;
class ContextMenu;
} // namespace xel::ui

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace demo
{
// 本 demo 全部代码都在 namespace demo 内 用别名避免每处写 xel::
namespace ui = xel::ui;
namespace graphics = xel::graphics;

class Demo;

// 图集上传：由 main 注入（需要 Application::renderer） 返回图片槽号 失败返回 -1
// 放在构造期间执行 这样展示页里构建的图标一出生就有 slot
using AtlasUploadFn = std::function<graphics::TextureHandle(graphics::SdfAtlas&)>;

// 展示页注册项 widgets = 可交互控件 layout = 容器与布局
using BuildFn = void (*)(Demo&, ui::Vbox& column);

struct Section
{
    std::string id;
    std::string title;
    std::string summary;
    BuildFn build = nullptr;
};

// 展示页注册表（实现见 demo.cpp）
const std::vector<Section>& section_list();

// 外壳里需要被外部读写的部分（main 每帧刷新状态栏）
struct Shell
{
    ui::TabView* tabs = nullptr;  // 三标签页容器
    ui::Vbox* page = nullptr;     // 当前页面内容列
    ui::Label* status = nullptr;  // 底部状态栏文本
};

// 演示台状态：主题 DPI 交互反馈
class Demo
{
public:
    // set_ui_scale 由 main 注入（Application::set_ui_scale）；留空则不提供缩放开关
    // upload_atlas 由 main 注入（Renderer::create_texture）；留空则图标画占位
    Demo(ui::UIRoot& root, std::function<void(float)> set_ui_scale,
         AtlasUploadFn upload_atlas = {}, ui::UISystem* uisys = nullptr);
    ~Demo();

    Demo(const Demo&) = delete;
    Demo& operator=(const Demo&) = delete;

    ui::UIRoot& root() { return *root_; }
    // 右键菜单需要 UISystem（按键捕获走它）没有 UISystem 时返回 nullptr
    ui::UISystem* uisys() const { return uisys_; }
    Shell& shell() { return shell_; }
    const Section& section() const;

    // ── 展示页 ──────────────────────────────────────────────────────
    void show_section(int index);
    void show_section(const std::string& id);
    int current_index() const { return current_; }
    // 已构建页面数
    int built_page_count() const;

    // ── 主题（广度：明暗 / 圆角 / 焦点策略 / 过渡 / 密度）──────────────
    void toggle_dark();
    void set_dark(bool dark);
    bool dark() const { return dark_; }
    void toggle_rounded();
    void cycle_focus_policy();
    void set_density(ui::Density density);
    void cycle_density();
    void toggle_transitions();

    // ── DPI ──────────────────────────────────────────────────────
    void set_ui_scale(float scale);
    float ui_scale() const { return ui_scale_; }

    // ── MTSDF 图标图集 ────────────────────────────────────────────
    // 加载在构造时完成（assets/sdf/ui_icons.*）；贴图上传由 main 负责
    // 因为只有 Application 才拿得到 Renderer 未加载时 valid()==false
    // 图标会画占位方块而不是崩
    graphics::SdfAtlas& sdf_atlas() { return sdf_atlas_; }
    const graphics::SdfAtlas& sdf_atlas() const { return sdf_atlas_; }
    // 图集所在的图片槽（0 基）；-1 表示还没上传
    graphics::TextureHandle sdf_texture() const { return sdf_texture_; }
    // 交互反馈 任何页面都可以调用 写到状态栏
    void note(std::string text);

    // 页面布局卡片 主题切换时统一刷新内边距
    void track_card(ui::Panel* card) { cards_.push_back(card); }

    // 调试窗口 首次打开时才创建 避免默认多一个 root 子项
    void show_debug_window(int tab = -1);
    void toggle_debug_window();
    bool debug_window_visible() const;
    ui::DebugWindow* debug_window() const;
    ui::HoverHelpHost& hover_help() { return hover_help_; }
    // 右键菜单宿主：懒创建 整个 demo 共用一个（同时只有一个菜单）
    // 所有权在 root 这里只持裸指针
    ui::ContextMenu* context_menu();
    // 富内容由宿主提供 返回 nullptr 时回退到 semantics_help 文字
    void set_hover_help_factory(ui::HoverHelpHost::Factory factory)
    {
        hover_help_.set_factory(std::move(factory));
    }

    // ── 每帧（main 调用）：刷新状态栏 ──────────────────────────────
    void update(float dt, const graphics::FrameStats& stats, ui::Node* hovered,
                ui::Node* focused);

private:
    void build_shell();
    void build_top_bar(ui::Vbox& column);
    void build_status_bar(ui::Vbox& column);
    // 首次进入某页时构建
    void ensure_page(int index);
    void apply_theme();
    void update_tooltip(float dt, ui::Node* hovered);

    ui::UIRoot* root_ = nullptr;
    Shell shell_;
    std::function<void(float)> set_ui_scale_;
    AtlasUploadFn upload_atlas_;
    ui::UISystem* uisys_ = nullptr;
    std::unique_ptr<ui::DebugWindow> debug_window_;
    ui::ContextMenu* context_menu_ = nullptr;

    bool dark_ = true;
    bool rounded_ = true;
    ui::FocusPolicy focus_policy_ = ui::FocusPolicy::Keyboard;
    ui::Density density_ = ui::Density::Normal;
    bool transitions_ = true;
    float ui_scale_ = 1.0f;

    int current_ = 0;
    std::vector<ui::Vbox*> page_columns_;
    std::vector<bool> page_built_;
    std::vector<ui::Panel*> cards_;
    ui::HoverHelpHost hover_help_;

    graphics::SdfAtlas sdf_atlas_{};
    graphics::TextureHandle sdf_texture_ = graphics::kNoTexture;

    std::string note_;
};

// 创建演示台：构建外壳与展示页
std::unique_ptr<Demo> create(ui::UIRoot& root, std::function<void(float)> set_ui_scale,
                             AtlasUploadFn upload_atlas = {}, ui::UISystem* uisys = nullptr);

// ── 构建辅助 ─────────────────────────────────────────────────────
// 说明文字（自动换行）
ui::Paragraph& hint(ui::Node& parent, std::string text);
// 水平行：交叉轴居中、横向铺满；返回可继续 add 的 Hbox
ui::Hbox& row(ui::Node& parent, float spacing = 8.0f);
// 分组卡片：标题行 + 内容列 **不可折叠**（返回内容列 直接往里 add）
ui::Vbox& group(Demo& demo, ui::Vbox& column, std::string title);
// 间距块
void gap(ui::Node& parent, float height);
} // namespace demo
