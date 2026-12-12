#include "mesh.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string_view>

#include "miniz.h"
#include "texture.h"

namespace model_preview {
namespace {

constexpr size_t kMaximumEntry = 8 * 1024 * 1024; // a single file inside the zip
constexpr size_t kMaximumTriangles = 30000;
constexpr size_t kMaximumCommands = 400000; // stops lists that call each other forever
constexpr int kMaximumDepth = 12;
constexpr size_t kSheathLimb = 19;

// ---- Zip ----

class Archive {
  public:
    explicit Archive(const std::filesystem::path& path) {
        std::error_code error;
        const auto size = std::filesystem::file_size(path, error);
        if (!error && _wfopen_s(&file_, path.c_str(), L"rb") == 0 && file_) {
            open_ = mz_zip_reader_init_cfile(&zip_, file_, size, 0) != 0;
        }
    }
    ~Archive() {
        if (open_) {
            mz_zip_reader_end(&zip_);
        }
        if (file_) {
            std::fclose(file_);
        }
    }
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    bool open() const {
        return open_;
    }

    bool Read(const std::string& name, std::string& data) {
        if (!open_) {
            return false;
        }
        const int index = mz_zip_reader_locate_file(&zip_, name.c_str(), nullptr, 0);
        mz_zip_archive_file_stat stat;
        if (index < 0 || !mz_zip_reader_file_stat(&zip_, index, &stat) || stat.m_uncomp_size > kMaximumEntry) {
            return false;
        }
        data.resize(static_cast<size_t>(stat.m_uncomp_size));
        return data.empty() || mz_zip_reader_extract_to_mem(&zip_, index, data.data(), data.size(), 0);
    }

    // The first entry ending with `suffix`.
    std::string Find(const std::string& suffix) {
        char name[512];
        const unsigned count = open_ ? mz_zip_reader_get_num_files(&zip_) : 0;
        for (unsigned i = 0; i < count; ++i) {
            if (mz_zip_reader_get_filename(&zip_, i, name, sizeof(name)) && std::string_view(name).ends_with(suffix)) {
                return name;
            }
        }
        return {};
    }

  private:
    mz_zip_archive zip_{};
    FILE* file_ = nullptr;
    bool open_ = false;
};

// ---- XML, only as much as the exporter writes ----

struct Tag {
    std::string_view name;
    std::string_view attributes;

    std::string_view Text(const char* key) const {
        const std::string pattern = std::string(key) + "=\"";
        size_t at = attributes.find(pattern);
        while (at != std::string_view::npos && at != 0 && attributes[at - 1] != ' ' && attributes[at - 1] != '\t') {
            at = attributes.find(pattern, at + 1);
        }
        if (at == std::string_view::npos) {
            return {};
        }
        at += pattern.size();
        const size_t end = attributes.find('"', at);
        return end == std::string_view::npos ? std::string_view{} : attributes.substr(at, end - at);
    }

    long Number(const char* key) const {
        return std::strtol(std::string(Text(key)).c_str(), nullptr, 10);
    }
};

// Opening tags in order. `at` starts at 0.
bool NextTag(std::string_view xml, size_t& at, Tag& tag) {
    while ((at = xml.find('<', at)) != std::string_view::npos) {
        const size_t end = xml.find('>', at);
        if (end == std::string_view::npos) {
            return false;
        }
        std::string_view body = xml.substr(at + 1, end - at - 1);
        // A Matrix path is written as ">0x0d000000", with the '>' inside the quotes.
        size_t close = end;
        size_t quotes = 0;
        for (char c : body) {
            quotes += c == '"' ? 1 : 0;
        }
        if (quotes % 2 != 0) {
            const size_t quote = xml.find('"', end);
            close = quote == std::string_view::npos ? std::string_view::npos : xml.find('>', quote);
            if (close == std::string_view::npos) {
                return false;
            }
            body = xml.substr(at + 1, close - at - 1);
        }
        at = close + 1;
        if (body.empty() || body.front() == '/' || body.front() == '!' || body.front() == '?') {
            continue;
        }
        const size_t space = body.find_first_of(" \t\r\n/");
        tag.name = body.substr(0, space);
        tag.attributes = space == std::string_view::npos ? std::string_view{} : body.substr(space);
        return true;
    }
    return false;
}

// ---- Matrices ----

struct Matrix {
    float m[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };

    Point Apply(const Point& p) const {
        return { m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3],
                 m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3],
                 m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3] };
    }
};

Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix r;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 4; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + (j == 3 ? a.m[i][3] : 0);
        }
    }
    return r;
}

// Translation, then rotation Z, Y, X, as the game does for skeletons. Angles are 0x10000 per turn.
Matrix Joint(float tx, float ty, float tz, short rx, short ry, short rz) {
    const float unit = 3.14159265358979f / 32768.0f;
    const float sx = std::sin(rx * unit), cx = std::cos(rx * unit);
    const float sy = std::sin(ry * unit), cy = std::cos(ry * unit);
    const float sz = std::sin(rz * unit), cz = std::cos(rz * unit);
    Matrix r;
    r.m[0][0] = cz * cy;
    r.m[0][1] = cz * sy * sx - sz * cx;
    r.m[0][2] = cz * sy * cx + sz * sx;
    r.m[1][0] = sz * cy;
    r.m[1][1] = sz * sy * sx + cz * cx;
    r.m[1][2] = sz * sy * cx - cz * sx;
    r.m[2][0] = -sy;
    r.m[2][1] = cy * sx;
    r.m[2][2] = cy * cx;
    r.m[0][3] = tx;
    r.m[1][3] = ty;
    r.m[2][3] = tz;
    return r;
}

// ---- Model ----

struct Limb {
    float x = 0, y = 0, z = 0;
    int child = 255, sibling = 255;
    std::string list;
    int matrix = -1; // place in the matrix table of the display lists
};

// What the display lists have set up so far. It carries over from one list to the next, as in the game.
struct Tile {
    int format_bits = 16;
    int palette = 0;
    Wrap s, t;
    int mask_s = 0, mask_t = 0, shift_s = 0, shift_t = 0;
    float left = 0, top = 0, right = 0, bottom = 0; // texels
};

struct State {
    std::string image;   // last texture named
    std::string texture; // the one loaded as texture
    std::string palette; // the one loaded as palette
    Tile tile;
    float scale_s = 1, scale_t = 1;
    bool texture_on = true;
    bool uses_texture = true, uses_primitive = false, uses_environment = false;
    float primitive[3] = { 1, 1, 1 };
    // The game paints the tunic through the environment color; Kokiri green until a list says otherwise.
    float environment[3] = { 30 / 255.0f, 105 / 255.0f, 27 / 255.0f };
    bool lit = true, cull_back = true, cutout = false;
    bool changed = true; // a new material is needed before the next triangle
};

struct Source {
    Point position;
    float s = 0, t = 0;
    std::uint8_t color[3] = {};
};

struct Loaded {
    Source source;
    Point normal;
};

int SizeBits(std::string_view size) {
    return size.starts_with("G_IM_SIZ_4b")    ? 4
           : size.starts_with("G_IM_SIZ_8b")  ? 8
           : size.starts_with("G_IM_SIZ_32b") ? 32
                                              : 16;
}

float Shift(int shift) {
    return shift > 10 ? static_cast<float>(1 << (16 - (shift > 15 ? 15 : shift))) : 1.0f / static_cast<float>(1 << shift);
}

class Builder {
  public:
    Builder(Archive& zip, Archive& game, std::string root, bool adult, Mesh& mesh)
        : zip_(zip), game_(game), root_(std::move(root)), adult_(adult), mesh_(mesh) {
    }

    // References are written with or without the model's own folder in front.
    bool Read(const std::string& path, std::string& data) {
        return zip_.Read(path, data) || zip_.Read(root_ + path, data);
    }

    void Run(const std::string& path, Matrix& current, const std::vector<Matrix>& table, int depth) {
        std::string xml;
        if (depth > kMaximumDepth) {
            return;
        }
        if (!Read(path, xml)) {
            ++mesh_.missing;
            return;
        }
        size_t at = 0;
        Tag tag;
        while (NextTag(xml, at, tag)) {
            if (++commands_ > kMaximumCommands || mesh_.triangles.size() >= kMaximumTriangles) {
                return;
            }
            if (Material_(tag)) {
                continue;
            }
            if (tag.name == "LoadVertices") {
                Load(std::string(tag.Text("Path")), tag.Number("VertexBufferIndex"), tag.Number("VertexOffset"),
                     tag.Number("Count"), current);
            } else if (tag.name == "Triangle1") {
                Add(tag.Number("V00"), tag.Number("V01"), tag.Number("V02"));
            } else if (tag.name == "Triangles2") {
                Add(tag.Number("V00"), tag.Number("V01"), tag.Number("V02"));
                Add(tag.Number("V10"), tag.Number("V11"), tag.Number("V12"));
            } else if (tag.name == "Matrix") {
                // ">0x0d000040" is the second matrix of the skeleton (64 bytes each).
                const std::string_view target = tag.Text("Path");
                const size_t hex = target.find("0x");
                if (hex == std::string_view::npos) {
                    continue;
                }
                const unsigned long address = std::strtoul(std::string(target.substr(hex)).c_str(), nullptr, 16);
                const size_t index = (address & 0xFFFFFF) / 0x40;
                if ((address >> 24) == 0x0D && index < table.size()) {
                    current = table[index];
                }
            } else if (tag.name == "CallDisplayList" || tag.name == "Branch" || tag.name == "JumpToDisplayList") {
                const std::string next(tag.Text("Path"));
                if (!next.empty() && next.front() != '>') { // '>' is a segment the game fills while playing
                    Run(next, current, table, depth + 1);
                }
            } else if (tag.name == "EndDisplayList") {
                return;
            }
        }
    }

  private:
    // Commands that change how the next triangles look.
    bool Material_(const Tag& tag) {
        Tile& tile = state_.tile;
        if (tag.name == "SetTextureImage") {
            state_.image = tag.Text("Path");
        } else if (tag.name == "LoadBlock" || tag.name == "LoadTile") {
            state_.texture = state_.image;
        } else if (tag.name == "LoadTLUTCmd") {
            state_.palette = state_.image;
        } else if (tag.name == "SetTile") {
            if (tag.Number("Tile") != 0) {
                return true;
            }
            tile.format_bits = SizeBits(tag.Text("Size"));
            tile.palette = static_cast<int>(tag.Number("Palette"));
            tile.s.clamp = tag.Text("Cms0") == "G_TX_CLAMP" || tag.Text("Cms1") == "G_TX_CLAMP";
            tile.s.mirror = tag.Text("Cms0") == "G_TX_MIRROR" || tag.Text("Cms1") == "G_TX_MIRROR";
            tile.t.clamp = tag.Text("Cmt0") == "G_TX_CLAMP" || tag.Text("Cmt1") == "G_TX_CLAMP";
            tile.t.mirror = tag.Text("Cmt0") == "G_TX_MIRROR" || tag.Text("Cmt1") == "G_TX_MIRROR";
            tile.mask_s = static_cast<int>(tag.Number("MaskS"));
            tile.mask_t = static_cast<int>(tag.Number("MaskT"));
            tile.shift_s = static_cast<int>(tag.Number("ShiftS"));
            tile.shift_t = static_cast<int>(tag.Number("ShiftT"));
        } else if (tag.name == "SetTileSize") {
            if (tag.Number("T") != 0) {
                return true;
            }
            tile.left = tag.Number("Uls") / 4.0f;
            tile.top = tag.Number("Ult") / 4.0f;
            tile.right = tag.Number("Lrs") / 4.0f;
            tile.bottom = tag.Number("Lrt") / 4.0f;
        } else if (tag.name == "Texture") {
            state_.texture_on = tag.Number("On") != 0;
            state_.scale_s = tag.Number("S") / 65536.0f;
            state_.scale_t = tag.Number("T") / 65536.0f;
        } else if (tag.name == "SetCombineLERP") {
            state_.uses_texture = state_.uses_primitive = state_.uses_environment = false;
            for (const char* key : { "A0", "B0", "C0", "D0", "A1", "B1", "C1", "D1" }) {
                const std::string_view input = tag.Text(key);
                state_.uses_texture = state_.uses_texture || input.starts_with("G_CCMUX_TEXEL");
                state_.uses_primitive = state_.uses_primitive || input == "G_CCMUX_PRIMITIVE";
                state_.uses_environment = state_.uses_environment || input == "G_CCMUX_ENVIRONMENT";
            }
        } else if (tag.name == "SetPrimColor" || tag.name == "SetEnvColor") {
            float* color = tag.name == "SetPrimColor" ? state_.primitive : state_.environment;
            color[0] = tag.Number("R") / 255.0f;
            color[1] = tag.Number("G") / 255.0f;
            color[2] = tag.Number("B") / 255.0f;
        } else if (tag.name == "SetGeometryMode" || tag.name == "ClearGeometryMode") {
            const bool on = tag.name == "SetGeometryMode";
            if (tag.Number("G_LIGHTING") == 1) {
                state_.lit = on;
            }
            if (tag.Number("G_CULL_BACK") == 1) {
                state_.cull_back = on;
            }
        } else if (tag.name == "SetRenderMode" || tag.name == "SetOtherMode") {
            if (tag.attributes.find("_SURF") != std::string_view::npos ||
                tag.attributes.find("TEX_EDGE") != std::string_view::npos) {
                state_.cutout = tag.attributes.find("TEX_EDGE") != std::string_view::npos ||
                                tag.attributes.find("XLU") != std::string_view::npos;
            }
        } else {
            return false;
        }
        state_.changed = true;
        return true;
    }

    // The file a texture reference means: the model's own copy first, then the game's.
    bool ReadTexture(std::string path, std::string& data) {
        if (path.starts_with("__OTR__")) {
            path.erase(0, 7);
        }
        if (!path.empty() && path.front() == '>') {
            // Segments the game fills while playing: 8 is the eyes and 9 the mouth.
            const std::string object = adult_ ? "objects/object_link_boy/gLinkAdult" : "objects/object_link_child/gLinkChild";
            if (path.starts_with(">0x08")) {
                path = object + "EyesOpenTex";
            } else if (path.starts_with(">0x09")) {
                path = object + "Mouth1Tex";
            } else {
                return false;
            }
        }
        if (path.empty()) {
            return false;
        }
        if (Read(path, data)) {
            return true;
        }
        const size_t objects = path.find("objects/");
        if (objects == std::string::npos) {
            return false;
        }
        const std::string inside = path.substr(objects);
        return zip_.Read(root_ + inside, data) || zip_.Read(inside, data) || game_.Read(inside, data);
    }

    std::shared_ptr<const Image> Texture(const std::string& path, const std::string& palette_path, int palette_index,
                                         TextureInfo& info) {
        const std::string key = path + "|" + palette_path + "|" + std::to_string(palette_index);
        auto found = textures_.find(key);
        if (found == textures_.end()) {
            std::string data, palette;
            Decoded decoded;
            if (ReadTexture(path, data)) {
                if (NeedsPalette(data)) {
                    ReadTexture(palette_path, palette);
                }
                decoded = Decode(data, palette, palette_index);
            }
            if (!decoded.image && !path.empty()) {
                ++mesh_.missing_textures;
            }
            found = textures_.emplace(key, std::move(decoded)).first;
        }
        info = found->second.info;
        return found->second.image;
    }

    std::uint32_t CurrentMaterial() {
        if (!state_.changed) {
            return static_cast<std::uint32_t>(mesh_.materials.size() - 1);
        }
        const Tile& tile = state_.tile;
        Material material;
        material.lit = state_.lit;
        material.two_sided = !state_.cull_back;
        material.cutout = state_.cutout;
        for (int i = 0; i < 3; ++i) {
            material.color[i] = (state_.uses_primitive ? state_.primitive[i] : 1.0f) *
                                (state_.uses_environment ? state_.environment[i] : 1.0f);
        }
        if (state_.texture_on && state_.uses_texture) {
            TextureInfo info;
            material.texture = Texture(state_.texture, state_.palette, tile.palette, info);
            if (material.texture) {
                material.s = tile.s;
                material.t = tile.t;
                material.s.size = tile.right > tile.left ? tile.right - tile.left + 1 : material.texture->width;
                material.t.size = tile.bottom > tile.top ? tile.bottom - tile.top + 1 : material.texture->height;
                material.s.period = tile.mask_s > 0 && tile.mask_s < 16 ? static_cast<float>(1 << tile.mask_s) : 0;
                material.t.period = tile.mask_t > 0 && tile.mask_t < 16 ? static_cast<float>(1 << tile.mask_t) : 0;
                // A replacement texture is bigger than the one the list describes.
                if (info.raw) {
                    material.scale_s = info.horizontal_byte_scale * tile.format_bits / 32.0f;
                    material.scale_t = info.vertical_pixel_scale;
                }
            }
        }
        mesh_.materials.push_back(std::move(material));
        state_.changed = false;
        return static_cast<std::uint32_t>(mesh_.materials.size() - 1);
    }

    const std::vector<Source>* Vertices(const std::string& path) {
        auto found = vertices_.find(path);
        if (found != vertices_.end()) {
            return &found->second;
        }
        std::string xml;
        if (!Read(path, xml)) {
            ++mesh_.missing;
            return nullptr;
        }
        std::vector<Source>& points = vertices_[path];
        size_t at = 0;
        Tag tag;
        while (NextTag(xml, at, tag)) {
            if (tag.name == "Vtx") {
                Source vertex;
                vertex.position = { static_cast<float>(tag.Number("X")), static_cast<float>(tag.Number("Y")),
                                    static_cast<float>(tag.Number("Z")) };
                vertex.s = tag.Number("S") / 32.0f;
                vertex.t = tag.Number("T") / 32.0f;
                vertex.color[0] = static_cast<std::uint8_t>(tag.Number("R"));
                vertex.color[1] = static_cast<std::uint8_t>(tag.Number("G"));
                vertex.color[2] = static_cast<std::uint8_t>(tag.Number("B"));
                points.push_back(vertex);
            }
        }
        return &points;
    }

    void Load(const std::string& path, long slot, long first, long count, const Matrix& current) {
        const std::vector<Source>* points = Vertices(path);
        if (!points) {
            return;
        }
        for (long i = 0; i < count; ++i) {
            const long from = first + i, to = slot + i;
            if (from >= 0 && from < static_cast<long>(points->size()) && to >= 0 && to < 64) {
                const Source& vertex = (*points)[from];
                Loaded& loaded = buffer_[to];
                loaded.source = vertex;
                loaded.source.position = current.Apply(vertex.position);
                // The color bytes are also the normal, as signed numbers; it turns with the limb.
                const float x = static_cast<std::int8_t>(vertex.color[0]), y = static_cast<std::int8_t>(vertex.color[1]),
                            z = static_cast<std::int8_t>(vertex.color[2]);
                loaded.normal = { current.m[0][0] * x + current.m[0][1] * y + current.m[0][2] * z,
                                  current.m[1][0] * x + current.m[1][1] * y + current.m[1][2] * z,
                                  current.m[2][0] * x + current.m[2][1] * y + current.m[2][2] * z };
            }
        }
    }

    void Add(long a, long b, long c) {
        if (a >= 0 && a < 64 && b >= 0 && b < 64 && c >= 0 && c < 64) {
            Triangle triangle;
            triangle.material = CurrentMaterial();
            const long slots[3] = { a, b, c };
            const Tile& tile = state_.tile;
            for (int i = 0; i < 3; ++i) {
                const Loaded& from = buffer_[slots[i]];
                Corner& to = triangle.corner[i];
                to.position = from.source.position;
                to.normal = from.normal;
                for (int channel = 0; channel < 3; ++channel) {
                    to.color[channel] = from.source.color[channel] / 255.0f;
                }
                to.s = from.source.s * state_.scale_s * Shift(tile.shift_s) - tile.left;
                to.t = from.source.t * state_.scale_t * Shift(tile.shift_t) - tile.top;
            }
            mesh_.triangles.push_back(triangle);
        }
    }

    Archive& zip_;
    Archive& game_;
    std::string root_;
    bool adult_;
    Mesh& mesh_;
    State state_;
    std::map<std::string, std::vector<Source>> vertices_;
    std::map<std::string, Decoded> textures_;
    Loaded buffer_[64];
    size_t commands_ = 0;
};

} // namespace

bool LoadStandingPose(const std::filesystem::path& game_directory, Pose& pose) {
    for (const wchar_t* file : { L"oot.o2r", L"oot-mq.o2r" }) {
        Archive zip(game_directory / file);
        std::string animation, data;
        if (!zip.Read("objects/gameplay_keep/gPlayerAnim_link_normal_wait", animation)) {
            continue;
        }
        // The animation only names the file with the frames: "__OTR__misc/link_animetion/...".
        const size_t at = animation.find("misc/");
        if (at == std::string::npos || !zip.Read(animation.substr(at), data) ||
            data.size() < 68 + sizeof(Pose::value_type) * pose.size()) {
            continue;
        }
        std::memcpy(pose.data(), data.data() + 68, sizeof(short) * pose.size()); // 64 of header and the count
        return true;
    }
    return false;
}

Mesh LoadMesh(const std::filesystem::path& model, bool adult, const Pose& pose,
              const std::filesystem::path& game_directory) {
    Mesh mesh;
    Archive zip(model);
    std::error_code error;
    const bool master_quest = !std::filesystem::exists(game_directory / L"oot.o2r", error);
    Archive game(game_directory.empty() ? std::filesystem::path() : game_directory / (master_quest ? L"oot-mq.o2r" : L"oot.o2r"));
    if (!zip.open()) {
        mesh.error = "O arquivo nao pode ser aberto.";
        return mesh;
    }
    const std::string name = adult ? "objects/object_link_boy/gLinkAdultSkel" : "objects/object_link_child/gLinkChildSkel";
    const std::string entry = zip.Find(name);
    std::string skeleton;
    if (entry.empty() || !zip.Read(entry, skeleton) || skeleton.empty() || skeleton.front() != '<') {
        mesh.error = adult ? "Este modelo nao tem o Link adulto." : "Este modelo nao tem o Link crianca.";
        return mesh;
    }
    Builder builder(zip, game, entry.substr(0, entry.size() - name.size()), adult, mesh);

    std::vector<Limb> limbs;
    size_t at = 0;
    Tag tag;
    while (NextTag(skeleton, at, tag) && limbs.size() < 21) {
        if (tag.name != "SkeletonLimb") {
            continue;
        }
        std::string xml;
        size_t inside = 0;
        Tag data;
        Limb limb;
        if (builder.Read(std::string(tag.Text("Path")), xml) && NextTag(xml, inside, data)) {
            limb.x = static_cast<float>(data.Number("LegTransX"));
            limb.y = static_cast<float>(data.Number("LegTransY"));
            limb.z = static_cast<float>(data.Number("LegTransZ"));
            limb.child = static_cast<int>(data.Number("ChildIndex"));
            limb.sibling = static_cast<int>(data.Number("SiblingIndex"));
            limb.list = data.Text("DisplayList1");
            if (limb.list == "gEmptyDL") {
                limb.list.clear();
            }
        } else {
            ++mesh.missing;
        }
        limbs.push_back(std::move(limb));
    }
    if (limbs.empty()) {
        mesh.error = "O esqueleto deste modelo esta vazio.";
        return mesh;
    }

    // Depth first, child before sibling: the order in which the game numbers the matrices.
    std::vector<Matrix> table;
    std::vector<Matrix> world(limbs.size());
    std::vector<bool> visited(limbs.size(), false);
    auto walk = [&](auto&& self, int index, const Matrix& parent) -> void {
        if (index < 0 || index >= static_cast<int>(limbs.size()) || visited[index]) {
            return;
        }
        visited[index] = true;
        Limb& limb = limbs[index];
        const short* turn = pose.data() + 3 + 3 * index;
        // The root takes its position from the animation.
        const Matrix local = index == 0 ? Joint(pose[0], pose[1], pose[2], turn[0], turn[1], turn[2])
                                        : Joint(limb.x, limb.y, limb.z, turn[0], turn[1], turn[2]);
        world[index] = Multiply(parent, local);
        if (!limb.list.empty()) {
            limb.matrix = static_cast<int>(table.size());
            table.push_back(world[index]);
        }
        self(self, limb.child, world[index]);
        self(self, limb.sibling, parent);
    };
    walk(walk, 0, Matrix{});

    // In the order the game draws them, because the material carries over from one limb to the next.
    std::vector<size_t> order(table.size());
    for (size_t i = 0; i < limbs.size(); ++i) {
        if (limbs[i].matrix >= 0) {
            order[limbs[i].matrix] = i;
        }
    }
    for (const size_t i : order) {
        {
            Matrix current = world[i];
            const size_t before = mesh.triangles.size();
            builder.Run(limbs[i].list, current, table, 0);
            // The game replaces the list of the sword and sheath limb while playing, and some models leave a plain
            // box there as a placeholder.
            if (i == kSheathLimb && mesh.triangles.size() - before <= 12) {
                mesh.triangles.resize(before);
            }
        }
    }
    if (mesh.triangles.empty()) {
        mesh.error = "Nao achei triangulos neste modelo.";
    }
    return mesh;
}

} // namespace model_preview
