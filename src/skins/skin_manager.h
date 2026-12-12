#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace coop {

struct SkinInfo {
    std::string id;          // "" for vanilla Link, otherwise filename stem (e.g. "3DSLink")
    std::string displayName; // e.g. "Link (Padrao)" or "3DSLink"
    std::string o2rPath;     // full path to .o2r if custom
    bool isBuiltIn = false;
    bool hasAdult = true;
    bool hasChild = true;
    std::uint32_t primaryColor = 0xFF2FA83Eu;   // 0xAABBGGRR
    std::uint32_t secondaryColor = 0xFF2860C8u; // 0xAABBGGRR
    std::uint32_t accentColor = 0xFF55D4FFu;    // 0xAABBGGRR
    std::string resource;    // resource prefix when it differs from id (skin packs)
    bool hasVoice = false;
};

class SkinManager {
  public:
    static SkinManager& Instance();

    void Init(const std::wstring& gameDir);
    void Rescan();

    const std::vector<SkinInfo>& Skins() const;
    int SelectedIndex() const;
    void SelectByIndex(int index);
    bool SelectById(const std::string& id);
    const SkinInfo& SelectedSkin() const;

    // Combo string separated by '\0' and terminated by "\0\0" for SohMenuApi::combo.
    const char* ComboItems() const;

    // Lines (Portuguese) the skin page must show: unusable packs, pack files left in mods.
    const std::vector<std::string>& Warnings() const { return m_warnings; }

    // ABI-safe side-table mapping Player* -> skin id (never modifies struct Player).
    void SetPlayerSkin(void* playerPtr, const std::string& skinId);
    std::string GetPlayerSkin(void* playerPtr) const;
    void ClearPlayerSkins();

    // Checks if a specific .o2r file contains Link/character skin assets.
    static bool IsSkinArchive(const std::string& pathUtf8, bool* outHasAdult = nullptr, bool* outHasChild = nullptr);

  private:
    SkinManager() = default;
    void RebuildComboItems();

    std::wstring m_gameDir;
    std::vector<SkinInfo> m_skins;
    std::vector<char> m_comboBuffer;
    std::vector<std::string> m_warnings;
    int m_selectedIndex = 0;
};

} // namespace coop
