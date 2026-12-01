#pragma once

#include <glm/glm.hpp>

namespace gdemo::sdf
{
// 有符号距离：负值在内部，0 在边界，正值在外部；以形状中心为原点。
float circle(glm::vec2 p, float radius);
float rounded_box(glm::vec2 p, glm::vec2 half, float radius);

// 距离 → 单格覆盖率：格中心距边界 d、格边长 step。
float coverage(float distance, float step);
} // namespace gdemo::sdf
