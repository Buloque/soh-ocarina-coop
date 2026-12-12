#pragma once

// Turns a mesh around the vertical axis and fits it in a square. Two results: a textured image, drawn here pixel by
// pixel, or flat gray triangles for when the menu cannot show images.

#include <cstdint>
#include <vector>

#include "mesh.h"

namespace model_preview {

struct Picture {
    std::vector<float> points;          // x, y of the three corners, inside 0..size, y downwards
    std::vector<std::uint32_t> colors;  // one per triangle, 0xAABBGGRR
};

// How the camera looks at the model.
struct View {
    float yaw_degrees = 0;
    float zoom = 1;   // 1 fits the whole model in the square
    float height = 0; // what is in the middle: -1 the feet, 0 the center, 1 the top of the head
};

Picture Project(const Mesh& mesh, float size, const View& view);

// A square image of `size` pixels over an opaque background (0xAABBGGRR).
Image Render(const Mesh& mesh, int size, const View& view, std::uint32_t background);

} // namespace model_preview
