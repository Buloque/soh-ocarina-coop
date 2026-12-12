#include "ui/notifications.h"

#include <cstdint>

namespace coop {
namespace {

const SohMenuApi* g_menu = nullptr;

void Emit(const char* message, const char* suffix, std::uint32_t prefixColor, float seconds) {
    if (!g_menu || !SOH_MENU_HAS(g_menu, notify) || !message || !*message) {
        return;
    }
    SohNotification n;
    SohNotificationInit(&n);
    n.prefix = "Co-op:";
    n.message = message;
    n.suffix = (suffix && *suffix) ? suffix : nullptr;
    n.prefix_color = prefixColor; // 0xAABBGGRR
    n.seconds = seconds;
    g_menu->notify(&n);
}

} // namespace

void Notifications::Init(const SohMenuApi* menu) {
    g_menu = menu;
}

void Notifications::Info(const char* message, const char* suffix, float seconds) {
    Emit(message, suffix, 0xFF00C0FFu, seconds); // laranja
}

void Notifications::Success(const char* message, const char* suffix, float seconds) {
    Emit(message, suffix, 0xFF00FF00u, seconds); // verde
}

void Notifications::Error(const char* message, const char* suffix, float seconds) {
    Emit(message, suffix, 0xFF0000FFu, seconds); // vermelho
}

} // namespace coop
