#include "skins/skin_manager.h"
#include "core/logger.h"
#include "skins/skin_pack.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>

namespace coop {
namespace {

std::mutex g_skinMapMutex;
std::unordered_map<void*, std::string> g_playerSkinMap;

std::string ToLower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

void AssignSkinPalette(SkinInfo& info) {
    const std::string low = ToLower(info.id);
    if (low.empty()) {
        info.primaryColor = 0xFF2FA83Eu;   // Kokiri green
        info.secondaryColor = 0xFF346A9Eu; // Leather brown
        info.accentColor = 0xFF55D4FFu;    // Gold trim
    } else if (low.find("zelda") != std::string::npos) {
        info.primaryColor = 0xFFE6C8F4u;   // Royal pink/white
        info.secondaryColor = 0xFFA84AB8u; // Royal purple
        info.accentColor = 0xFF4AD4FFu;    // Gold crown
    } else if (low.find("fiercedeity") != std::string::npos) {
        info.primaryColor = 0xFFE8ECEFu;   // Silver/white
        info.secondaryColor = 0xFF9E5A38u; // Teal-blue armor
        info.accentColor = 0xFF4242E8u;    // Red/blue markings
    } else if (low.find("mario") != std::string::npos) {
        info.primaryColor = 0xFF2C2CE0u;   // Red
        info.secondaryColor = 0xFFC85020u; // Blue overalls
        info.accentColor = 0xFF40D8FFu;    // Gold buttons
    } else if (low.find("waluigi") != std::string::npos) {
        info.primaryColor = 0xFFB83088u;   // Purple
        info.secondaryColor = 0xFF382838u; // Dark overalls
        info.accentColor = 0xFF40D8FFu;    // Gold
    } else if (low.find("masterchief") != std::string::npos) {
        info.primaryColor = 0xFF3A6E44u;   // Spartan green
        info.secondaryColor = 0xFF303838u; // Undersuit
        info.accentColor = 0xFF30B8F0u;    // Gold visor
    } else if (low.find("malon") != std::string::npos) {
        info.primaryColor = 0xFFE8E8F4u;   // White blouse
        info.secondaryColor = 0xFF9048B8u; // Skirt
        info.accentColor = 0xFF3064D0u;    // Red hair
    } else if (low.find("saria") != std::string::npos) {
        info.primaryColor = 0xFF48C048u;   // Forest green
        info.secondaryColor = 0xFF387A38u;
        info.accentColor = 0xFF50E070u;
    } else {
        // Deterministic pleasant palette from skin ID hash
        std::uint32_t h = 2166136261u;
        for (unsigned char c : info.id) {
            h = (h ^ c) * 16777619u;
        }
        const std::uint8_t r1 = 80 + (h & 0x7Fu);
        const std::uint8_t g1 = 80 + ((h >> 8) & 0x7Fu);
        const std::uint8_t b1 = 80 + ((h >> 16) & 0x7Fu);
        info.primaryColor = 0xFF000000u | (static_cast<std::uint32_t>(b1) << 16) |
                            (static_cast<std::uint32_t>(g1) << 8) | r1;
        info.secondaryColor = 0xFF404858u;
        info.accentColor = 0xFF60D8FFu;
    }
}

} // namespace

SkinManager& SkinManager::Instance() {
    static SkinManager sInstance;
    return sInstance;
}

void SkinManager::Init(const std::wstring& gameDir) {
    m_gameDir = gameDir;
    Rescan();
}

bool SkinManager::IsSkinArchive(const std::string& pathUtf8, bool* outHasAdult, bool* outHasChild) {
    std::ifstream f(std::filesystem::path(pathUtf8), std::ios::binary | std::ios::ate);
    if (!f.is_open()) return false;
    const std::streamoff fileSize = f.tellg();
    if (fileSize < 22) return false;

    const std::size_t tailSize = static_cast<std::size_t>(std::min<std::streamoff>(fileSize, 65557));
    std::vector<std::uint8_t> tail(tailSize);
    f.seekg(fileSize - static_cast<std::streamoff>(tailSize));
    f.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(tailSize));

    // Locate End of Central Directory (0x06054B50)
    std::size_t eocd = std::string::npos;
    for (std::size_t i = tailSize - 22; ; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            eocd = i;
            break;
        }
        if (i == 0) break;
    }
    if (eocd == std::string::npos) return false;

    std::uint32_t cdSize = 0;
    std::uint32_t cdOffset = 0;
    std::memcpy(&cdSize, &tail[eocd + 12], 4);
    std::memcpy(&cdOffset, &tail[eocd + 16], 4);
    if (cdOffset + cdSize > static_cast<std::uint64_t>(fileSize)) return false;

    std::vector<std::uint8_t> cd(cdSize);
    f.seekg(cdOffset);
    f.read(reinterpret_cast<char*>(cd.data()), cdSize);

    bool isSkin = false;
    bool hasAdult = false;
    bool hasChild = false;
    std::size_t pos = 0;
    while (pos + 46 <= cdSize) {
        if (cd[pos] != 0x50 || cd[pos + 1] != 0x4B || cd[pos + 2] != 0x01 || cd[pos + 3] != 0x02) break;
        std::uint16_t nameLen = 0, extraLen = 0, commentLen = 0;
        std::memcpy(&nameLen, &cd[pos + 28], 2);
        std::memcpy(&extraLen, &cd[pos + 30], 2);
        std::memcpy(&commentLen, &cd[pos + 32], 2);
        if (pos + 46 + nameLen > cdSize) break;

        std::string entry(reinterpret_cast<const char*>(&cd[pos + 46]), nameLen);
        std::string low = ToLower(entry);
        if (low.find("object_link_boy") != std::string::npos || low.find("glinkadult") != std::string::npos) {
            isSkin = true;
            hasAdult = true;
        }
        if (low.find("object_link_child") != std::string::npos || low.find("glinkchild") != std::string::npos) {
            isSkin = true;
            hasChild = true;
        }
        if (low.find("object_custom_equip") != std::string::npos || low.find("skins/") != std::string::npos) {
            isSkin = true;
        }
        pos += 46 + nameLen + extraLen + commentLen;
    }

    if (outHasAdult) *outHasAdult = hasAdult;
    if (outHasChild) *outHasChild = hasChild;
    return isSkin;
}

void SkinManager::Rescan() {
    const std::string prevId = m_skins.empty() ? "" : SelectedSkin().id;
    m_skins.clear();

    SkinInfo vanilla{};
    vanilla.id = "";
    vanilla.displayName = "Link (Padrao)";
    vanilla.isBuiltIn = true;
    AssignSkinPalette(vanilla);
    m_skins.push_back(std::move(vanilla));
    m_warnings.clear();

    if (!m_gameDir.empty()) {
        const std::filesystem::path base(m_gameDir);
        const std::filesystem::path dirs[2] = { base / L"mods" / L"skins", base / L"mods" };
        for (const auto& dir : dirs) {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec)) continue;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                auto ext = ToLower(entry.path().extension().string());
                if (ext != ".o2r") continue;
                if (ToLower(entry.path().filename().string()).find(kSkinPackSuffix) != std::string::npos) continue;

                const std::string pathUtf8 = entry.path().string();
                bool hasAdult = false, hasChild = false;
                if (!IsSkinArchive(pathUtf8, &hasAdult, &hasChild)) continue;

                const std::string stem = entry.path().stem().string();
                bool duplicate = std::any_of(m_skins.begin(), m_skins.end(),
                                             [&](const SkinInfo& s) { return s.id == stem; });
                if (duplicate) continue;

                SkinInfo info{};
                info.id = stem;
                info.displayName = stem;
                info.o2rPath = pathUtf8;
                info.hasAdult = hasAdult;
                info.hasChild = hasChild;
                AssignSkinPalette(info);
                m_skins.push_back(std::move(info));
            }
        }
    }

    if (!m_gameDir.empty()) {
        for (const SkinPack& pack : BuildSkinPacks(std::filesystem::path(m_gameDir), m_warnings)) {
            SkinInfo info{};
            info.id = "pack:" + pack.name;
            info.displayName = pack.name;
            info.resource = pack.resource;
            info.o2rPath = pack.archivePath;
            info.hasAdult = pack.hasAdult;
            info.hasChild = pack.hasChild;
            info.hasVoice = pack.hasVoice;
            AssignSkinPalette(info);
            m_skins.push_back(std::move(info));
        }
        if (HasLoosePackFiles(std::filesystem::path(m_gameDir))) {
            m_warnings.push_back("Há arquivos *-adult/child-model/voice soltos em mods: coloque-os em um .zip em "
                                 "mods\\Skins (soltos eles mudam a voz de todos).");
        }
    }

    std::sort(m_skins.begin() + 1, m_skins.end(),
              [](const SkinInfo& a, const SkinInfo& b) { return ToLower(a.displayName) < ToLower(b.displayName); });

    RebuildComboItems();
    if (!SelectById(prevId)) {
        m_selectedIndex = 0;
    }
    Logger::Info("SkinManager scanned " + std::to_string(m_skins.size() - 1) + " custom .o2r skins.");
}

void SkinManager::RebuildComboItems() {
    m_comboBuffer.clear();
    for (const auto& s : m_skins) {
        m_comboBuffer.insert(m_comboBuffer.end(), s.displayName.begin(), s.displayName.end());
        m_comboBuffer.push_back('\0');
    }
    m_comboBuffer.push_back('\0');
}

const std::vector<SkinInfo>& SkinManager::Skins() const { return m_skins; }
int SkinManager::SelectedIndex() const { return m_selectedIndex; }

void SkinManager::SelectByIndex(int index) {
    if (index >= 0 && index < static_cast<int>(m_skins.size())) {
        m_selectedIndex = index;
    }
}

bool SkinManager::SelectById(const std::string& id) {
    for (int i = 0; i < static_cast<int>(m_skins.size()); ++i) {
        if (m_skins[i].id == id) {
            m_selectedIndex = i;
            return true;
        }
    }
    return false;
}

const SkinInfo& SkinManager::SelectedSkin() const {
    return m_skins[static_cast<std::size_t>(m_selectedIndex)];
}

const char* SkinManager::ComboItems() const {
    return m_comboBuffer.empty() ? "\0" : m_comboBuffer.data();
}

void SkinManager::SetPlayerSkin(void* playerPtr, const std::string& skinId) {
    std::lock_guard<std::mutex> lock(g_skinMapMutex);
    g_playerSkinMap[playerPtr] = skinId;
}

std::string SkinManager::GetPlayerSkin(void* playerPtr) const {
    std::lock_guard<std::mutex> lock(g_skinMapMutex);
    auto it = g_playerSkinMap.find(playerPtr);
    return it != g_playerSkinMap.end() ? it->second : "";
}

void SkinManager::ClearPlayerSkins() {
    std::lock_guard<std::mutex> lock(g_skinMapMutex);
    g_playerSkinMap.clear();
}

} // namespace coop
