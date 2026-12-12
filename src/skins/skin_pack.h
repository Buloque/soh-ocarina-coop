#pragma once

// Skin packs: <game>/mods/Skins/<name>.zip holding *-(adult|child)-(model|voice)*.o2r files; other zips are ignored.
// Each pack is merged into one private archive, <game>/.ocarinacoop/skins/<resource>.skinpack.o2r, with every entry
// under "<resource>/". It stays outside mods/ because the game mounts every .o2r there, which would replace everyone's
// voice.

#include <filesystem>
#include <string>
#include <vector>

namespace coop {

struct SkinPack {
    std::string name;        // zip name (UTF-8), shown in the menu
    std::string resource;    // [A-Za-z0-9_-] name plus a content hash; prefix of every entry
    std::string archivePath; // the generated archive
    bool hasAdult = false;
    bool hasChild = false;
    bool hasVoice = false;
};

inline constexpr const char* kSkinPackSuffix = ".skinpack.o2r";

inline std::filesystem::path SkinPackCacheDir(const std::filesystem::path& gameDir) {
    return gameDir / ".ocarinacoop" / "skins";
}

// Skins received from other players. Emptied when the game starts and closes.
inline std::filesystem::path SkinReceivedDir(const std::filesystem::path& gameDir) {
    return gameDir / ".ocarinacoop" / "received";
}

// A player installing a pack gets the original .zip: "<resource>" + this, found through "<resource>.src".
inline constexpr const char* kSkinZipSuffix = ".skinpack.zip";

// `problems` receives one Portuguese line per pack that could not be used.
std::vector<SkinPack> BuildSkinPacks(const std::filesystem::path& gameDir, std::vector<std::string>& problems);

// For a pack archive received from another player: the game mounts it, so it is only accepted when every entry stays
// under "<resource>/" (taken from fileName) and passes the same limits as a local pack. The archive written to outPath is
// rebuilt from the checked entries.
bool SaveReceivedSkinPack(const std::string& zipData, const std::string& fileName, const std::filesystem::path& outPath);

// True when a *-(adult|child)-(model|voice)* .o2r is still under mods/, where the game mounts it for everyone.
bool HasLoosePackFiles(const std::filesystem::path& gameDir);

} // namespace coop
