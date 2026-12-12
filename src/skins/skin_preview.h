#pragma once

#include "skins/skin_manager.h"
#include "soh_menu_api.h"

#include <string>

namespace coop {

class SkinPreview {
  public:
    static void Init(const std::wstring& gameDir);
    static void Draw(const SohMenuApi* menu, const SkinInfo& skin, bool isAdult,
                     bool autoRotate, float manualYawDeg);
};

} // namespace coop
