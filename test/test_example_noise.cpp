// CPU tests for examples/noise: NoiseParams -> NoisePush mapping and presets
#include "noise_params.hpp"
#include "noise_presets.hpp"

#include <cmath>
#include <cstdio>
#include <string>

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

bool near(float a, float b, float eps = 1.0e-5f) { return std::fabs(a - b) <= eps; }

bool near2(glm::vec4 v, float x, float y, float z, float w)
{
    return near(v.x, x) && near(v.y, y) && near(v.z, z) && near(v.w, w);
}
} // namespace

int main()
{
    using namespace xnoise;

    const glm::vec4 rect{10.0f, 20.0f, 300.0f, 200.0f};
    const glm::vec2 viewport{800.0f, 600.0f};

    // defaults
    {
        NoiseParams p;
        const NoisePush push = p.to_push(rect, viewport, 0.0f);
        check(near2(push.rect, 10.0f, 20.0f, 300.0f, 200.0f), "rect passthrough");
        check(near(push.viewport.x, 800.0f) && near(push.viewport.y, 600.0f), "viewport passthrough");
        check(near2(push.field, 4.0f, 2.0f, 0.5f, 0.0f), "field defaults");
        check(near2(push.offset, 0.0f, 0.0f, 1.0f, 0.0f), "offset defaults");
        check(push.flags.x == 1u && push.flags.y == 1u && push.flags.z == 1u && push.flags.w == 5u,
              "flags defaults Perlin/Fbm/Heat/5");
        check(near2(push.extra, 7.0f, 0.0f, 0.0f, 6.0f), "extra defaults seed/time/tile/contour");
    }

    // time scaled by anim_speed
    {
        NoiseParams p;
        p.anim_speed = 0.5f;
        const NoisePush push = p.to_push(rect, viewport, 2.0f);
        check(near(push.extra.y, 1.0f), "extra.t = time * anim_speed");
        p.anim_speed = 0.0f;
        check(near(p.to_push(rect, viewport, 9.0f).extra.y, 0.0f), "anim_speed 0 freezes time");
    }

    // clamping
    {
        NoiseParams p;
        p.scale = 0.0f;
        p.lacunarity = 0.1f;
        p.gain = 0.0f;
        p.warp = 5.0f;
        p.contrast = 0.0f;
        p.bias = 5.0f;
        p.octaves = 0.0f;
        p.contour = 0.0f;
        NoisePush push = p.to_push(rect, viewport, 0.0f);
        check(near(push.field.x, 0.25f) && near(push.field.y, 1.0f) && near(push.field.z, 0.05f)
                  && near(push.field.w, 1.0f),
              "field clamped low");
        check(near(push.offset.z, 0.1f) && near(push.offset.w, 0.9f), "contrast/bias clamped low");
        check(push.flags.w == 1u && near(push.extra.w, 1.0f), "octaves/contour clamped low");

        p.scale = 1000.0f;
        p.lacunarity = 9.0f;
        p.gain = 5.0f;
        p.warp = 0.0f;
        p.contrast = 9.0f;
        p.bias = -5.0f;
        p.octaves = 99.0f;
        p.contour = 99.0f;
        push = p.to_push(rect, viewport, 0.0f);
        check(near(push.field.x, 64.0f) && near(push.field.y, 4.0f) && near(push.field.z, 1.0f)
                  && near(push.field.w, 0.0f),
              "field clamped high");
        check(near(push.offset.z, 4.0f) && near(push.offset.w, -0.9f), "contrast/bias clamped high");
        check(push.flags.w == 8u && near(push.extra.w, 32.0f), "octaves/contour clamped high");
    }

    // octaves rounded to int, enum passthrough, zero viewport guarded
    {
        NoiseParams p;
        p.octaves = 3.6f;
        p.type = NoiseType::Worley;
        p.compose = NoiseCompose::Ridged;
        p.display = NoiseDisplay::Relief;
        const NoisePush push = p.to_push(rect, {0.0f, -5.0f}, 0.0f);
        check(push.flags.w == 4u, "octaves rounded");
        check(push.flags.x == 3u && push.flags.y == 3u && push.flags.z == 3u, "enums passthrough");
        check(near(push.viewport.x, 1.0f) && near(push.viewport.y, 1.0f), "viewport clamped to >= 1");
    }

    // tileable rounds scale and sets flag
    {
        NoiseParams p;
        p.tileable = true;
        p.scale = 4.3f;
        NoisePush push = p.to_push(rect, viewport, 0.0f);
        check(near(push.field.x, 4.0f), "tileable rounds scale");
        check(near(push.extra.z, 1.0f), "tileable flag set");
        p.scale = 0.4f;
        push = p.to_push(rect, viewport, 0.0f);
        check(near(push.field.x, 1.0f), "tileable scale min 1");
        p.tileable = false;
        p.scale = 4.3f;
        push = p.to_push(rect, viewport, 0.0f);
        check(near(push.field.x, 4.3f) && near(push.extra.z, 0.0f), "non-tileable keeps fractional scale");
    }

    // presets
    {
        check(kPresetCount == 4, "preset count");
        bool distinct_names = true;
        for (int i = 0; i < kPresetCount; ++i) {
            const char* name = preset_name(i);
            distinct_names = distinct_names && name != nullptr && name[0] != '\0';
            for (int j = i + 1; j < kPresetCount; ++j) {
                if (std::string(name) == preset_name(j)) distinct_names = false;
            }
        }
        check(distinct_names, "preset names non-empty and distinct");

        NoiseParams p0;
        apply_preset(0, p0);
        NoisePush push = p0.to_push(rect, viewport, 0.0f);
        check(push.flags.x == 1u && push.flags.y == 1u && push.flags.z == 1u, "cloud preset");
        check(push.field.x > 1.0f && push.field.x <= 32.0f, "cloud scale in slider range");

        apply_preset(1, p0);
        push = p0.to_push(rect, viewport, 0.0f);
        check(push.flags.x == 1u && push.flags.y == 3u && push.flags.z == 3u, "terrain preset");

        apply_preset(2, p0);
        push = p0.to_push(rect, viewport, 0.0f);
        check(push.flags.x == 3u && push.flags.y == 0u && push.flags.z == 1u, "cells preset");

        apply_preset(3, p0);
        push = p0.to_push(rect, viewport, 0.0f);
        check(push.flags.x == 1u && push.flags.y == 2u && push.flags.z == 2u, "marble preset");

        // all preset values survive to_push unchanged (within UI slider ranges)
        for (int i = 0; i < kPresetCount; ++i) {
            NoiseParams p;
            apply_preset(i, p);
            const NoisePush q = p.to_push(rect, viewport, 0.0f);
            check(near(q.field.x, p.scale) && near(q.field.y, p.lacunarity)
                      && near(q.field.z, p.gain) && near(q.field.w, p.warp),
                  "preset field unclamped");
            check(q.flags.w >= 1u && q.flags.w <= 8u, "preset octaves in range");
        }
    }

    // reset_view
    {
        NoiseParams p;
        p.scale = 12.0f;
        p.offset = {3.0f, -2.0f};
        p.reset_view();
        check(near(p.scale, 4.0f) && near2(glm::vec4{p.offset, 0.0f, 0.0f}, 0.0f, 0.0f, 0.0f, 0.0f),
              "reset_view");
    }

    if (failures == 0) {
        std::printf("example noise tests passed\n");
        return 0;
    }
    std::printf("%d failure(s)\n", failures);
    return 1;
}
