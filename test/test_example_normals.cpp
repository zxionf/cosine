// CPU tests for examples/normals: flat normals / normal lines / uv panel / procedural normal map
#include "normal_geometry.hpp"
#include "normal_map.hpp"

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

bool near(float a, float b, float eps = 1.0e-4f) { return std::fabs(a - b) <= eps; }
} // namespace

int main()
{
    using namespace xnormal;

    // flat normals: duplicate per triangle, face normal matches cross product
    {
        xel::graphics::Mesh mesh = xel::graphics::make_box(glm::vec3(0.5f));
        const xel::graphics::Mesh flat = make_flat_normals(mesh);
        check(flat.indices.size() == mesh.indices.size(), "flat keeps triangle count");
        check(flat.vertices.size() == flat.indices.size(), "flat has 3 unique verts per triangle");
        bool ok = true;
        for (std::size_t t = 0; t + 2 < flat.indices.size(); t += 3) {
            const auto& v0 = flat.vertices[flat.indices[t + 0]];
            const auto& v1 = flat.vertices[flat.indices[t + 1]];
            const auto& v2 = flat.vertices[flat.indices[t + 2]];
            glm::vec3 cross = glm::cross(v1.pos - v0.pos, v2.pos - v0.pos);
            const float len = glm::length(cross);
            if (len < 1e-6f) {
                ok = false;
                break;
            }
            cross /= len;
            if (glm::length(v0.normal / glm::length(v0.normal) - cross) > 1e-3f) ok = false;
            if (glm::length(v1.normal - v2.normal) > 1e-4f) ok = false;
        }
        check(ok, "flat normals equal triangle face normals");
        check(make_flat_normals(xel::graphics::Mesh{}).vertices.empty(),
              "flat on empty mesh is empty");
    }

    // normal lines: 2 vertices per source vertex, fixed length, requested color
    {
        xel::graphics::Mesh mesh = xel::graphics::make_box(glm::vec3(0.5f));
        const glm::vec4 color{0.25f, 0.85f, 1.0f, 1.0f};
        const xel::graphics::Mesh lines = make_normal_lines(mesh, 0.35f, color);
        check(lines.vertices.size() == mesh.vertices.size() * 2, "line vertices = 2 per vertex");
        check(lines.indices.size() == mesh.vertices.size() * 2, "line indices = 2 per vertex");
        bool ok = true;
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            const auto& src = mesh.vertices[i];
            const auto& a = lines.vertices[i * 2 + 0];
            const auto& b = lines.vertices[i * 2 + 1];
            const glm::vec3 expected = src.pos + src.normal * 0.35f;
            if (glm::length(a.pos - src.pos) > 1e-4f) ok = false;
            if (glm::length(b.pos - expected) > 1e-4f) ok = false;
            if (glm::length(a.color - color) > 1e-4f || glm::length(b.color - color) > 1e-4f) ok = false;
        }
        check(ok, "normal lines follow vertex normals with requested length/color");
        check(make_normal_lines(mesh, 0.0f, color).vertices.empty(), "zero length -> no lines");
    }

    // face normal lines: 2 vertices per triangle from centroid
    {
        xel::graphics::Mesh mesh = xel::graphics::make_box(glm::vec3(0.5f));
        const glm::vec4 color{1.0f, 0.5f, 0.2f, 1.0f};
        const xel::graphics::Mesh lines = make_face_normal_lines(mesh, 0.4f, color);
        const std::size_t tris = mesh.indices.size() / 3;
        check(lines.vertices.size() == tris * 2, "face line vertices = 2 per triangle");
        bool ok = true;
        for (std::size_t t = 0; t < tris; ++t) {
            const auto& p0 = mesh.vertices[mesh.indices[t * 3 + 0]].pos;
            const auto& p1 = mesh.vertices[mesh.indices[t * 3 + 1]].pos;
            const auto& p2 = mesh.vertices[mesh.indices[t * 3 + 2]].pos;
            const glm::vec3 expected = (p0 + p1 + p2) / 3.0f;
            if (glm::length(lines.vertices[t * 2 + 0].pos - expected) > 1e-4f) ok = false;
            if (!near(glm::length(lines.vertices[t * 2 + 1].pos - expected), 0.4f, 1e-3f)) ok = false;
        }
        check(ok, "face normal lines start at centroid with requested length");
    }

    // uv panel: +Z normal, CCW winding, tiled uv
    {
        const glm::vec2 half{2.6f, 1.7f};
        const glm::vec2 tiles{2.0f, 2.0f};
        const xel::graphics::Mesh panel = make_uv_panel(half, tiles);
        check(panel.vertices.size() == 4 && panel.indices.size() == 6, "panel is a quad");
        bool ok = true;
        float max_u = 0.0f;
        float max_v = 0.0f;
        for (const auto& v : panel.vertices) {
            if (glm::length(v.normal - glm::vec3(0.0f, 0.0f, 1.0f)) > 1e-5f) ok = false;
            if (std::fabs(v.pos.x) > half.x + 1e-4f || std::fabs(v.pos.y) > half.y + 1e-4f) ok = false;
            if (std::fabs(v.pos.z) > 1e-5f) ok = false;
            max_u = std::fmax(max_u, v.uv.x);
            max_v = std::fmax(max_v, v.uv.y);
        }
        check(ok, "panel lies in XY facing +Z with half size");
        check(near(max_u, tiles.x) && near(max_v, tiles.y), "panel uv reaches requested tiles");
        bool ccw = true;
        for (std::size_t i = 0; i + 2 < panel.indices.size(); i += 3) {
            const auto& a = panel.vertices[panel.indices[i + 0]].pos;
            const auto& b = panel.vertices[panel.indices[i + 1]].pos;
            const auto& c = panel.vertices[panel.indices[i + 2]].pos;
            if (glm::cross(b - a, c - a).z <= 0.0f) ccw = false;
        }
        check(ccw, "panel triangles are CCW seen from +Z");
    }

    // procedural normal map
    {
        check(make_normal_map_pixels(0, 0.08f).empty(), "normal map size 0 -> empty");
        const int size = 16;
        const auto pixels = make_normal_map_pixels(size, 0.08f);
        check(pixels.size() == static_cast<std::size_t>(size) * size * 4u, "normal map size");
        const auto again = make_normal_map_pixels(size, 0.08f);
        check(pixels == again, "normal map deterministic");

        bool unit = true;
        bool alpha = true;
        bool positive_z = true;
        double total_z = 0.0;
        for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
            const glm::vec3 n{(pixels[i + 0] / 255.0f) * 2.0f - 1.0f,
                              (pixels[i + 1] / 255.0f) * 2.0f - 1.0f,
                              (pixels[i + 2] / 255.0f) * 2.0f - 1.0f};
            if (std::fabs(glm::length(n) - 1.0f) > 0.02f) unit = false;
            if (pixels[i + 3] != 255) alpha = false;
            if (n.z <= 0.0f) positive_z = false;
            total_z += n.z;
        }
        check(unit, "decoded normal map vectors are unit length");
        check(alpha, "normal map alpha is opaque");
        check(positive_z, "normal map vectors point out of the surface (+Z)");
    check(total_z / static_cast<double>(size * size) > 0.55, "normal map mostly faces +Z");

        const auto flat = make_normal_map_pixels(size, 0.0f);
        bool flat_ok = true;
        for (std::size_t i = 0; i + 3 < flat.size(); i += 4) {
            if (flat[i + 0] < 127 || flat[i + 0] > 129) flat_ok = false;
            if (flat[i + 1] < 127 || flat[i + 1] > 129) flat_ok = false;
            if (flat[i + 2] < 254) flat_ok = false;
            if (flat[i + 3] != 255) flat_ok = false;
        }
        check(flat_ok, "zero strength normal map is flat +Z");
    }

    if (failures != 0) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("example normals tests passed\n");
    return 0;
}
