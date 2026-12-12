#include "texture.h"

#include <cstring>

namespace model_preview {
namespace {

// Resource: 64 bytes of header, then type, width, height, [flags, two scales], data size and data.
enum Type { kRgba32 = 1, kRgba16, kPalette4, kPalette8, kGray4, kGray8, kGrayAlpha4, kGrayAlpha8, kGrayAlpha16 };

struct Layout {
    std::uint32_t type = 0, width = 0, height = 0;
    const std::uint8_t* data = nullptr;
    size_t size = 0;
    TextureInfo info;
};

std::uint32_t U32(const std::string& bytes, size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, 4);
    return value;
}

bool Parse(const std::string& resource, Layout& layout) {
    if (resource.size() < 80 || resource.compare(4, 4, "XETO") != 0) {
        return false;
    }
    layout.type = U32(resource, 64);
    layout.width = U32(resource, 68);
    layout.height = U32(resource, 72);
    size_t at = 76;
    if (U32(resource, 8) >= 1) { // version 1 adds the scales
        if (resource.size() < 92) {
            return false;
        }
        layout.info.raw = (U32(resource, 76) & 1) != 0;
        std::memcpy(&layout.info.horizontal_byte_scale, resource.data() + 80, 4);
        std::memcpy(&layout.info.vertical_pixel_scale, resource.data() + 84, 4);
        at = 88;
    }
    layout.size = U32(resource, at);
    at += 4;
    if (layout.size > resource.size() - at || layout.width == 0 || layout.height == 0 || layout.width > 2048 ||
        layout.height > 2048) {
        return false;
    }
    layout.data = reinterpret_cast<const std::uint8_t*>(resource.data()) + at;
    // A raw texture keeps the type of the one it replaces, but its data has four bytes per pixel.
    if (layout.info.raw && layout.size == static_cast<size_t>(layout.width) * layout.height * 4) {
        layout.type = kRgba32;
    }
    return true;
}

int Bits(std::uint32_t type) {
    switch (type) {
        case kRgba32:
            return 32;
        case kRgba16:
        case kGrayAlpha16:
            return 16;
        case kPalette8:
        case kGray8:
        case kGrayAlpha8:
            return 8;
        case kPalette4:
        case kGray4:
        case kGrayAlpha4:
            return 4;
        default:
            return 0;
    }
}

// Big endian 5-5-5-1, as on the console.
void Rgba16(const std::uint8_t* from, std::uint8_t* to) {
    const unsigned value = (from[0] << 8) | from[1];
    to[0] = static_cast<std::uint8_t>(((value >> 11) & 31) * 255 / 31);
    to[1] = static_cast<std::uint8_t>(((value >> 6) & 31) * 255 / 31);
    to[2] = static_cast<std::uint8_t>(((value >> 1) & 31) * 255 / 31);
    to[3] = (value & 1) ? 255 : 0;
}

} // namespace

bool NeedsPalette(const std::string& resource) {
    Layout layout;
    return Parse(resource, layout) && (layout.type == kPalette4 || layout.type == kPalette8);
}

Decoded Decode(const std::string& resource, const std::string& palette, int palette_index) {
    Decoded decoded;
    Layout layout;
    if (!Parse(resource, layout)) {
        return decoded;
    }
    const int bits = Bits(layout.type);
    const size_t pixels = static_cast<size_t>(layout.width) * layout.height;
    if (bits == 0 || layout.size < pixels * bits / 8) {
        return decoded;
    }
    Layout colors;
    const bool paletted = layout.type == kPalette4 || layout.type == kPalette8;
    if (paletted && !Parse(palette, colors)) {
        return decoded;
    }

    auto image = std::make_shared<Image>();
    image->width = static_cast<int>(layout.width);
    image->height = static_cast<int>(layout.height);
    image->rgba.assign(pixels * 4, 0);
    for (size_t i = 0; i < pixels; ++i) {
        std::uint8_t* out = &image->rgba[i * 4];
        // The 4-bit formats keep the first pixel in the high half of the byte.
        const unsigned half = bits == 4 ? (i % 2 == 0 ? layout.data[i / 2] >> 4 : layout.data[i / 2] & 15) : 0;
        switch (layout.type) {
            case kRgba32:
                std::memcpy(out, layout.data + i * 4, 4);
                break;
            case kRgba16:
                Rgba16(layout.data + i * 2, out);
                break;
            case kPalette4:
            case kPalette8: {
                const size_t entry = layout.type == kPalette4
                                         ? static_cast<size_t>(palette_index & 15) * 16 + half
                                         : layout.data[i];
                if (entry * 2 + 1 < colors.size) {
                    Rgba16(colors.data + entry * 2, out);
                }
                break;
            }
            case kGray4:
            case kGray8: {
                const auto gray = static_cast<std::uint8_t>(layout.type == kGray4 ? half * 17 : layout.data[i]);
                out[0] = out[1] = out[2] = out[3] = gray;
                break;
            }
            case kGrayAlpha4:
                out[0] = out[1] = out[2] = static_cast<std::uint8_t>((half >> 1) * 255 / 7);
                out[3] = (half & 1) ? 255 : 0;
                break;
            case kGrayAlpha8:
                out[0] = out[1] = out[2] = static_cast<std::uint8_t>((layout.data[i] >> 4) * 17);
                out[3] = static_cast<std::uint8_t>((layout.data[i] & 15) * 17);
                break;
            default: // kGrayAlpha16
                out[0] = out[1] = out[2] = layout.data[i * 2];
                out[3] = layout.data[i * 2 + 1];
                break;
        }
    }
    decoded.image = std::move(image);
    decoded.info = layout.info;
    return decoded;
}

} // namespace model_preview
