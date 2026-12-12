#include "view.h"

#include <algorithm>
#include <cmath>

namespace model_preview {

namespace {

// Where the mesh goes in a square of `size`: turned, centered and scaled.
struct Frame {
    Point center;
    float scale = 1, sine = 0, cosine = 1, size = 0;

    // x to the right, y up, z towards the camera.
    Point Turn(const Point& p) const {
        return { p.x * cosine + p.z * sine, p.y, -p.x * sine + p.z * cosine };
    }
    Point Turned(const Point& p) const {
        return Turn({ p.x - center.x, p.y - center.y, p.z - center.z });
    }
    Point OnScreen(const Point& turned) const {
        return { size / 2 + turned.x * scale, size / 2 - turned.y * scale, turned.z };
    }
};

Frame Fit(const Mesh& mesh, float size, const View& view) {
    Frame frame;
    frame.size = size;
    Point low = mesh.triangles[0].corner[0].position, high = low;
    for (const Triangle& triangle : mesh.triangles) {
        for (const Corner& corner : triangle.corner) {
            const Point& p = corner.position;
            low = { std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z) };
            high = { std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z) };
        }
    }
    frame.center = { (low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2 };
    const float middle = frame.center.y + view.height * (high.y - low.y) / 2;
    // The width allows for any turn, so the character does not change size while it is turned.
    float radius = 0;
    for (const Triangle& triangle : mesh.triangles) {
        for (const Corner& corner : triangle.corner) {
            radius = std::max(radius, std::hypot(corner.position.x - frame.center.x, corner.position.z - frame.center.z));
        }
    }
    frame.scale = view.zoom * size * 0.94f / std::max({ high.y - low.y, 2 * radius, 1.0f });
    frame.center.y = middle;
    const float angle = view.yaw_degrees * 3.14159265f / 180.0f;
    frame.sine = std::sin(angle);
    frame.cosine = std::cos(angle);
    return frame;
}

// Light from the front, a little to the left and above; 0 to 1 for a normal of any length.
float Light(const Point& n) {
    const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    return length <= 0 ? 1.0f : std::max(0.0f, (-0.35f * n.x + 0.45f * n.y + 0.82f * n.z) / length);
}

// Position inside the texture, in original texels, after repeating, mirroring and clamping.
float Wrapped(float x, const Wrap& wrap) {
    if (wrap.clamp || wrap.period <= 0) {
        x = std::clamp(x, 0.0f, std::max(0.0f, wrap.size - 0.001f));
    }
    if (wrap.period > 0) {
        const float span = wrap.mirror ? 2 * wrap.period : wrap.period;
        x -= std::floor(x / span) * span;
        if (wrap.mirror && x >= wrap.period) {
            x = std::max(0.0f, span - x);
        }
    }
    return x;
}

// Bilinear.
void Sample(const Image& image, float x, float y, float out[4]) {
    x -= 0.5f;
    y -= 0.5f;
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const float fx = x - x0, fy = y - y0;
    out[0] = out[1] = out[2] = out[3] = 0;
    for (int j = 0; j < 2; ++j) {
        for (int i = 0; i < 2; ++i) {
            const int px = std::clamp(x0 + i, 0, image.width - 1), py = std::clamp(y0 + j, 0, image.height - 1);
            const float weight = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            const std::uint8_t* texel = &image.rgba[(static_cast<size_t>(py) * image.width + px) * 4];
            for (int c = 0; c < 4; ++c) {
                out[c] += weight * texel[c] / 255.0f;
            }
        }
    }
}

} // namespace

Picture Project(const Mesh& mesh, float size, const View& view) {
    Picture picture;
    if (mesh.triangles.empty()) {
        return picture;
    }
    const Frame frame = Fit(mesh, size, view);

    struct Face {
        float depth;
        float xy[6];
        std::uint32_t color;
    };
    std::vector<Face> faces;
    faces.reserve(mesh.triangles.size());
    for (const Triangle& triangle : mesh.triangles) {
        Point v[3];
        for (int i = 0; i < 3; ++i) {
            v[i] = frame.Turned(triangle.corner[i].position);
        }
        const Point a{ v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z };
        const Point b{ v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z };
        const Point n{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
        if (n.z <= 0) { // the camera looks along -Z
            continue;
        }
        const auto gray = static_cast<std::uint32_t>(60 + 180 * std::min(Light(n), 1.0f));
        Face face;
        face.depth = v[0].z + v[1].z + v[2].z;
        for (int i = 0; i < 3; ++i) {
            const Point p = frame.OnScreen(v[i]);
            face.xy[2 * i] = p.x;
            face.xy[2 * i + 1] = p.y;
        }
        face.color = 0xFF000000u | (gray << 16) | (gray << 8) | gray;
        faces.push_back(face);
    }
    std::stable_sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.depth < b.depth; });

    picture.points.reserve(faces.size() * 6);
    picture.colors.reserve(faces.size());
    for (const Face& face : faces) {
        picture.points.insert(picture.points.end(), face.xy, face.xy + 6);
        picture.colors.push_back(face.color);
    }
    return picture;
}

Image Render(const Mesh& mesh, int size, const View& view, std::uint32_t background) {
    constexpr int kSamples = 2; // drawn twice as large and averaged, to smooth the edges
    Image image;
    image.width = image.height = size;
    image.rgba.resize(static_cast<size_t>(size) * size * 4);
    const int side = size * kSamples;
    std::vector<std::uint32_t> color(static_cast<size_t>(side) * side, background);
    std::vector<float> depth(color.size(), -1e30f);

    const Frame frame = mesh.triangles.empty() ? Frame{} : Fit(mesh, static_cast<float>(side), view);
    for (const Triangle& triangle : mesh.triangles) {
        if (triangle.material >= mesh.materials.size()) {
            continue;
        }
        const Material& material = mesh.materials[triangle.material];
        Point p[3];
        float shade[3][3];
        for (int i = 0; i < 3; ++i) {
            const Corner& corner = triangle.corner[i];
            p[i] = frame.OnScreen(frame.Turned(corner.position));
            const float light = material.lit ? std::min(1.0f, 0.5f + 0.6f * Light(frame.Turn(corner.normal))) : 0;
            for (int c = 0; c < 3; ++c) {
                shade[i][c] = (material.lit ? light : corner.color[c]) * material.color[c];
            }
        }
        // Positive for faces turned to the camera (y points down on the screen).
        const float area = (p[2].x - p[0].x) * (p[1].y - p[0].y) - (p[1].x - p[0].x) * (p[2].y - p[0].y);
        if (area == 0 || (area < 0 && !material.two_sided)) {
            continue;
        }
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({ p[0].x, p[1].x, p[2].x }))));
        const int x1 = std::min(side - 1, static_cast<int>(std::ceil(std::max({ p[0].x, p[1].x, p[2].x }))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({ p[0].y, p[1].y, p[2].y }))));
        const int y1 = std::min(side - 1, static_cast<int>(std::ceil(std::max({ p[0].y, p[1].y, p[2].y }))));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float px = x + 0.5f, py = y + 0.5f;
                // Weights of the three corners.
                const float w0 = ((p[2].x - px) * (p[1].y - py) - (p[1].x - px) * (p[2].y - py)) / area;
                const float w1 = ((p[0].x - px) * (p[2].y - py) - (p[2].x - px) * (p[0].y - py)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f) {
                    continue;
                }
                const size_t at = static_cast<size_t>(y) * side + x;
                const float z = w0 * p[0].z + w1 * p[1].z + w2 * p[2].z;
                if (z <= depth[at]) {
                    continue;
                }
                float texel[4] = { 1, 1, 1, 1 };
                if (material.texture) {
                    const auto& c = triangle.corner;
                    const float s = w0 * c[0].s + w1 * c[1].s + w2 * c[2].s;
                    const float t = w0 * c[0].t + w1 * c[1].t + w2 * c[2].t;
                    Sample(*material.texture, Wrapped(s, material.s) * material.scale_s,
                           Wrapped(t, material.t) * material.scale_t, texel);
                    if (material.cutout && texel[3] < 0.5f) {
                        continue;
                    }
                }
                std::uint32_t out = 0xFF000000u;
                for (int channel = 0; channel < 3; ++channel) {
                    const float value = texel[channel] * (w0 * shade[0][channel] + w1 * shade[1][channel] +
                                                          w2 * shade[2][channel]);
                    out |= static_cast<std::uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f) << (8 * channel);
                }
                color[at] = out;
                depth[at] = z;
            }
        }
    }

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            for (int channel = 0; channel < 4; ++channel) {
                unsigned sum = 0;
                for (int j = 0; j < kSamples; ++j) {
                    for (int i = 0; i < kSamples; ++i) {
                        sum += (color[static_cast<size_t>(y * kSamples + j) * side + x * kSamples + i] >>
                                (8 * channel)) & 255;
                    }
                }
                image.rgba[(static_cast<size_t>(y) * size + x) * 4 + channel] =
                    static_cast<std::uint8_t>(sum / (kSamples * kSamples));
            }
        }
    }
    return image;
}

} // namespace model_preview
