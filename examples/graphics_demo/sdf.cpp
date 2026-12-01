#include "sdf.hpp"

#include <algorithm>

namespace gdemo::sdf
{
float circle(glm::vec2 p, float radius)
{
    return glm::length(p) - radius;
}

float rounded_box(glm::vec2 p, glm::vec2 half, float radius)
{
    const float r = std::max(radius, 0.0f);
    const glm::vec2 q = glm::abs(p) - half + glm::vec2{r, r};
    return glm::length(glm::max(q, glm::vec2{0.0f})) + std::min(std::max(q.x, q.y), 0.0f) - r;
}

float coverage(float distance, float step)
{
    if (!(step > 0.0f)) return 0.0f;
    return std::clamp(0.5f - distance / step, 0.0f, 1.0f);
}
} // namespace gdemo::sdf
