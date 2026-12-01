#include "demo.hpp"

#include "xel_application.hpp"

int main()
{
    xel::Application::Options options;
    options.width = 1280;
    options.height = 840;
    options.title = "xel graphics demo";

    xel::Application app{options};
    gdemo::Demo demo{app};
    demo.run();
    return 0;
}
