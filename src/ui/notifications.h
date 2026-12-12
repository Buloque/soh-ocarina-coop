#pragma once

#include "soh_menu_api.h"

namespace coop {

class Notifications {
  public:
    static void Init(const SohMenuApi* menu);
    static void Info(const char* message, const char* suffix = nullptr, float seconds = 0.0f);
    static void Success(const char* message, const char* suffix = nullptr, float seconds = 0.0f);
    static void Error(const char* message, const char* suffix = nullptr, float seconds = 0.0f);
};

} // namespace coop
