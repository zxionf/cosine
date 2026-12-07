// 展示页构建函数声明
#pragma once

#include "demo.hpp"

namespace demo::sections
{
void build_widgets(Demo& demo, ui::Vbox& column);
void build_layout_page(Demo& demo, ui::Vbox& column);
void build_overlays_page(Demo& demo, ui::Vbox& column);
} // namespace demo::sections
