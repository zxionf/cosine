#pragma once

#include <cmath>
#include <cstdint>

#include <glm/glm.hpp>

#include "ui/style/style_types.hpp"

#include "ui/layout/scroll_mode.hpp"
#include "ui/scroll/scroll_bar.hpp"

namespace xel::ui
{
enum class Density
{
    Compact,
    Normal,
    Spacious,
};

enum class FocusStyle
{
    Outline,
    Border,
};

enum class FocusPolicy
{
    Keyboard,
    Always,
    Never,
};

struct BoxStyle
{
    glm::vec4 fill{0.0f, 0.0f, 0.0f, 0.0f};
    glm::vec4 border{0.0f, 0.0f, 0.0f, 0.0f};
    float border_width = 0.0f;
    float radius = 0.0f;
    glm::vec4 text{1.0f, 1.0f, 1.0f, 1.0f};
    float text_size = 16.0f;
    // 字号档位：角色想表达「这类控件用小字」时读它 而不是让控件直读 small_text_size
    TextSize text_size_role = TextSize::Body;
};

// 颜色书写约定：
//   主题里的颜色一律按 **sRGB 直觉值**书写（十六进制） 存储为**线性值**
//   渲染目标是 *_SRGB 格式 硬件在写出时做线性 → sRGB 编码
//   所以着色器必须拿到线性色 反过来说：写 #161A20 就应该显示成 #161A20
inline float srgb_to_linear(float channel)
{
    if (channel <= 0.04045f) return channel / 12.92f;
    return std::pow((channel + 0.055f) / 1.055f, 2.4f);
}

inline glm::vec4 srgb_hex(std::uint32_t rgb, float alpha = 1.0f)
{
    const float r = static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(rgb & 0xFFu) / 255.0f;
    return {srgb_to_linear(r), srgb_to_linear(g), srgb_to_linear(b), alpha};
}

struct ToneColors
{
    glm::vec4 text;
    glm::vec4 soft;
    glm::vec4 border;
    glm::vec4 solid;
    glm::vec4 on;
};
struct Theme
{
    // 深色主题：中性灰黑 + 低饱和蓝强调色
    glm::vec4 window_bg{srgb_hex(0x111214)};
    glm::vec4 panel_bg{srgb_hex(0x17191C)};
    glm::vec4 panel_border{srgb_hex(0x2E3239)};
    // 浮层（窗口）专用：比 panel_bg 亮一档 压在其他面板之上时能看出层次
    glm::vec4 elevated{srgb_hex(0x212429)};
    glm::vec4 elevated_border{srgb_hex(0x414750)};
    // 窗口标题栏 / 顶栏 chrome 底色
    glm::vec4 chrome_bg{srgb_hex(0x1C1F23)};
    // 分割条常态色：1px 细线 仅做边界提示
    glm::vec4 splitter{srgb_hex(0x2A2E34)};
    glm::vec4 text{srgb_hex(0xD8DADF)};
    glm::vec4 text_disabled{srgb_hex(0x5E6167)};
    glm::vec4 text_muted{srgb_hex(0x8A8D93)};

    glm::vec4 button_bg{srgb_hex(0x262A2F)};
    glm::vec4 button_hover{srgb_hex(0x333841)};
    // 深色下按下态提亮 压暗会落到 panel_bg 上 按钮像消失
    glm::vec4 button_pressed{srgb_hex(0x404750)};
    glm::vec4 button_disabled{srgb_hex(0x1E2125)};
    // 低饱和蓝：焦点环、勾选、滑动填充、进度填充的唯一来源
    glm::vec4 accent{srgb_hex(0x6699E8)};
    // 强调色当文字时用更亮的一档
    glm::vec4 accent_text{srgb_hex(0xA5C0EB)};
    // accent 填充上的文字色 对比度要求 >= 4.5:1
    glm::vec4 accent_on{srgb_hex(0x0B1017)};

    glm::vec4 slider_track{srgb_hex(0x2E3239)};
    glm::vec4 slider_handle{srgb_hex(0xD8DADF)};
    // 滑轨 hover 态底色
    glm::vec4 track_hover{srgb_hex(0x40474F)};

    // 滚动条滑块：与 Track 槽的对比度 >= 2.2:1
    glm::vec4 thumb{srgb_hex(0x8B9099)};
    glm::vec4 thumb_hover{srgb_hex(0xA9AEB7)};

    glm::vec4 text_input_bg{srgb_hex(0x101215)};
    glm::vec4 text_input_border{srgb_hex(0x464C56)};
    glm::vec4 text_input_selection{srgb_hex(0x6699E8, 0.30f)};
    glm::vec4 text_input_cursor{srgb_hex(0xD8DADF)};
    glm::vec4 text_input_border_hover{srgb_hex(0x69707B)};

    glm::vec4 tooltip_bg{srgb_hex(0x282C32, 0.98f)};
    // 数据行使用独立令牌 不再用白色低透明度叠色
    glm::vec4 row_stripe{srgb_hex(0x1B1E22)};
    glm::vec4 row_hover{srgb_hex(0x272B31)};
    glm::vec4 selection_bg{srgb_hex(0x2F4058)};

    // 内阴影：只用于 Surface 上缘 多层半透明条模拟
    glm::vec4 inset_shadow{0.0f, 0.0f, 0.0f, 0.04f};
    // 浮层投影：菜单/下拉/窗口/对话框 用多层圆角矩形近似轻阴影
    glm::vec4 shadow_color{0.0f, 0.0f, 0.0f, 0.18f};
    float shadow_offset_y = 2.0f;
    float shadow_spread = 3.0f;

    // 语义色 Success / Warning / Danger  Info 复用 accent  Neutral 复用 text
    ToneColors success{srgb_hex(0x8FBF9D), srgb_hex(0x1E2A22), srgb_hex(0x3C5645),
                       srgb_hex(0x2E6B43), srgb_hex(0xF2F7F3)};
    ToneColors warning{srgb_hex(0xD6B77E), srgb_hex(0x2A2418), srgb_hex(0x5C4C2E),
                       srgb_hex(0x8A6526), srgb_hex(0xFFF8EA)};
    ToneColors danger{srgb_hex(0xD99292), srgb_hex(0x2E1E20), srgb_hex(0x6A3D40),
                      srgb_hex(0x9C4046), srgb_hex(0xFFF5F5)};
    float inset_shadow_size = 0.0f;

    float text_size = 13.0f;
    float small_text_size = 11.0f;
    float heading_text_size = 15.0f;
    float padding = 8.0f;
    float spacing = 5.0f;
    float page_gutter = 12.0f;
    float section_gap = 10.0f;
    float card_padding = 10.0f;
    float control_gap = 6.0f;
    float wheel_step = 40.0f;
    float border = 1.0f;
    float control_height = 26.0f;
    float row_height = 24.0f;
    // 产品外壳与面板的派生尺寸 避免散落魔法数字
    float panel_header_height = 30.0f;
    float toolbar_height = 32.0f;
    float status_height = 24.0f;
    float property_row_height = 28.0f;
    float window_title_height = 32.0f;
    float checkbox_size = 16.0f;
    float slider_height = 4.0f;
    float scrollbar_width = 6.0f;
    float scrollbar_min_thumb = 20.0f;
    float scrollbar_margin = 0.0f;
    float scrollbar_hit_width = 12.0f;
    float scrollbar_fade_delay = 0.5f;
    float scrollbar_fade_duration = 0.2f;
    ScrollbarVisibility scrollbar_visibility = ScrollbarVisibility::Auto;
    ScrollbarPlacement scrollbar_placement = ScrollbarPlacement::Overlay;
    // 窗口 resize 命中带（像素）：边缘该范围内的鼠标命中 resize 而非内容
    float resize_margin = 4.0f;
    // 布局字面量（收口在此）：否则散在各控件里就是魔法数字
    //   dialog_*：DialogHost 的外边距与对话框最小/最大尺寸
    //   window_*：窗口最小宽、标题之外的最小内容高、拖动时保留的最小可见量
    //   splitter_handle：Splitter 手柄厚度
    //   section_inset：Section 内容相对标题条的内缩
    float dialog_margin = 24.0f;
    float dialog_min_width = 120.0f;
    float dialog_min_height = 80.0f;
    float window_min_width = 160.0f;
    float window_min_extra_height = 48.0f;
    float window_keep_visible = 48.0f;
    float splitter_handle = 1.0f;
    float section_inset = 10.0f;
    // 全局默认滚动模式；ScrollView 未显式覆盖时采用
    ScrollMode scroll_mode = ScrollMode::Smooth;

    // 圆角档位：radius 是控件默认圆角 radius_panel 是 docked 面板(直角)
    // radius_small 用于行/菜单项/card，radius_medium 用于窗口/浮层/tooltip
    float radius = 4.0f;
    float radius_small = 3.0f;
    float radius_medium = 6.0f;
    float radius_panel = 0.0f;
    // 胶囊/圆形圆角：取值故意很大 绘制时 clamp 到短边一半；classic 样式归零后变直角
    // Slider 轨道与手柄、Progress、Radio 用它 保证「圆形控件」也随圆角开关变化
    float radius_pill = 1000.0f;
    // 焦点环：画在控件外扩 focus_offset 的矩形上 厚度 focus_thickness
    float focus_thickness = 1.0f;
    float focus_offset = 1.0f;
    // 经典焦点框贴边、不外扩 因此不使用 focus_offset
    FocusStyle focus_style = FocusStyle::Outline;
    // 何时显示焦点框；与几何风格独立 由 with_focus_policy 设置
    FocusPolicy focus_policy = FocusPolicy::Keyboard;

    // 状态过渡时长（毫秒）：0 表示关闭动画 颜色立即到位
    float transition_ms = 120.0f;
    // 文字绘制是否对齐到整像素；控件可用 Label::set_pixel_snap 单独覆盖
    bool pixel_snap = true;

    Density density = Density::Normal;

    // 主题标识 用于 UI 显示与切换判断
    const char* name = "dark";

    // 解析「角色 + 状态」到具体外观；实现见 ui/style.hpp
    BoxStyle style(StyleRole role, ControlState state) const;
    const ToneColors& tone(Tone value) const;
    BoxStyle tone_style(Tone tone, ToneEmphasis emphasis, ControlState state) const;
    // 字号档位 → 像素：角色内部用它 控件需要单点小字号（如菜单快捷键）也可直接问
    float text_size_of(TextSize tier) const
    {
        switch (tier) {
            case TextSize::Small:   return small_text_size;
            case TextSize::Heading: return heading_text_size;
            case TextSize::Body:    break;
        }
        return text_size;
    }
    // 返回换了密度档位的副本；已处于目标档位时原样返回（幂等）
    Theme with_density(Density target) const;
    // 圆角与焦点风格的整组开关：rounded=false 时所有圆角归零并改用贴边焦点框（经典样式）
    // 单向变换：要回到圆角样式 请从基础主题重新派生（如 base.with_rounding(true)）
    Theme with_rounding(bool rounded) const;
    // 焦点显示时机：与几何风格正交 链式调用时后写者胜
    Theme with_focus_policy(FocusPolicy policy) const;
    // 状态过渡时长（毫秒）：负值归零（关闭动画）
    Theme with_transition_ms(float ms) const;
    // 圆角整体缩放：0 = 直角 1 = 默认档位 2 = 双倍；仅 0 时连 pill（圆形/胶囊）也归零
    Theme with_radius_scale(float scale) const;

    static Theme dark() { return Theme{}; }
    static Theme light();
};

inline float density_metric_factor(Density density)
{
    switch (density) {
        case Density::Compact:  return 0.85f;
        case Density::Spacious: return 1.15f;
        case Density::Normal:   break;
    }
    return 1.0f;
}

inline float density_text_factor(Density density)
{
    switch (density) {
        case Density::Compact:  return 0.90f;
        case Density::Spacious: return 1.10f;
        case Density::Normal:   break;
    }
    return 1.0f;
}

// 无 UIContext 时的只读回退主题（控件在独立测试/离屏工具里可能没有 context）
// 注意：主题改动只能经 `UIContext::set_theme()`
inline const Theme& theme()
{
    static const Theme value = Theme::dark();
    return value;
}
} // namespace xel::ui
