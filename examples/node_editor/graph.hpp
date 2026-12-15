#pragma once

#include <glm/glm.hpp>

#include <vector>

// 节点图的纯数据层：节点类型 / 连线 / 几何 / 求值
// 不依赖 UI 也不依赖后端 所以可以直接写 CPU 测试
namespace xnode
{
enum class SocketType
{
    Float,
    Color,
};

struct SocketDef
{
    const char* name;
    SocketType type;
};

enum class NodeKind
{
    Value,    // 输出 Float（常量）
    Rgb,      // 输出 Color（常量）
    Math,     // A, B → Float
    Mix,      // A, B, 系数 → Color
    Checker,  // uv → Color（棋盘格）
    Gradient, // uv → Color（渐变）
    Preview,  // 色值 → 在节点里画出 16×16 的预览板
};

struct NodeDef
{
    NodeKind kind;
    const char* id;    // 稳定英文 id（菜单/测试用）
    const char* title; // 显示名
    std::vector<SocketDef> inputs;
    std::vector<SocketDef> outputs;
    glm::vec4 accent; // 标题条颜色（按类别区分）
};

const NodeDef& node_def(NodeKind kind);
// 菜单顺序（也是创建顺序）
const std::vector<NodeKind>& all_kinds();

struct Node
{
    int id = 0;
    NodeKind kind = NodeKind::Value;
    glm::vec2 pos{0.0f}; // 世界坐标 左上角
    float value = 0.5f;  // Value 的常量 / Math 的运算符下标
    glm::vec4 color{0.90f, 0.45f, 0.20f, 1.0f}; // Rgb 的颜色
};

struct Link
{
    int from_node = -1;
    int from_socket = 0;
    int to_node = -1;
    int to_socket = 0;
};

// 节点几何：尺寸与插口位置（相对节点左上角）
// 绘制与命中用同一份 保证「看到哪就是点到哪」
struct NodeLayout
{
    float width = 158.0f;
    float header = 24.0f;
    float row = 20.0f;
    float padding = 8.0f;
    float height = 0.0f;
    std::vector<glm::vec2> inputs;
    std::vector<glm::vec2> outputs;
};

NodeLayout node_layout(const Node& node);

// Math 的运算符（value 取下标）
const char* math_op_name(int op);
int math_op_count();

class Graph
{
public:
    // 加节点（id 自增）；返回新 id（引用会被后续 add 失效 所以不返回引用）
    int add(NodeKind kind, glm::vec2 pos);
    // 删节点并摘掉它的所有连线
    bool remove(int id);
    Node* find(int id);
    const Node* find(int id) const;
    // 同一个输入插口只能有一条连线 新的顶掉旧的
    bool connect(int from_node, int from_socket, int to_node, int to_socket);
    void disconnect_input(int to_node, int to_socket);
    const Link* incoming(int to_node, int to_socket) const;
    // 断开某输入上的连线并把它原来的输出端口回给调用方（拖拽重连用）
    bool detach_input(int to_node, int to_socket, Link& source);
    // 节点在绘制顺序里的位置（后画的在上层）
    void raise(int id);
    int index_of(int id) const;

    std::vector<Node> nodes;
    std::vector<Link> links;

private:
    int next_id_ = 1;
};

// 未连线输入的默认值
glm::vec4 default_input(SocketType type);

// 求值：插口统一按 glm::vec4 传（Float 只用 .x）
// 环会被打断并返回洋红色 不会死递归
glm::vec4 evaluate_output(const Graph& graph, int node_id, int socket, glm::vec2 uv);
glm::vec4 evaluate_input(const Graph& graph, int node_id, int socket, glm::vec2 uv);
} // namespace xnode
