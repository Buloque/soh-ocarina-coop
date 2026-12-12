#include "skins/skin_preview.h"
#include "core/logger.h"
#include "skins/model_preview/mesh.h"
#include "skins/model_preview/view.h"
#include "ui/notifications.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <vector>

namespace coop {
namespace {

constexpr int kPreviewSize = 260;
constexpr std::uint32_t kPreviewBg = 0xFF302820u;

std::wstring g_gameDir;
model_preview::Pose g_pose{};
bool g_poseAttempted = false;
bool g_poseLoaded = false;

std::string g_loadedKey;
model_preview::Mesh g_mesh{};

std::string g_renderedKey;
model_preview::Image g_image{};
std::uint32_t g_revision = 1;

int g_autoFrameCounter = 0;
int g_autoYawDeg = 20;

} // namespace

void SkinPreview::Init(const std::wstring& gameDir) {
    std::filesystem::path p(gameDir);
    if (!p.has_filename()) {
        p = p.parent_path();
    }
    g_gameDir = p.wstring();
    g_poseAttempted = false;
    g_poseLoaded = false;
    g_loadedKey.clear();
    g_renderedKey.clear();
}

void SkinPreview::Draw(const SohMenuApi* menu, const SkinInfo& skin, bool isAdult,
                       bool autoRotate, float manualYawDeg) {
    if (!menu || g_gameDir.empty()) return;

    if (skin.isBuiltIn) {
        menu->text("Modelo padrao do jogo. Escolha uma skin .o2r acima para ver o preview 3D.");
        return;
    }

    if (!g_poseAttempted) {
        g_poseAttempted = true;
        g_poseLoaded = model_preview::LoadStandingPose(g_gameDir, g_pose);
        if (!g_poseLoaded) {
            Logger::Warn("SkinPreview: could not load standing pose from oot.o2r.");
        }
    }

    const std::string meshKey = skin.id + "|" + (isAdult ? "A" : "C") + "|" + skin.o2rPath;
    if (meshKey != g_loadedKey) {
        g_loadedKey = meshKey;
        g_renderedKey.clear();
        g_mesh = model_preview::LoadMesh(skin.o2rPath, isAdult, g_pose, g_gameDir);
        if (!g_mesh.error.empty()) {
            Logger::Warn("SkinPreview LoadMesh failed for '" + skin.displayName + "': " + g_mesh.error);
            Notifications::Error("Erro ao carregar preview", skin.displayName.c_str(), 4.0f);
        }
    }

    if (!g_mesh.error.empty() || g_mesh.triangles.empty()) {
        menu->text(("Preview indisponivel: " + (g_mesh.error.empty() ? "sem geometria" : g_mesh.error)).c_str());
        return;
    }

    if (autoRotate) {
        if (++g_autoFrameCounter >= 4) {
            g_autoFrameCounter = 0;
            g_autoYawDeg = (g_autoYawDeg + 6) % 360;
        }
    }
    const int yawDeg = autoRotate ? g_autoYawDeg : static_cast<int>(std::round(manualYawDeg));
    const std::string renderKey = meshKey + "|" + std::to_string(yawDeg);

    if (renderKey != g_renderedKey) {
        g_renderedKey = renderKey;
        model_preview::View view{};
        view.yaw_degrees = static_cast<float>(yawDeg);
        view.zoom = 1.0f;
        view.height = 0.0f;
        g_image = model_preview::Render(g_mesh, kPreviewSize, view, kPreviewBg);
        ++g_revision;
    }

    int shown = 0;
    if (SOH_MENU_HAS(menu, image) && !g_image.rgba.empty()) {
        shown = menu->image("OcarinaCoop.SkinPreview", g_image.rgba.data(),
                            g_image.width, g_image.height, g_revision,
                            static_cast<float>(kPreviewSize), static_cast<float>(kPreviewSize));
    }

    if (!shown && SOH_MENU_HAS(menu, canvas)) {
        model_preview::View view{};
        view.yaw_degrees = static_cast<float>(yawDeg);
        const model_preview::Picture pic = model_preview::Project(g_mesh, static_cast<float>(kPreviewSize), view);
        const int triCount = std::min<int>(static_cast<int>(pic.colors.size()), SOH_MENU_MAXIMUM_TRIANGLES);
        if (triCount > 0) {
            menu->canvas(static_cast<float>(kPreviewSize), static_cast<float>(kPreviewSize),
                         kPreviewBg, pic.points.data(), pic.colors.data(), triCount);
        }
    }
}

} // namespace coop
