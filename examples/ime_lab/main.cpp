// IME 实验台：单行/多行 TextInput 的 preedit / commit 实测入口
// 手动：运行后点击输入框 切换系统输入法输入（默认 GLFW 与 Win32 后端都走平台 IME）
// 冒烟：COSINE_EXIT_AFTER=秒
// 单帧：COSINE_EXPORT_PNG=out.png 可用 COSINE_IME_PREEDIT 注入组合串核对 preedit 绘制

#include "events/event.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/text_input.hpp"
#include "xel_application.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <string>

namespace
{
constexpr float kW = 720.0f;
constexpr float kH = 420.0f;

int run()
{
    xel::Application app{{static_cast<int>(kW), static_cast<int>(kH), "ime_lab"}};

    auto panel = std::make_unique<xel::ui::Panel>(24.0f, 24.0f, kW - 48.0f, kH - 48.0f);
    panel->set_padding(16.0f);
    panel->set_spacing(10.0f);
    panel->set_cross_align(xel::ui::Align::top_left());

    panel->add(std::make_unique<xel::ui::Label>("IME Lab - preedit / commit", 22.0f));
    panel->add(std::make_unique<xel::ui::Label>(
        "Click a field and type with your system input method. Composition stays underlined; commit inserts final text.",
        14.0f));
    panel->add(std::make_unique<xel::ui::Label>("Single-line", 15.0f));

    auto single_owner = std::make_unique<xel::ui::TextInput>("", kW - 100.0f);
    auto* single = single_owner.get();
    panel->add(std::move(single_owner));

    panel->add(std::make_unique<xel::ui::Label>("Multiline", 15.0f));
    auto multiline_owner = std::make_unique<xel::ui::TextInput>("line 1\nline 2", kW - 100.0f);
    multiline_owner->set_multiline(true);
    multiline_owner->set_max_height(140.0f);
    auto* multiline = multiline_owner.get();
    panel->add(std::move(multiline_owner));

    auto status = std::make_unique<xel::ui::Label>("", 14.0f);
    status->set_wrap(true);
    auto* status_ptr = status.get();
    panel->add(std::move(status));

    app.ui().root().add(std::move(panel));

    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) {
        app.ui().tick(1.0f / 60.0f);
        app.ui().set_focus(single);
        if (const char* preedit_text = std::getenv("COSINE_IME_PREEDIT")) {
            xel::event::InputEvent preedit;
            preedit.type = xel::event::InputEvent::Type::ImePreedit;
            preedit.text = preedit_text;
            app.ui().dispatch(preedit);
        }
        app.ui().tick(1.0f / 60.0f);
        const bool ok = app.save_png(png, static_cast<std::uint32_t>(kW),
                                     static_cast<std::uint32_t>(kH));
        std::cout << (ok ? "exported " : "export failed ") << png << '\n';
        return ok ? 0 : 1;
    }

    return app.run([&](float) {
        status_ptr->set_text("single preedit: [" + single->preedit() + "]  committed: [" +
                             single->text() + "]   multiline preedit: [" + multiline->preedit() +
                             "]  committed: [" + multiline->text() + "]");
    });
}
} // namespace

int main()
{
    try {
        return run();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ime_lab fatal: %s\n", error.what());
        return 1;
    }
}
