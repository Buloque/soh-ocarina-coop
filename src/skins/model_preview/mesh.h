#pragma once

// Builds Link from a model .o2r: skeleton, limbs, display lists and vertices in the XML form that Fast64 exports, and
// the textures. The standing pose, and textures the model borrows from the game, come from the game's own oot.o2r, so
// no game data ships with the mod.
// No game and no menu here (tests/mesh_test.cpp draws it to a PNG).

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace model_preview {

struct Point {
    float x = 0, y = 0, z = 0;
};

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
};

// How one tile of texture repeats along one direction, in texels of the original texture.
struct Wrap {
    bool mirror = false, clamp = false;
    float period = 0; // 0: no repetition
    float size = 0;   // size of the tile, where clamping stops
};

struct Material {
    std::shared_ptr<const Image> texture; // may be empty
    Wrap s, t;
    float scale_s = 1, scale_t = 1; // from original texels to pixels of the image (larger replacement textures)
    float color[3] = { 1, 1, 1 };   // multiplies everything
    bool lit = true;                // the corners carry normals; otherwise they carry colors
    bool two_sided = false;
    bool cutout = false; // transparent texels are holes
};

struct Corner {
    Point position;
    Point normal;        // used when the material is lit
    float color[3] = {}; // used when it is not
    float s = 0, t = 0;  // original texels, inside the tile
};

// Counter-clockwise seen from the front. Y points up and the character faces +Z.
struct Triangle {
    std::array<Corner, 3> corner;
    std::uint32_t material = 0;
};

// s16 values of one frame of a Link animation: the root position, then one rotation (x, y, z) for each of 21 limbs.
using Pose = std::array<short, 66>;

struct Mesh {
    std::vector<Triangle> triangles;
    std::vector<Material> materials;
    unsigned missing = 0;          // display lists or vertex files the model refers to but does not have
    unsigned missing_textures = 0; // textures found neither in the model nor in the game
    std::string error;    // empty when there is something to draw; plain ASCII, shown to the player
};

// The first frame of Link standing still. False when the folder has no readable oot.o2r.
bool LoadStandingPose(const std::filesystem::path& game_directory, Pose& pose);

// `game_directory` may be empty: textures of the game are then missing.
Mesh LoadMesh(const std::filesystem::path& model, bool adult, const Pose& pose,
              const std::filesystem::path& game_directory);

} // namespace model_preview
