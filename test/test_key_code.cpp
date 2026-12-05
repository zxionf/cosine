#include "events/key_code.hpp"

#include <cassert>
#include <iostream>

int main()
{
    using namespace xel::event;

    const Modifier both = Modifier::Shift | Modifier::Control;
    assert(has_modifier(both, Modifier::Shift));
    assert(has_modifier(both, Modifier::Control));
    assert(!has_modifier(both, Modifier::Alt));
    assert(!has_modifier(Modifier::None, Modifier::Shift));
    assert(KeyCode::Tab != KeyCode::Enter);
    // 字母区连续：快捷键解析与 GLFW 映射都按偏移算。
    assert(static_cast<int>(KeyCode::Z) - static_cast<int>(KeyCode::A) == 25);

    std::cout << "key code tests passed\n";
    return 0;
}
