#include "ui/layout/layout_state.hpp"

#include "ui/element/node.hpp"

namespace xel::ui
{
void LayoutState::mark_dirty()
{
    if (!in_layout_pass()) dirty_ = true;
    invalidate_measure();
    if (notified_) return;
    notified_ = true;
    if (owner_ != nullptr && owner_->parent() != nullptr) {
        owner_->parent()->mark_layout_dirty();
    }
}

void LayoutState::invalidate_recursive()
{
    invalidate_measure();
    if (owner_ != nullptr) {
        owner_->for_each_child([](Node& child) { child.invalidate_measure_recursive(); });
    }
}

void LayoutState::clear_dirty_recursive()
{
    dirty_ = false;
    notified_ = false;
    if (owner_ != nullptr) {
        owner_->for_each_child([](Node& child) { child.clear_layout_dirty_recursive(); });
    }
}

bool LayoutState::cache_hit(glm::vec2 constraints) const
{
    MeasureKey probe;
    probe.constraints = constraints;
    probe.epoch = layout_epoch();
    return cache_.hit(probe);
}

void LayoutState::store(glm::vec2 constraints, glm::vec2 result) const
{
    MeasureKey probe;
    probe.constraints = constraints;
    probe.epoch = layout_epoch();
    cache_.store(probe, result);
}

bool LayoutState::content_overflows(glm::vec2 bounds_size) const
{
    constexpr float kEps = 0.5f;
    return content_extent_.x > bounds_size.x + kEps
        || content_extent_.y > bounds_size.y + kEps;
}
} // namespace xel::ui
