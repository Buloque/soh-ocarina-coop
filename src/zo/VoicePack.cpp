#include "VoicePack.h"

#include "global.h"
#include "variables.h"
#include "functions.h"
#include "soh/Enhancements/PlayerSkin/PlayerSkin.h"
#include <libultraship/bridge/resourcebridge.h>

#include <atomic>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>

extern PlayState* gPlayState;

namespace {

constexpr int kSfxChannels = 16;
constexpr int kSources = 32;
constexpr int kVoiceBank = 6;

// vanilla sample -> pack sample. A table is filled before any voice of its pack is played and never freed.
using Table = std::unordered_map<SoundFontSample*, SoundFontSample*>;

std::unordered_map<std::string, Table*>& Tables() {
    static std::unordered_map<std::string, Table*> sTables;
    return sTables;
}

struct Source {
    std::atomic<const f32*> pos{ nullptr };
    std::atomic<const Table*> table{ nullptr };
};

Source sSources[kSources];
int sNextSource = 0;

const Table* sChannelTable[kSfxChannels]; // audio thread only

void SetSource(const f32* pos, const Table* table) {
    for (Source& source : sSources) {
        if (source.pos.load() == pos) {
            source.table.store(table);
            return;
        }
    }
    if (table == nullptr) {
        return;
    }
    Source& source = sSources[sNextSource++ % kSources];
    source.table.store(nullptr);
    source.pos.store(pos);
    source.table.store(table);
}

const Table* SourceTable(const f32* pos) {
    for (const Source& source : sSources) {
        if (source.pos.load() == pos) {
            return source.table.load();
        }
    }
    return nullptr;
}

} // namespace

extern "C" void VoicePack_Register(const char* archivePath) {
    const std::string path = archivePath;
    const size_t at = path.find("/audio/samples/");
    if (at == std::string::npos || at == 0 || path.size() < 5 || path.compare(path.size() - 5, 5, "_META") != 0) {
        return;
    }
    const std::string vanillaName = path.substr(at + 1);
    auto* mine = static_cast<SoundFontSample*>(ResourceGetDataByName(path.c_str()));
    auto* vanilla = static_cast<SoundFontSample*>(ResourceGetDataByName(vanillaName.c_str()));
    if (mine == nullptr || vanilla == nullptr || mine == vanilla) {
        return;
    }
    Table*& table = Tables()[path.substr(0, at)];
    if (table == nullptr) {
        table = new Table();
    }
    table->emplace(vanilla, mine);
}

extern "C" void VoicePack_FilterSfx(Vec3f* pos) {
    if (gPlayState == nullptr || pos == nullptr || Tables().empty()) {
        return;
    }
    for (int category = 0; category < ACTORCAT_MAX; category++) {
        for (Actor* it = gPlayState->actorCtx.actorLists[category].head; it != nullptr; it = it->next) {
            if (&it->projectedPos != pos) {
                continue;
            }
            const PlayerSkin* skin = Player_GetSkin(reinterpret_cast<Player*>(it)); // vanilla for non-players
            const auto found = Tables().find(skin->name);
            const Table* table = found != Tables().end() ? found->second : nullptr;
            SetSource(&pos->x, table);
            return;
        }
    }
}

extern "C" void VoicePack_ApplyToNotes(void) {
    // Which player owns each voice channel right now. A channel keeps its owner while its last note fades out.
    for (int i = 0; i < 3; i++) {
        const u8 index = gActiveSounds[kVoiceBank][i].entryIndex;
        if (index == 0xFF) {
            continue;
        }
        const SoundBankEntry& entry = gSoundBanks[kVoiceBank][index];
        if (entry.state >= SFX_STATE_PLAYING_REFRESH && entry.channelIdx < kSfxChannels) {
            sChannelTable[entry.channelIdx] = SourceTable(entry.posX);
        }
    }

    // A SoundFontSound pairing a pack sample with the tuning of the one it replaces. Node addresses are stable.
    static std::map<std::pair<const Table*, SoundFontSound*>, SoundFontSound> sSounds;

    for (s32 i = 0; i < gAudioContext.numNotes; i++) {
        Note& note = gAudioContext.notes[i];
        SequenceLayer* layer = note.playbackState.parentLayer;
        if (layer == NO_LAYER || layer == nullptr || note.noteSubEu.bitField1.isSyntheticWave ||
            note.noteSubEu.sound.soundFontSound == nullptr) {
            continue;
        }
        const Table* table = nullptr;
        for (int channel = 0; channel < kSfxChannels; channel++) {
            if (layer->channel == gAudioContext.seqPlayers[SEQ_PLAYER_SFX].channels[channel]) {
                table = sChannelTable[channel];
                break;
            }
        }
        if (table == nullptr) {
            continue;
        }

        SoundFontSound* sound = note.noteSubEu.sound.soundFontSound;
        const auto found = table->find(sound->sample); // an already swapped note is not found
        // Only a note that is starting: one already playing (an older voice fading out on a channel that changed owner)
        // keeps its sample, whose length its play position belongs to.
        if (found != table->end() && note.noteSubEu.bitField0.needsInit) {
            SoundFontSound& mine = sSounds[{ table, sound }];
            mine.sample = found->second;
            mine.tuning = sound->tuning;

            // A note without its own length lasts as long as the sample, so a longer pack sample would be cut.
            if (layer->delay2 == 0 && layer->delay > 0 && sound->sample->loop != nullptr &&
                mine.sample->loop != nullptr && sound->sample->loop->loopEnd > 0) {
                f32 ratio = (f32)mine.sample->loop->loopEnd / (f32)sound->sample->loop->loopEnd;
                // That length does not count the channel's pitch: a lowered voice takes longer to play.
                const f32 pitch = layer->channel->freqScale;
                if (pitch > 0.0f && pitch < 1.0f) {
                    ratio /= pitch;
                }
                const f32 delay = (f32)layer->delay * ratio;
                const f32 gate = (f32)layer->gateDelay * ratio;
                layer->delay = delay > 32766.0f ? 32766 : (s16)delay;
                layer->gateDelay = gate > 32766.0f ? 32766 : (s16)gate;
            }
            note.noteSubEu.sound.soundFontSound = &mine;
        }

        // The copy the synthesizer reads was already taken by Audio_ProcessNotes.
        NoteSubEu& copy = gAudioContext.noteSubsEu[gAudioContext.noteSubEuOffset + i];
        if (!copy.bitField1.isSyntheticWave && copy.sound.soundFontSound != nullptr) {
            const auto again = table->find(copy.sound.soundFontSound->sample);
            if (again != table->end() && note.noteSubEu.bitField0.needsInit) {
                copy.sound.soundFontSound = note.noteSubEu.sound.soundFontSound;
            }
        }
    }
}
