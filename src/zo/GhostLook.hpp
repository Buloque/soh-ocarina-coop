#pragma once
#include <string>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>
#include <ship/resource/type/Shader.h>
#include <ship/resource/ResourceType.h>
extern "C" {
#include "z64.h"
#include "functions.h"
#include "macros.h"
}

// "Half invisible" ghost. The game has no alpha control over Link's model (custom skins included), so the default
// shader gets one extra line: a draw marked with an almost invisible grayscale (pure green) drops every other pixel.
namespace ZeldaOnline::GhostLook {
inline bool Translucent() {
    return CVarGetInteger("gZeldaOnline.GhostStyle", 0) == 1;
}

// Adds the line to the shader the game already holds in memory. Shader variants are compiled on first use, so the
// ghost's grayscale variant is built from the patched text.
inline bool PatchShader(const char* path, const char* entry, const char* pixel) {
    static const std::string MARK = "// coop-ghost";
    auto init = std::make_shared<Ship::ResourceInitData>();
    init->Type = (uint32_t)Ship::ResourceType::Shader;
    init->ByteOrder = Ship::Endianness::Native;
    init->Format = RESOURCE_FORMAT_BINARY;
    init->Path = path;
    auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetResourceManager()) return false;
    auto shader = std::static_pointer_cast<Ship::Shader>(context->GetResourceManager()->LoadResource(path, true, init));
    if (shader == nullptr) return false;
    std::string& text = *static_cast<std::string*>(shader->GetRawPointer());
    if (text.find(MARK) != std::string::npos) return true;
    // inside the pixel shader's body: the same "@if(o_grayscale)" also appears earlier, in the declarations
    const size_t body = text.rfind(entry);
    const size_t at = body == std::string::npos ? body : text.find("@if(o_grayscale)", body);
    if (at == std::string::npos) return false;
    text.insert(at, MARK + "\n    @if(o_grayscale)\n        " + pixel + "\n    @end\n\n    ");
    return true;
}

inline void Patch() {
    PatchShader("shaders/directx/default.shader.hlsl", "PSOutput PSMain",
                "if (input.grayscale.a < 0.01 && input.grayscale.g > 0.9 && input.grayscale.r < 0.1 && "
                "fmod(floor(screenSpace.x) + floor(screenSpace.y), 2.0) > 0.5) discard;");
    PatchShader("shaders/opengl/default.shader.glsl", "void main",
                "if (vGrayscaleColor.a < 0.01 && vGrayscaleColor.g > 0.9 && vGrayscaleColor.r < 0.1 && "
                "mod(floor(gl_FragCoord.x) + floor(gl_FragCoord.y), 2.0) > 0.5) discard;");
}

// Wraps the draw of one ghost. Writes the display lists directly: OPEN_DISPS does not link inside this image.
inline void Mark(PlayState* play, bool on) {
    for (TwoHeadGfxArena* list : { &play->state.gfxCtx->polyOpa, &play->state.gfxCtx->polyXlu }) {
        if (on) gDPSetGrayscaleColor(list->p++, 0, 255, 0, 1);
        gSPGrayscale(list->p++, on);
    }
}
inline void Begin(PlayState* play) {
    Patch();
    Mark(play, true);
}
inline void End(PlayState* play) {
    Mark(play, false);
}
// The local player's own draw, swapped in while a ghost.
inline ActorFunc sPlayerDraw = nullptr;
inline void LocalDraw(Actor* actor, PlayState* play) {
    Begin(play);
    sPlayerDraw(actor, play);
    End(play);
}
inline void SetLocal(Actor* actor, bool ghost) {
    const bool wanted = ghost && Translucent();
    if (wanted && actor->draw != nullptr && actor->draw != LocalDraw) {
        sPlayerDraw = actor->draw;
        actor->draw = LocalDraw;
    } else if (!wanted && actor->draw == LocalDraw) {
        actor->draw = sPlayerDraw;
    }
}
} // namespace ZeldaOnline::GhostLook
