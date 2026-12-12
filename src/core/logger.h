#pragma once

#include <string>

namespace coop {

using HostLogFn = void (*)(const wchar_t* message);

class Logger {
  public:
    static void Init(const std::wstring& gameDirectory, HostLogFn hostLog);
    static void SetEnabled(bool enabled);
    static bool IsEnabled();
    static std::string CurrentLogFilename();
    static void Info(const std::string& msg);
    static void Warn(const std::string& msg);
    static void Error(const std::string& msg);
    static void Shutdown();
};

} // namespace coop
