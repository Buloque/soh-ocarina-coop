#include "core/logger.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace coop {
namespace {

std::mutex g_logMutex;
std::ofstream g_logFile;
HostLogFn g_hostLog = nullptr;
bool g_enabled = true;
std::filesystem::path g_logPath;
std::string g_logFilename = "OcarinaCoop.log";

void WriteLine(const char* level, const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (!g_enabled) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char header[64];
    std::snprintf(header, sizeof(header), "[%02u:%02u:%02u.%03u] [%s] ",
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, level);

    if (g_logFile.is_open()) {
        g_logFile << header << msg << '\n';
        g_logFile.flush();
    }

    if (g_hostLog) {
        std::string full = std::string("[OcarinaCoop] [") + level + "] " + msg;
        int len = MultiByteToWideChar(CP_UTF8, 0, full.c_str(), -1, nullptr, 0);
        if (len > 0) {
            std::wstring wmsg(static_cast<size_t>(len), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, full.c_str(), -1, wmsg.data(), len);
            g_hostLog(wmsg.c_str());
        }
    }
}

} // namespace

void Logger::Init(const std::wstring& gameDirectory, HostLogFn hostLog) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_hostLog = hostLog;
    std::error_code ec;
    const std::filesystem::path logDir = std::filesystem::path(gameDirectory) / L"logs";
    std::filesystem::create_directories(logDir, ec);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char fname[96];
    std::snprintf(fname, sizeof(fname), "OcarinaCoop_%02u-%02u_%02u-%02u-%02u_PID%lu.log",
                  st.wDay, st.wMonth, st.wHour, st.wMinute, st.wSecond,
                  static_cast<unsigned long>(GetCurrentProcessId()));
    g_logFilename = fname;
    g_logPath = logDir / g_logFilename;
    if (g_enabled) {
        g_logFile.open(g_logPath, std::ios::out | std::ios::trunc);
    }
}

void Logger::SetEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    g_enabled = enabled;
    if (!enabled) {
        if (g_logFile.is_open()) {
            g_logFile.flush();
            g_logFile.close();
        }
    } else if (!g_logPath.empty() && !g_logFile.is_open()) {
        g_logFile.open(g_logPath, std::ios::out | std::ios::app);
    }
}

bool Logger::IsEnabled() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    return g_enabled;
}

std::string Logger::CurrentLogFilename() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    return g_logFilename;
}

void Logger::Info(const std::string& msg) {
    WriteLine("INFO", msg);
}

void Logger::Warn(const std::string& msg) {
    WriteLine("WARN", msg);
}

void Logger::Error(const std::string& msg) {
    WriteLine("ERROR", msg);
}

void Logger::Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_logFile.is_open()) {
        g_logFile.flush();
        g_logFile.close();
    }
    g_hostLog = nullptr;
}

} // namespace coop
