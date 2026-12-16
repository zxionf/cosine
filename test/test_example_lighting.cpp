// CPU tests for examples/lighting: direction mapping, model names, presets
#include "lighting_presets.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <set>

namespace
{
int failures = 0;

void check(bool ok, const std::string& what)
{
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

bool near(float a, float b, float eps = 1.0e-4f) { return std::fabs(a - b) <= eps; }
} // namespace

int main()
{
    using namespace xlight;

    // model metadata
    {
        std::set<std::string> names;
        for (int i = 0; i < kModelCount; ++i) {
            const auto model = static_cast<LightModel>(i);
            names.insert(model_name(model));
            check(model_hint(model) != nullptr && model_hint(model)[0] != '\0',
                  "model hint nonempty");
        }
        check(kModelCount == 6, "six light models");
        check(static_cast<int>(names.size()) == kModelCount, "model names distinct");
    }

    // light direction math
    {
        LightingConfig c;
        c.azimuth = 0.0f;
        c.elevation = 0.0f;
        glm::vec3 d = light_direction(c);
        check(near(d.x, 0.0f) && near(d.y, 0.0f) && near(d.z, 1.0f), "az0 el0 -> +Z");

        c.azimuth = 90.0f;
        d = light_direction(c);
        check(near(d.x, 1.0f) && near(d.y, 0.0f) && near(d.z, 0.0f), "az90 el0 -> +X");

        c.azimuth = 0.0f;
        c.elevation = 90.0f;
        d = light_direction(c);
        check(near(d.x, 0.0f) && near(d.y, 1.0f) && near(d.z, 0.0f), "el90 -> +Y");

        c.azimuth = -90.0f;
        c.elevation = 0.0f;
        d = light_direction(c);
        check(near(d.x, -1.0f) && near(d.y, 0.0f) && near(d.z, 0.0f), "az-90 -> -X");

        for (float az : {-180.0f, -45.0f, 35.0f, 170.0f}) {
            for (float el : {-10.0f, 30.0f, 89.0f}) {
                c.azimuth = az;
                c.elevation = el;
                d = light_direction(c);
                check(near(glm::length(d), 1.0f, 1.0e-3f), "direction is unit length");
            }
        }
    }

    // default lighting fields match original Lambert constants
    {
        LightingConfig c;
        check(c.model == LightModel::Lambert, "default model Lambert");
        check(near(c.ambient, 0.38f) && near(c.intensity, 0.72f), "default ambient/intensity");
        check(near(c.specular, 0.35f) && near(c.shininess, 32.0f), "default specular/shininess");
        check(near(c.azimuth, 40.0f) && near(c.elevation, 45.0f), "default light angles");
        check(c.grid && !c.wire && c.hud, "default toggles");
    }

    // presets
    {
        std::set<std::string> names;
        for (int i = 0; i < kPresetCount; ++i) {
            names.insert(preset_name(i));
        }
        check(static_cast<int>(names.size()) == kPresetCount, "preset names distinct");

        for (int i = 0; i < kPresetCount; ++i) {
            LightingConfig c;
            c.grid = false;
            c.wire = true;
            c.hud = false;
            apply_preset(i, c);
            check(c.grid == false && c.wire == true && c.hud == false,
                  "preset does not touch view toggles");
            check(c.azimuth >= -180.0f && c.azimuth <= 180.0f, "preset azimuth in slider range");
            check(c.elevation >= -10.0f && c.elevation <= 89.0f, "preset elevation in slider range");
            check(c.ambient >= 0.0f && c.ambient <= 1.0f, "preset ambient in slider range");
            check(c.intensity >= 0.0f && c.intensity <= 2.0f, "preset intensity in slider range");
            check(c.specular >= 0.0f && c.specular <= 2.0f, "preset specular in slider range");
            check(c.shininess >= 1.0f && c.shininess <= 128.0f,
                  "preset shininess in slider range");
            LightingConfig again;
            apply_preset(i, again);
            check(again.model == c.model && near(again.azimuth, c.azimuth)
                      && near(again.elevation, c.elevation) && near(again.ambient, c.ambient)
                      && near(again.intensity, c.intensity) && near(again.specular, c.specular)
                      && near(again.shininess, c.shininess),
                  "preset deterministic");
        }

        LightingConfig preset0;
        apply_preset(0, preset0);
        const LightingConfig defaults;
        check(preset0.model == defaults.model && near(preset0.azimuth, defaults.azimuth)
                  && near(preset0.elevation, defaults.elevation)
                  && near(preset0.ambient, defaults.ambient)
                  && near(preset0.intensity, defaults.intensity)
                  && near(preset0.specular, defaults.specular)
                  && near(preset0.shininess, defaults.shininess),
              "preset 0 matches defaults");
    }

    if (failures != 0) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("example lighting tests passed\n");
    return 0;
}
