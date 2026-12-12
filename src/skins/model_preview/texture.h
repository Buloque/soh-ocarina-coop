#pragma once

// Decodes a texture resource of Ship of Harkinian (type "OTEX") to RGBA, 8 bits per channel.

#include <memory>
#include <string>

#include "mesh.h"

namespace model_preview {

// Replacement textures are loaded "raw": bigger than the original, with these factors.
struct TextureInfo {
    bool raw = false;
    float horizontal_byte_scale = 1;
    float vertical_pixel_scale = 1;
};

struct Decoded {
    std::shared_ptr<const Image> image; // empty when the data is not a texture this code knows
    TextureInfo info;
};

bool NeedsPalette(const std::string& resource);

// `palette` is the resource of the palette (16-bit colors); `palette_index` picks the group of 16 of a 4-bit texture.
Decoded Decode(const std::string& resource, const std::string& palette, int palette_index);

} // namespace model_preview
