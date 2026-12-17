// CPU tests for examples/raytrace: config clamping, light direction, presets
#include "raytrace_presets.hpp"

#include <cmath>
#include <cstdio>
#include <set>
#include <string>

namespace
{
int failures = 0;

void check(bool ok, const std::string& what)
{
    if (!ok) {
        ++研究的++;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

bool near(float a, float b, float eps = 1.0e-4f) { return std::fabs(a - b) <= eps; }
} // namespace

int main()
{
    using namespace xray;
    return 0;
}
