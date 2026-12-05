// Full Save from the world map's + menu before the game is beaten (Config.toml [game] full_save).
//
// The menu offers "Quick Save" (save and quit to the title) until the final boss is beaten, and a
// real "Save" afterwards. The game decides that in two functions of d_basesNP, both reading
// FINAL_BOSS_BEATEN (bit 0x02) of the open file's dMj2dGame_c::mGameCompletion (+2), reached
// through an inlined dSaveMng_c::getSaveGame(-1):
//   0x8077AA10  dCourseSelectMenu_c's create: the save button's text, Quick Save (message 7) or
//               Save (4).
//   0x8092FC30  dCourseSelectManager_c, an item picked: for the save button, the quick-save state
//               chain (StateID_InterruptSave...) or the full one (StateID_Save...).
// Each wrapper sets the bit for the length of the game's own function, then puts it back, so the
// menu takes the branch the game takes after the final boss. Both only change text or state: the
// full-save chain starts on its Yes / No window, and the bit is back before anything is copied or
// written, so the saved file keeps meaning "final boss beaten". (The file select's stars, which
// also read the bit, never run inside these two.)
// The idea and the two addresses are ral1009/NSMBWiicompiled's (nsmbw_wm_full_save.cpp, PAL); the
// REL addresses are the same in USA rev 1. Never in lockstep (LAN) play, where every machine has to
// run the same game.
#include "abi_bridge.h"
#include "det_clock.h"
#include "memory.h"
#include "runtime_config.h"

#include <cstdint>

extern "C" void func_8077AA10(CpuContext* ctx);  // dCourseSelectMenu_c's create
extern "C" void func_8092FC30(CpuContext* ctx);  // dCourseSelectManager_c: a menu item picked

namespace {

constexpr uint32_t kSaveMngInstance = 0x8042A040u;  // dSaveMng_c::m_instance
// dSaveMng_c: the open file at +0x26; its dMj2dGame_c (0x980 bytes each) at +0x6C0.
constexpr uint32_t kSaveMngSlot = 0x26, kSaveMngGames = 0x6C0, kSaveGameSize = 0x980;
constexpr uint32_t kGameCompletion = 2;
constexpr uint8_t kFinalBossBeaten = 0x02;

// The open file's mGameCompletion, read as "beaten" while this lives.
class ReadAsBeaten {
public:
    ReadAsBeaten() {
        if (!RuntimeConfigFile::FullSave() || DetClock::Enabled()) {
            return;
        }
        uint32_t saveMng = 0;
        if (!Memory::TryRead32(kSaveMngInstance, saveMng) || saveMng < 0x80000000u || saveMng >= 0x81800000u) {
            return;
        }
        const auto slot = static_cast<int8_t>(Memory::Read8(saveMng + kSaveMngSlot));
        if (slot < 0 || slot > 2) {
            return;
        }
        const uint32_t at =
            saveMng + kSaveMngGames + static_cast<uint32_t>(slot) * kSaveGameSize + kGameCompletion;
        const uint8_t flags = Memory::Read8(at);
        if ((flags & kFinalBossBeaten) != 0) {
            return;  // beaten: the game already offers Save
        }
        Memory::Write8(at, static_cast<uint8_t>(flags | kFinalBossBeaten));
        at_ = at;
    }
    ~ReadAsBeaten() {
        if (at_ != 0) {
            Memory::Write8(at_, static_cast<uint8_t>(Memory::Read8(at_) & ~kFinalBossBeaten));
        }
    }
    ReadAsBeaten(const ReadAsBeaten&) = delete;
    ReadAsBeaten& operator=(const ReadAsBeaten&) = delete;

private:
    uint32_t at_ = 0;
};

}  // namespace

extern "C" void WmFullSaveLabel_8077aa10(CpuContext* ctx) {
    ReadAsBeaten beaten;
    func_8077AA10(ctx);
}

extern "C" void WmFullSaveSelect_8092fc30(CpuContext* ctx) {
    ReadAsBeaten beaten;
    func_8092FC30(ctx);
}

REGISTER_NATIVE_FUNCTION_AS(0x8077AA10, WmFullSaveLabel_8077aa10, "WmFullSaveLabel_8077aa10");
REGISTER_NATIVE_FUNCTION_AS(0x8092FC30, WmFullSaveSelect_8092fc30, "WmFullSaveSelect_8092fc30");
