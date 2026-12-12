#pragma once
// TEST BUILDS ONLY (COOP_TEST_HARNESS): drives the game from <working dir>\coop_test.cmd, without keyboard, mouse
// or window focus, and reports to coop_test.out. Never part of a release build.
#include <cstdio>
#include <deque>
#include <fstream>
#include <sstream>
#include <string>
#include "ZeldaOnlineClient.hpp"
#include "ZeldaOnlineRoomWindow.hpp"
#include "ZeldaOnlineBridge.hpp"
#include "DownedRevive.hpp"
#include "CoopCutscene.hpp"
extern "C" {
#include "variables.h"
}

namespace ZeldaOnline::TestHarness {
inline std::deque<std::string> sQueue;
inline int sFrames = 0; // frames left of the running wait/press
inline u16 sButtons = 0;
inline s8 sStickX = 0, sStickY = 0;
inline bool sFirst = false;

inline void Out(const std::string& line) {
    std::ofstream out("coop_test.out", std::ios::app);
    out << line << "\n";
}

inline void State() {
    std::ostringstream s;
    auto* client = ZeldaOnlineClient::Instance;
    auto* window = ZeldaOnlineRoomWindow::Instance;
    s << "state gameMode=" << (int)gSaveContext.gameMode << " file=" << gSaveContext.fileNum
      << " hp=" << gSaveContext.health << " id=" << client->MyNetworkID()
      << " connected=" << (window && window->IsConnected()) << " admin=" << (window && window->PartyAdmin());
    PlayState* play = gPlayState;
    if (play && gGameState == &play->state && play->actorCtx.actorLists[ACTORCAT_PLAYER].head) {
        Player* p = GET_PLAYER(play);
        s << " scene=" << play->sceneNum << " room=" << (int)play->roomCtx.curRoom.num << " pos="
          << (int)p->actor.world.pos.x << "," << (int)p->actor.world.pos.y << "," << (int)p->actor.world.pos.z
          << " pause=" << play->pauseCtx.state << " msg=" << (int)play->msgCtx.msgMode
          << " cs=" << (int)play->csCtx.state << " trans=" << (int)play->transitionTrigger
          << " over=" << (int)play->gameOverCtx.state << " down=" << (int)Downed::sPhase
          << " downs=" << Downed::sDowns << " left=" << Downed::sLeft << " waited=" << CoopCs::sWaited
          << " go=" << CoopCs::sGo << " action=" << (int)p->csAction;
        for (Actor* a = play->actorCtx.actorLists[ACTORCAT_BOSS].head; a; a = a->next) {
            if (a->id == ACTOR_BOSS_GOMA)
                s << " goma=" << reinterpret_cast<BossGoma*>(a)->actionState;
            if (a->id == ACTOR_BOSS_DODONGO)
                s << " dodongo=" << reinterpret_cast<BossDodongo*>(a)->csState;
        }
    }
    if (window)
        for (const auto& e : window->Players())
            s << " | peer " << e.networkID << " party=" << e.isInParty << " scene=" << e.sceneNum
              << " age=" << (int)e.age << " invite=" << e.pendingInvitePartyID;
    Out(s.str());
}

inline void Run(const std::string& line) {
    std::istringstream in(line);
    std::string cmd;
    in >> cmd;
    PlayState* play = gPlayState;
    const bool playing = play && gGameState == &play->state && play->actorCtx.actorLists[ACTORCAT_PLAYER].head;
    auto* window = ZeldaOnlineRoomWindow::Instance;
    if (cmd == "connect") {
        std::string host, nick;
        int port = 0;
        in >> host >> port >> nick;
        ZO_Connect(host.c_str(), (uint16_t)port, nick.c_str());
    } else if (cmd == "party") {
        ZO_CreateParty();
    } else if (cmd == "invite") {
        uint32_t id = 0;
        in >> id;
        ZO_InvitePlayer(id);
    } else if (cmd == "accept") {
        for (const auto& e : window->Players())
            if (e.pendingInvitePartyID) {
                ZO_AcceptInvite(e.networkID, e.pendingInvitePartyID);
                break;
            }
    } else if (cmd == "wait") {
        in >> sFrames;
    } else if (cmd == "press") {
        unsigned mask = 0;
        int x = 0, y = 0;
        in >> std::hex >> mask >> std::dec >> sFrames >> x >> y;
        sButtons = (u16)mask;
        sStickX = (s8)x;
        sStickY = (s8)y;
        sFirst = true;
    } else if (cmd == "health") {
        int hp = 0;
        in >> hp;
        gSaveContext.health = (s16)hp;
    } else if (cmd == "warp" && playing) {
        unsigned entrance = 0;
        in >> std::hex >> entrance;
        play->nextEntranceIndex = (s16)entrance;
        play->transitionTrigger = TRANS_TRIGGER_START;
        play->transitionType = TRANS_TYPE_FADE_BLACK;
        gSaveContext.nextTransitionType = TRANS_TYPE_FADE_BLACK;
    } else if (cmd == "tp" && playing) {
        Player* p = GET_PLAYER(play);
        Vec3f pos;
        in >> pos.x >> pos.y >> pos.z;
        p->actor.world.pos = p->actor.prevPos = pos;
        p->fallStartHeight = (s32)pos.y;
    } else if (cmd == "chest" && playing) { // a small chest with that GetItemID right in front of Link
        int gi = 0;
        in >> gi;
        Player* p = GET_PLAYER(play);
        const s16 yaw = p->actor.shape.rot.y;
        Actor_Spawn(&play->actorCtx, play, ACTOR_EN_BOX, p->actor.world.pos.x + Math_SinS(yaw) * 40.0f,
                    p->actor.world.pos.y, p->actor.world.pos.z + Math_CosS(yaw) * 40.0f, 0, yaw, 0,
                    (s16)((5 << 12) | (gi << 5) | 0x1F));
    } else if (cmd == "cvar") {
        std::string name;
        int value = 0;
        in >> name >> value;
        CVarSetInteger(name.c_str(), value);
    } else if (cmd == "state") {
        State();
    } else {
        Out("ignored " + line);
    }
}

// Once per frame, before the game state runs.
inline void Tick() {
    {
        std::ifstream in("coop_test.cmd");
        if (in) {
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (!line.empty()) sQueue.push_back(line);
            }
            in.close();
            std::remove("coop_test.cmd");
        }
    }
    while (sFrames == 0 && !sQueue.empty()) {
        const std::string line = sQueue.front();
        sQueue.pop_front();
        Run(line);
    }
    if (sFrames > 0 && gGameState) {
        Input* pad = &gGameState->input[0];
        pad->cur.button |= sButtons;
        if (sFirst) pad->press.button |= sButtons;
        if (sStickX || sStickY) {
            pad->cur.stick_x = pad->rel.stick_x = sStickX;
            pad->cur.stick_y = pad->rel.stick_y = sStickY;
        }
        sFirst = false;
        if (--sFrames == 0) sButtons = 0, sStickX = sStickY = 0;
    }
}
} // namespace ZeldaOnline::TestHarness
