// ability3_core.h -- pure logic for the Design Workshop's third special-ability slot (Biomachinery, TECH51).
//
// The base game allows a human design one ability, two with Neural Grafting (the rule tech at 0x949780); the
// Design Workshop keeps the picked ability indices in two slot fields (+0x14218/+0x1421C) and the 29-bit mask in
// abil_flags (+0x14208). This header holds the slot/cap/duplicate arithmetic and the approved compact right-column
// layout, with no engine calls and no windows.h, so work\tests\ability3_selftest.cpp can drive it directly and the
// C++ layout can be compared with scaling_laws.dw_sp3_layout(g).
#pragma once

#include <cstdint>

namespace ability3 {

constexpr int kNativeG = 16;
constexpr int kAbilities = 29;            // #ABILITIES entries, 0..28 (ability table 0x9AB538, stride 0x1C)
constexpr int kSlots = 3;
constexpr int kTechBiomachinery = 51;     // TECH51: the approved third-slot unlock
constexpr int kNoSlot = -1;

inline int HalfDown(int a, int b)          // scaling_laws.half_down: round(a/b), exact halves down
{
    return (2 * a + b - 1) / (2 * b);
}

inline int ScalePx(int v, int g)           // scaling_laws.scale_px; g <= 16 (unpatched exe's 0) is native
{
    if (g <= kNativeG) return v;
    return HalfDown(v * g, kNativeG);
}

// ---- right-column layout (mirror of scaling_laws.dw_sp3_layout) ----------------------------------------------
struct Rect {
    int l, t, r, b;                        // half-open
};

struct Sp3Layout {
    Rect reactor, sp1, sp2, sp3;
};

constexpr int kColX0 = 462, kColX1 = 561;
constexpr int kRowReactorT = 7,   kRowReactorB = 71;
constexpr int kRowSp1T = 76,      kRowSp1B = 140;
constexpr int kRowSp2T = 145,     kRowSp2B = 209;
constexpr int kRowSp3T = 214,     kRowSp3B = 278;

inline Sp3Layout Layout(int g)
{
    Sp3Layout L;
    L.reactor = { ScalePx(kColX0, g), ScalePx(kRowReactorT, g), ScalePx(kColX1, g), ScalePx(kRowReactorB, g) };
    L.sp1     = { ScalePx(kColX0, g), ScalePx(kRowSp1T, g),     ScalePx(kColX1, g), ScalePx(kRowSp1B, g) };
    L.sp2     = { ScalePx(kColX0, g), ScalePx(kRowSp2T, g),     ScalePx(kColX1, g), ScalePx(kRowSp2B, g) };
    L.sp3     = { ScalePx(kColX0, g), ScalePx(kRowSp3T, g),     ScalePx(kColX1, g), ScalePx(kRowSp3B, g) };
    return L;
}

// ---- in-memory deswin.pcx right-column rewrite (memory palette indices = file index + 10) ---------------------
constexpr int kPcxW = 623, kPcxH = 368;
constexpr int kPcxX0 = 460, kPcxX1 = 562;
constexpr int kPcxY0 = 5, kPcxY1 = 281;
constexpr uint8_t kDitherEven = 196;       // navy (file 186)
constexpr uint8_t kDitherOdd = 65;         // black (file 55)
constexpr uint8_t kSeparator = 34;         // border green (file 24)
constexpr int kSeparatorGapX = 511;        // 1px dither gap splitting the 103-px separator run into 51+51

inline bool Sp3SeparatorRow(int y)
{
    return y == 72 || y == 74 || y == 141 || y == 143 || y == 210 || y == 212;
}

inline uint8_t Sp3BackdropPixel(int y, int x = -1)
{
    if (Sp3SeparatorRow(y) && x != kSeparatorGapX) return kSeparator;
    return (y & 1) == 0 ? kDitherEven : kDitherOdd;
}

// ---- caps, bit masks and slot placement -----------------------------------------------------------------------
inline int PopCount(uint32_t flags)
{
    int n = 0;
    while (flags) { flags &= flags - 1; ++n; }
    return n;
}

inline int Cap(bool hasBiomachinery, bool hasRuleTech)
{
    return hasBiomachinery ? 3 : (hasRuleTech ? 2 : 1);
}

inline int IdxFromBit(uint32_t bit)        // least-significant set bit's index (0x581170's answer), -1 for 0
{
    if (!bit) return -1;
    int i = 0;
    while ((bit & 1u) == 0) { bit >>= 1; ++i; }
    return i;
}

inline int ThirdBit(uint32_t flags)        // the third set ability index ascending, or -1
{
    int seen = 0;
    for (int i = 0; i < kAbilities; ++i) {
        if (!(flags & (1u << i))) continue;
        if (seen == 2) return i;
        ++seen;
    }
    return -1;
}

inline uint32_t FlagsFromSlots(const int* slots)
{
    uint32_t flags = 0;
    for (int i = 0; i < kSlots; ++i) {
        const int v = slots[i];
        if (v >= 0 && v < kAbilities) flags |= 1u << v;
    }
    return flags;
}

// Vanilla's rebuild: clear all slots, then walk abilities ascending into the first free slot (2 slots in the base
// game; 3 here). Slots beyond the set bits stay -1.
inline void RebuildSlots(uint32_t flags, int* slots)
{
    for (int i = 0; i < kSlots; ++i) slots[i] = kNoSlot;
    int n = 0;
    for (int idx = 0; idx < kAbilities && n < kSlots; ++idx) {
        if (flags & (1u << idx)) slots[n++] = idx;
    }
}

// True iff the three slots name exactly the flags' set bits, with no duplicates or out-of-range entries.
inline bool SlotsConsistent(uint32_t flags, const int* slots)
{
    uint32_t covered = 0;
    for (int i = 0; i < kSlots; ++i) {
        const int v = slots[i];
        if (v == kNoSlot) continue;
        if (v < 0 || v >= kAbilities) return false;
        const uint32_t bit = 1u << v;
        if (!(flags & bit)) return false;           // slot names an ability not in the flags
        if (covered & bit) return false;            // duplicate slot
        covered |= bit;
    }
    return covered == flags;
}

// Self-heal: preserve the user's slot placement when consistent; otherwise rebuild all three ascending.
// Returns true when a rebuild happened.
inline bool SyncSlots(uint32_t flags, int* slots)
{
    if (SlotsConsistent(flags, slots)) return false;
    RebuildSlots(flags, slots);
    return true;
}

// The picker's duplicate check: current ability index already placed in another slot (slot == the edited slot).
inline bool IsDuplicate(const int* slots, int slot, int abilityIdx)
{
    for (int i = 0; i < kSlots; ++i) {
        if (i == slot) continue;
        if (slots[i] == abilityIdx) return true;
    }
    return false;
}

// DesignWin_abil_validate's filter, with the cap parameterised. Vanilla iterates ascending, removes the
// ability_allowed rejects, removes ability 7 when ability 6 is also set (the engine's cmp esi,0x80 / test al,0x40
// -> remove branch), and removes a set bit while popcount(flags) > cap. allowed(idx) is ability_allowed(idx, ...).
template <class Allowed>
inline uint32_t ValidateFlags(uint32_t flags, int cap, Allowed allowed)
{
    for (int idx = 0; idx < kAbilities; ++idx) {
        const uint32_t bit = 1u << idx;
        if (!(flags & bit)) continue;
        if (idx == 7 && (flags & (1u << 6))) { flags &= ~bit; continue; }
        if (!allowed(idx)) { flags &= ~bit; continue; }
        if (PopCount(flags) > cap) { flags &= ~bit; continue; }
    }
    return flags;
}

// DesignWin_abil_add's cap test: adding `bit` is allowed only while fewer than cap bits are set.
inline bool CanAdd(uint32_t flags, int cap)
{
    return PopCount(flags) < cap;
}

} // namespace ability3
