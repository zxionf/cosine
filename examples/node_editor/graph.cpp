#include "graph.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace xnode
{
namespace
{
// 标题条配色按类别区分（常量 / 运算 / 生成 / 输出）
constexpr glm::vec4 kConst{0.26f, 0.42f, 0.62f, 1.0f};
constexpr glm::vec4 kOp{0.44f, 0.34f, 0.58f, 1.0f};
constexpr glm::vec4 kGen{0.26f, 0.50f, 0.40f, 1.0f};
constexpr glm::vec4 kOut{0.58f, 0.36f, 0.24f, 1.0f};

const std::vector<NodeDef>& defs()
{
    static const std::vector<NodeDef> kDefs = {
        {NodeKind::Value, "value", "数值", {}, {{"值", SocketType::Float}}, kConst},
        {NodeKind::Rgb, "rgb", "颜色", {}, {{"颜色", SocketType::Color}}, kConst},
        {NodeKind::Math, "math", "运算",
         {{"A", SocketType::Float}, {"B", SocketType::Float}},
         {{"结果", SocketType::Float}}, kOp},
        {NodeKind::Mix, "mix", "混合",
         {{"A", SocketType::Color}, {"B", SocketType::Color}, {"系数", SocketType::Float}},
         {{"结果", SocketType::Color}}, kOp},
        {NodeKind::Checker, "checker", "棋盘", {}, {{"颜色", SocketType::Color}}, kGen},
        {NodeKind::Gradient, "gradient", "渐变", {}, {{"颜色", SocketType::Color}}, kGen},
        {NodeKind::Preview, "preview", "预览", {{"颜色", SocketType::Color}}, {}, kOut},
    };
    return kDefs;
}

// 节点里除插口行之外还要多少额外高度（色块 / 预览板）
float extra_height(NodeKind kind)
{
    switch (kind) {
        case NodeKind::Rgb: return 30.0f;
        case NodeKind::Math: return 20.0f;
        case NodeKind::Value: return 26.0f;
        case NodeKind::Preview: return 112.0f;
        default: return 0.0f;
    }
}

constexpr float kCycleColor[4] = {0.90f, 0.15f, 0.85f, 1.0f};
} // namespace

const std::vector<NodeKind>& all_kinds()
{
    static const std::vector<NodeKind> kKinds = {
        NodeKind::Value,  NodeKind::Rgb,   NodeKind::Math, NodeKind::Mix,
        NodeKind::Checker, NodeKind::Gradient, NodeKind::Preview,
    };
    return kKinds;
}

const NodeDef& node_def(NodeKind kind)
{
    for (const NodeDef& def : defs()) {
        if (def.kind == kind) return def;
    }
    return defs().front();
}

const char* math_op_name(int op)
{
    switch (op) {
        case 0: return "A + B";
        case 1: return "A - B";
        case 2: return "A × B";
        default: return "A ÷ B";
    }
}

int math_op_count() { return 4; }

NodeLayout node_layout(const Node& node)
{
    const NodeDef& def = node_def(node.kind);
    NodeLayout layout;
    const std::size_t rows = std::max(def.inputs.size(), def.outputs.size());
    layout.height = layout.header + layout.padding * 2.0f +
                    static_cast<float>(rows) * layout.row + extra_height(node.kind);

    const float first_row_y = layout.header + layout.padding + layout.row * 0.5f;
    layout.inputs.reserve(def.inputs.size());
    for (std::size_t i = 0; i < def.inputs.size(); ++i) {
        layout.inputs.push_back({0.0f, first_row_y + static_cast<float>(i) * layout.row});
    }
    layout.outputs.reserve(def.outputs.size());
    for (std::size_t i = 0; i < def.outputs.size(); ++i) {
        layout.outputs.push_back(
            {layout.width, first_row_y + static_cast<float>(i) * layout.row});
    }
    return layout;
}

int Graph::add(NodeKind kind, glm::vec2 pos)
{
    Node node;
    node.id = next_id_++;
    node.kind = kind;
    node.pos = pos;
    if (kind == NodeKind::Value) node.value = 0.5f;
    if (kind == NodeKind::Math) node.value = static_cast<float>(math_op_count() - 2); // 默认 A×B
    const int id = node.id;
    nodes.push_back(node);
    return id;
}

bool Graph::remove(int id)
{
    const int index = index_of(id);
    if (index < 0) return false;
    std::erase_if(links, [id](const Link& link) {
        return link.from_node == id || link.to_node == id;
    });
    nodes.erase(nodes.begin() + index);
    return true;
}

Node* Graph::find(int id)
{
    for (Node& node : nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

const Node* Graph::find(int id) const
{
    for (const Node& node : nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

int Graph::index_of(int id) const
{
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool Graph::connect(int from_node, int from_socket, int to_node, int to_socket)
{
    const Node* from = find(from_node);
    const Node* to = find(to_node);
    if (from == nullptr || to == nullptr) return false;
    if (from_node == to_node) return false; // 自连没有意义

    const NodeDef& from_def = node_def(from->kind);
    const NodeDef& to_def = node_def(to->kind);
    if (from_socket < 0 || from_socket >= static_cast<int>(from_def.outputs.size())) return false;
    if (to_socket < 0 || to_socket >= static_cast<int>(to_def.inputs.size())) return false;
    // 端口类型必须一致（颜色不能插进数值）
    if (from_def.outputs[static_cast<std::size_t>(from_socket)].type !=
        to_def.inputs[static_cast<std::size_t>(to_socket)].type) {
        return false;
    }

    disconnect_input(to_node, to_socket);
    links.push_back(Link{from_node, from_socket, to_node, to_socket});
    return true;
}

void Graph::disconnect_input(int to_node, int to_socket)
{
    std::erase_if(links, [to_node, to_socket](const Link& link) {
        return link.to_node == to_node && link.to_socket == to_socket;
    });
}

const Link* Graph::incoming(int to_node, int to_socket) const
{
    for (const Link& link : links) {
        if (link.to_node == to_node && link.to_socket == to_socket) return &link;
    }
    return nullptr;
}

bool Graph::detach_input(int to_node, int to_socket, Link& source)
{
    const Link* link = incoming(to_node, to_socket);
    if (link == nullptr) return false;
    source = *link;
    disconnect_input(to_node, to_socket);
    return true;
}

void Graph::raise(int id)
{
    const int index = index_of(id);
    if (index < 0 || index == static_cast<int>(nodes.size()) - 1) return;
    Node node = nodes[static_cast<std::size_t>(index)];
    nodes.erase(nodes.begin() + index);
    nodes.push_back(node);
}

glm::vec4 default_input(SocketType type)
{
    if (type == SocketType::Color) return {0.25f, 0.25f, 0.28f, 1.0f};
    return {0.5f, 0.5f, 0.5f, 1.0f};
}

namespace
{
// 一次求值用的记忆表：每个节点只有一个输出 所以按节点 id 记就行
class Evaluator
{
public:
    Evaluator(const Graph& graph, glm::vec2 uv) : graph_{graph}, uv_{uv} {}

    glm::vec4 output(int node_id)
    {
        const auto cached = memo_.find(node_id);
        if (cached != memo_.end()) return cached->second;
        if (visiting_.contains(node_id)) {
            cycle_ = true;
            return {kCycleColor[0], kCycleColor[1], kCycleColor[2], 1.0f};
        }

        const Node* node = graph_.find(node_id);
        if (node == nullptr) return {0.0f, 0.0f, 0.0f, 1.0f};

        const bool cycle_before = cycle_;
        visiting_.insert(node_id);
        glm::vec4 value = compute(*node);
        visiting_.erase(node_id);
        // 下游撞到环 结果不可信 整条链都染洋红
        if (cycle_ && !cycle_before) value = {kCycleColor[0], kCycleColor[1], kCycleColor[2], 1.0f};
        memo_.emplace(node_id, value);
        return value;
    }

    glm::vec4 input(int node_id, int socket)
    {
        const Node* node = graph_.find(node_id);
        if (node == nullptr) return glm::vec4{0.0f};
        const NodeDef& def = node_def(node->kind);
        if (socket < 0 || socket >= static_cast<int>(def.inputs.size())) return glm::vec4{0.0f};

        const Link* link = graph_.incoming(node_id, socket);
        if (link == nullptr) return default_input(def.inputs[static_cast<std::size_t>(socket)].type);
        return output(link->from_node);
    }

private:
    glm::vec4 compute(const Node& node)
    {
        switch (node.kind) {
            case NodeKind::Value: return {node.value, node.value, node.value, 1.0f};
            case NodeKind::Rgb: return node.color;
            case NodeKind::Checker: {
                // 4×4 格 与预览板取样的 16×16 对齐 边缘不会糊
                const float cell = std::floor(uv_.x * 4.0f) + std::floor(uv_.y * 4.0f);
                const float parity = std::fmod(cell, 2.0f) < 0.5f ? 0.12f : 0.86f;
                return {parity, parity, parity, 1.0f};
            }
            case NodeKind::Gradient: return {uv_.x, uv_.y, 0.55f, 1.0f};
            case NodeKind::Math: {
                const float a = input(node.id, 0).x;
                const float b = input(node.id, 1).x;
                const int op = static_cast<int>(node.value + 0.5f);
                float result = a;
                if (op == 0) result = a + b;
                else if (op == 1) result = a - b;
                else if (op == 2) result = a * b;
                else result = std::fabs(b) > 1.0e-6f ? a / b : 0.0f;
                return {result, result, result, 1.0f};
            }
            case NodeKind::Mix: {
                const glm::vec4 a = input(node.id, 0);
                const glm::vec4 b = input(node.id, 1);
                const float f = std::clamp(input(node.id, 2).x, 0.0f, 1.0f);
                return a * (1.0f - f) + b * f;
            }
            case NodeKind::Preview: return {0.0f, 0.0f, 0.0f, 1.0f};
        }
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }

    const Graph& graph_;
    glm::vec2 uv_;
    std::unordered_map<int, glm::vec4> memo_;
    std::unordered_set<int> visiting_;
    bool cycle_ = false;
};
} // namespace

glm::vec4 evaluate_output(const Graph& graph, int node_id, int socket, glm::vec2 uv)
{
    const Node* node = graph.find(node_id);
    if (node == nullptr) return {0.0f, 0.0f, 0.0f, 1.0f};
    const NodeDef& def = node_def(node->kind);
    if (socket < 0 || socket >= static_cast<int>(def.outputs.size())) return {0.0f, 0.0f, 0.0f, 1.0f};
    Evaluator eval{graph, uv};
    return eval.output(node_id);
}

glm::vec4 evaluate_input(const Graph& graph, int node_id, int socket, glm::vec2 uv)
{
    Evaluator eval{graph, uv};
    return eval.input(node_id, socket);
}
} // namespace xnode
