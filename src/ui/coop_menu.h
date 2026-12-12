#pragma once

#include "soh_menu_api.h"

#include <string>

namespace coop {

class CoopMenu {
  public:
    static void Shutdown(); // stops the timer before the DLL goes away
    static bool Register(const SohMenuApi* menu, const std::wstring& gameDir);
    static const SohMenuApi* Api();
};

} // namespace coop
