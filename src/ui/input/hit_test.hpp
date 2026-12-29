#pragma once

#include "ui/node.hpp"

#include <glm/glm.hpp>

#include <vector>

namespace xel::ui::input
{
// 命中路径：根 → 目标（含两端） 按 layer 降序 → z 降序、最深优先
// 裁剪容器（clips_children）会挡掉超出自身矩形的内容
std::vector<Node*> hit_path(Node* root, glm::vec2 pos);

// 树包含：只做指针比较 不解引用 target（它可能已悬垂）
bool contains(const Node* root, const Node* target);
// 已知 target 存活（生命周期令牌有效）时的 O(depth) 成员判定
bool is_in_tree(const Node* root, const Node* target);

// 沿命中链由深到浅取第一个自报非 Arrow 光标的节点
Node* pointer_owner_at(Node* root, glm::vec2 pos);
} // namespace xel::ui::input
