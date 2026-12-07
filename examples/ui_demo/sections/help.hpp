// 悬停帮助：用虚函数挂文字 不给 Node 加数据成员
#pragma once

#include "ui/node.hpp"

#include <memory>
#include <string_view>
#include <utility>

namespace demo
{
// HelpT 只覆写 semantics_help 其余行为完全继承 T
template <typename T>
class HelpT : public T
{
public:
    template <typename... Args>
    explicit HelpT(const char* text, Args&&... args)
        : T(std::forward<Args>(args)...), text_(text)
    {
    }

    std::string_view semantics_help() const override { return text_; }

private:
    const char* text_ = nullptr;
};

template <typename T, typename... Args>
std::unique_ptr<HelpT<T>> help(const char* text, Args&&... args)
{
    return std::make_unique<HelpT<T>>(text, std::forward<Args>(args)...);
}
} // namespace demo
