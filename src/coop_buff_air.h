// Dead Space 2 United by Richard Hafer.
#pragma once
// [Buffs] AirTimer (experimental, off by default): the game's own vacuum air counter shows how
// long a timed power-up lasts. Pure logic, no game memory: runtime_coop_buffs.inc reads the local
// Isaac's PlayerAir (max seconds, seconds left, flags: bit 0 counting down, bit 1 refilling;
// runtime_coop_bot.inc AirOf) and his "breathing" bit (player +0x3D8 bit 0x40), asks Step what to
// write, and writes it.
// How a vacuum shows the counter (DS2AirProbe.log and the game's code, 24.11.): a vacuum room's
// message reaches the player's message handler, which calls Player::SetHasAir(false) (PC
// 0x008A0A40, thiscall(bool), ret 4). That clears the breathing bit (player +0x3D8 bit 0x40), starts
// the PlayerAir's countdown (0x00896AE0: flags bit 0, and its AirMeter makes the counter you see)
// and puts the helmet's vacuum state on (0x00DC8A00). SetHasAir(true) undoes it: the bit back, the
// air refilling (flags 2), the counter gone. Writing the bit alone does nothing (SetHasAir returns
// at once when the bit already says so: the 24.11. try). So "clear" and "set" below are calls of
// SetHasAir, the same the game makes; the timer only keeps the seconds left at the buff's.
// Safety first, because the counter kills when it runs out:
// - it starts only while Isaac breathes, with the air untouched (not counting, not refilling);
// - the seconds left are the buff's, never below kFloorS (the game counts a frame or two down between
//   two writes; the counter never reaches 0), and the air goes back when the buff ends (24.11.: with
//   3 s still on it the counter went early, the recompression playing before the buff was over);
// - the game must answer within kAnswerMs (start counting) or the bit goes back at once;
// - the game setting the bit back itself (real air), refilling, or more air (a canister): the
//   timer stops (the bit put back if it is still the timer's) and waits for the buff to end;
// - another PlayerAir (Isaac died, a new level) is never written.
#include <cmath>
#include <cstdint>

namespace coop_buff_air {

constexpr uint32_t kStartMs = 5000;    // a buff with less left than this is not shown
constexpr uint32_t kStopMs = 0;        // give the air back when the buff is over
constexpr float kFloorS = 0.3f;        // the seconds left never shown below this
constexpr uint32_t kAnswerMs = 1500;   // the game must start counting within this
constexpr uint8_t kCounting = 1, kRefilling = 2;

struct Air { float max, left; uint8_t flags; };
enum class Act { None, Take, Hold, Release, Yield };
// What to write: the breathing bit (clear it, set it, or leave it) and, when writeLeft, the seconds left.
struct Write { bool clearBreathing = false, setBreathing = false, writeLeft = false; float left = 0.0f; };

class Timer {
public:
    // air: where the local Isaac's PlayerAir is (0: none readable now). breathing: his breathing
    // bit. buffLeftMs: the timed buff that runs longest (0: none). nowMs: a clock.
    Act Step(uint32_t air, const Air& a, bool breathing, uint32_t buffLeftMs, uint32_t nowMs, Write* out) {
        *out = Write{};
        if (owner_ && air != owner_) {        // Isaac died or the level changed: that air is gone
            Reset();
            return Act::None;
        }
        if (!air) return Act::None;
        if (!owner_) {
            if (yielded_) {                   // the game has the counter until the buff is over
                if (buffLeftMs == 0) yielded_ = false;
                return Act::None;
            }
            if (buffLeftMs < kStartMs || !breathing || (a.flags & (kCounting | kRefilling)) || !(a.max > 0.0f)) return Act::None;
            owner_ = air;
            savedMax_ = a.max;
            counting_ = false;
            since_ = nowMs;
            out->clearBreathing = true;
            out->writeLeft = true;
            out->left = Left(buffLeftMs, a.max);
            wroteLeft_ = out->left;
            return Act::Take;
        }
        // ours: the bit is cleared by us
        if (breathing) {                      // the game put the air back itself: it owns it now
            owner_ = 0;
            yielded_ = buffLeftMs > 0;
            return Act::Yield;
        }
        if (buffLeftMs <= kStopMs) return GiveBack(true, buffLeftMs, out, Act::Release);
        if (!counting_) {
            if (a.flags & kCounting) {
                counting_ = true;
            } else if (nowMs - since_ >= kAnswerMs) {
                return GiveBack(false, buffLeftMs, out, Act::Yield);   // the game did not take it up
            } else {
                return Act::None;
            }
        }
        // the game acted: refilling, or more air than written (a canister)
        if ((a.flags & kRefilling) || !(a.flags & kCounting) || a.left > wroteLeft_ + 1.0f) return GiveBack(false, buffLeftMs, out, Act::Yield);
        out->writeLeft = true;
        out->left = Left(buffLeftMs, savedMax_);
        wroteLeft_ = out->left;
        return Act::Hold;
    }
    bool Holding() const { return owner_ != 0; }
    float SavedMax() const { return savedMax_; }
    void Reset() {
        owner_ = 0;
        yielded_ = false;
        counting_ = false;
        savedMax_ = wroteLeft_ = 0.0f;
        since_ = 0;
    }

private:
    static float Left(uint32_t ms, float max) {
        float left = static_cast<float>(ms) / 1000.0f;
        if (left < kFloorS) left = kFloorS;
        return left > max ? max : left;
    }
    // the bit back (and, at the buff's end, the air full); afterwards hands off until the buff is over
    Act GiveBack(bool full, uint32_t buffLeftMs, Write* out, Act act) {
        out->setBreathing = true;
        if (full) {
            out->writeLeft = true;
            out->left = savedMax_;
        }
        owner_ = 0;
        counting_ = false;
        yielded_ = act == Act::Yield && buffLeftMs > 0;
        return act;
    }
    uint32_t owner_ = 0, since_ = 0;
    bool yielded_ = false, counting_ = false;
    float savedMax_ = 0.0f, wroteLeft_ = 0.0f;
};

}  // namespace coop_buff_air
