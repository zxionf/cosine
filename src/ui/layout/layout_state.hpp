#pragma once

#include "ui/layout/measure_cache.hpp"

#include <glm/glm.hpp>
#include <cstdint>

namespace xel::ui
{
class Node;

// 布局状态部件：测量缓存 + 脏标记 + 内容占用
//
// 与 LayoutBox（布局意图）互补：LayoutBox 是「想要什么尺寸」 LayoutState 是
// 「本轮量出来的结果 + 是否要重排」 持有 owner 指针以沿 parent 链上行传播脏标记；
// 需要 Node 完整定义的方法（递归 / 布局轮次）实现在 layout_state.cpp
class LayoutState
{
public:
    explicit LayoutState(Node* owner) : owner_(owner) {}

    // ── 脏传播 ──
    void mark_dirty();
    void invalidate_recursive();
    void clear_dirty_recursive();
    bool dirty() const { return dirty_; }
    std::uint64_t structure_version() const { return structure_version_; }
    void bump_structure_version() { ++structure_version_; }

    // ── 测量缓存（mutable：测量本质是 memoization const 查询路径也要写）──
    void invalidate_measure() { cache_.invalidate(); }
    bool cache_hit(glm::vec2 constraints) const;
    bool cache_hit(const MeasureKey& probe) const { return cache_.hit(probe); }
    glm::vec2 cached() const { return cache_.result; }
    void store(glm::vec2 constraints, glm::vec2 result) const;
    void store(const MeasureKey& probe, glm::vec2 result) const { cache_.store(probe, result); }
    bool valid() const { return cache_.valid; }
    void mark_measured() { cache_.valid = true; notified_ = false; }

    // ── 内容占用（容器 arrange 时写入）──
    glm::vec2 content_extent() const { return content_extent_; }
    void set_content_extent(glm::vec2 extent) { content_extent_ = extent; }
    bool content_overflows(glm::vec2 bounds_size) const;

private:
    Node* owner_ = nullptr;
    mutable MeasureCache cache_;
    std::uint64_t structure_version_ = 1;
    bool dirty_ = true;
    bool notified_ = false;
    glm::vec2 content_extent_{0.0f, 0.0f};
};
} // namespace xel::ui
