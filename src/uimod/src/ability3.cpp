// ability3.cpp -- Design Workshop third special-ability slot (Biomachinery, TECH51; human Design Workshop only).
//
// After discovering Biomachinery a human player's Design Workshop offers a third special-ability slot. The base
// game keeps the picked ability indices in DesignWin+0x14218/+0x1421C and the 29-bit mask in +0x14208; the third
// index lives in a DLL-side variable (g_slot2), keyed to the single DesignWin_g -- never in +0x14210 (vanilla
// writes 0 there in seven places and exec clears it after setup_veh) and never in abil_slot[2] (it would overlap
// the name at +0x14220). No new ability types and no save-format change: the 29 existing bits in
// UNIT.ability_flags / DesignWin.abil_flags already drive cost, name and combat.
//
// Unlock: cap = has_tech(51, faction) ? 3 : (has_tech(*(int*)0x949780, faction) ? 2 : 1). Neural Grafting stays
// the vanilla two-slot unlock; AI/Thinker design generation is untouched (Thinker has no DesignWin hooks).
//
// Approved layout (after Biomachinery): the right column compacts to four 64-px rows at x 462..561, y 7..71 /
// 76..140 / 145..209 / 214..278 (half-open; 5-px gaps, pitch 69). Before the unlock the vanilla three-row layout
// and six box spots stay, and no SP3 hit target exists.
//
// Hooks (all byte-checked against the pristine exe; all strict no-ops without Biomachinery):
//   0x439C00 DesignWin_abil_validate   9B entry detour -> cap 3 + 3-slot self-heal (preserves consistent placement)
//   0x439D30 DesignWin_abil_add        5B entry detour -> cap 3, rebuild 3 slots ascending
//   0x439EB0 DesignWin_abil_remove     6B entry detour -> rebuild 3 slots ascending
//   0x43AC70 DesignWin_pick_ability    9B entry detour (slot 2 -> override, original runs with slot 0)
//   0x43AFB9 pick_ability dup loop    10B detour -> duplicate check across all 3 slots, excluding the edited slot
//   0x43BAE3 pick_ability store       10B detour -> store into edited slot (clamp >=0x1D to -1), rebuild flags
//   0x43E490 DesignWin_setup_veh       6B wrapper -> side slot2 = third set bit of abil_flags ascending
//   0x43C1A0 DesignWin_reset           5B wrapper -> clear side slot2
//   0x435DE0 DesignWin_draw_abil2_box  6B wrapper -> draw SP3 after SP2 with a temporary rect/slot/title digit
//   0x435EB8 draw_abil2_box title "2"  4B operand -> DLL digit buffer ("2" for SP2, "3" for SP3)
//   0x437990 draw_unit_preview epilogue 5B detour -> add the "{SP3:} Name" / "{SP3:} -" line
//   0x439960/0x439700 on_click/on_hover vtable slots 0x66B194/0x66B1A0 -> SP3 hit target + bubble labels[825]
//   0x43E9D3 DesignWin_exec pre-build   5B detour -> capture faction, set in_exec
//   0x43C6AF DesignWin_build post-PCX   5B detour -> rewrite the PCX plane's right column (dither 196/65, separators 34)
//   0x43E9E4 DesignWin_exec post-build  6B detour -> override part_box[3..5] + SP3 rect, Spot_init 7 + 7 Spot_add
// The existing bake's thunk_dw_backdrop renders the modified PCX plane at device density for g > 16; at g <= 16
// the native copy already carries it.

#include "ability3.h"
#include "ability3_core.h"
#include "uimodlog.h"

#include <windows.h>
#include <cstdint>
#include <cstring>

void UimodLog(const char* msg);

namespace {

constexpr uintptr_t kImageBase = 0x400000;
BYTE* At(uintptr_t va)
{
    return reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr)) + (va - kImageBase);
}

template <class T> T Rd(uintptr_t va) { return *reinterpret_cast<const T*>(At(va)); }
template <class T> T& Ref(void* self, size_t off) { return *reinterpret_cast<T*>(static_cast<BYTE*>(self) + off); }

// ---- engine addresses ------------------------------------------------------------------------------------------
constexpr uintptr_t kVA_HasTech           = 0x005B9F20;   // cdecl(tech, faction)
constexpr uintptr_t kVA_AbilityAllowed    = 0x00584B50;   // cdecl(idx, chassis, weapon, armor)
constexpr uintptr_t kVA_IdxFromBit        = 0x00581170;   // cdecl(bit) -> least set bit index (not needed: core)
constexpr uintptr_t kVA_AbilityTable      = 0x009AB538;   // 29 entries, stride 0x1C; +0 name char*, +0x18 preq int16
constexpr uintptr_t kVA_RuleTwoAbilityTech = 0x00949780;  // rule tech id for 2 special abilities (Neural Grafting)
constexpr uintptr_t kVA_CurrentPlayer     = 0x00939284;   // CurrentPlayerFaction
constexpr uintptr_t kVA_GamePreferences   = 0x009A6490;   // bit 0x4000 = design workshop ability picker enabled
constexpr uintptr_t kVA_FactionIntrinA    = 0x00946F60;   // A[i] (stride 0x59C bytes per faction, 0x29 entries)
constexpr uintptr_t kVA_FactionIntrinB    = 0x00946F80;   // B[i]
constexpr uintptr_t kVA_ChassisNoAbility  = 0x0094A37D;   // [chassis * 0x90] nonzero -> chassis takes no abilities
constexpr uintptr_t kVA_PopupScaleNum     = 0x00668740;   // g_popup_scale_num (0/16 native on the unpatched exe)
constexpr uintptr_t kVA_DesignWin         = 0x0071F2B0;   // DesignWin_g (the global object itself)
constexpr uintptr_t kVA_DesignWinVtbl     = 0x0066B148;
constexpr uintptr_t kVA_TutWin            = 0x008C6E68;   // TutWin (tutorial/hint popup)
constexpr uintptr_t kVA_TutorialDismiss   = 0x004BDDE0;   // __fastcall(ecx = TutWin) tutorial dismiss
constexpr uintptr_t kVA_VtblOnClick       = 0x0066B194;   // +0x4C
constexpr uintptr_t kVA_VtblOnHover       = 0x0066B1A0;   // +0x58
constexpr uintptr_t kVA_OnClick           = 0x00439960;
constexpr uintptr_t kVA_OnHover           = 0x00439700;
constexpr uintptr_t kVA_PickAbility       = 0x0043AC70;
constexpr uintptr_t kVA_SpotInit          = 0x005FA8A0;   // thiscall RET 4
constexpr uintptr_t kVA_SpotAdd           = 0x005FA960;   // thiscall RET 0x18
constexpr uintptr_t kVA_StringsGet        = 0x006169A0;   // thiscall RET 4 (TextTable, p)
constexpr uintptr_t kVA_TextTable         = 0x009B90D8;
constexpr uintptr_t kVA_TextLabels        = 0x009B90F8;   // Label { char** labels; ... }; labels[825] = +0xCE4
constexpr uintptr_t kVA_LocalToScreen     = 0x005ED240;   // thiscall RET 8 (self, int* x, int* y)
constexpr uintptr_t kVA_SetBubbleText     = 0x005F83D0;   // thiscall RET 8 (self, char* text, RECT* anchor)
constexpr uintptr_t kVA_BufferWriteL3     = 0x005DCEA0;   // thiscall RET 0x10 (self, str, x, y, len)

// DesignWin field offsets
constexpr size_t kOffPartBox     = 0xAAC;     // RECT[6], stride 0x10 (box3 reactor +0xADC, box4 SP1 +0xAEC, box5 SP2 +0xAFC)
constexpr size_t kOffBoxSpots    = 0x12764;   // Spot
constexpr size_t kOffPcx         = 0x13C6C;   // Buffer deswin.pcx 623x368
constexpr size_t kOffFaction     = 0x141F4;
constexpr size_t kOffChassis     = 0x141FC;
constexpr size_t kOffWeapon      = 0x14200;
constexpr size_t kOffArmor       = 0x14204;
constexpr size_t kOffFlags       = 0x14208;
constexpr size_t kOffSlot0       = 0x14218;
constexpr size_t kOffSlot1       = 0x1421C;
constexpr size_t kOffSp3Rect     = 0x14240;   // free scratch 0x14240..0x1426F; live scaled SP3 RECT
constexpr size_t kOffFontTitle   = 0x14568;   // Font: +0 leading, +0xC / +0x10 line-height fields

// ---- module state ---------------------------------------------------------------------------------------------
int  g_slot2 = -1;             // third ability index (0..28) or -1; keyed to the single DesignWin_g
int  g_execFaction = 0;        // abs([ebp+8]) captured at DesignWin_exec before build
bool g_inExec = false;         // DesignWin_build is running inside DesignWin_exec
bool g_buildCompact = false;   // the last DesignWin_build left the compact (Biomachinery) PCX plane
int  g_pickOverride = -1;      // >= 0 while DesignWin_pick_ability is serving the SP3 slot
char g_titleDigit[2] = { '2', '\0' };   // draw_abil2_box's title digit (patched operand at 0x435EB8)

// ---- engine function pointer types ----------------------------------------------------------------------------
using FHasTech        = int(__cdecl*)(int tech, int faction);
using FAbilityAllowed = int(__cdecl*)(int idx, int chassis, int weapon, int armor);
using FSpotInit       = void(__fastcall*)(void* self, void* edx, int count);
using FSpotAdd        = void(__fastcall*)(void* self, void* edx, int idx, int flag, int x, int y, int w, int h);
using FStringsGet     = char*(__fastcall*)(void* self, void* edx, const char* p);
using FLocalToScreen  = void(__fastcall*)(void* self, void* edx, int* x, int* y);
using FSetBubbleText  = void(__fastcall*)(void* self, void* edx, char* text, RECT* anchor);
using FBufferWriteL3  = void(__fastcall*)(void* self, void* edx, const char* str, int x, int y, int len);
using FOnClick        = void(__fastcall*)(void* self, void* edx, int x, int y);
using FOnHover        = void(__fastcall*)(void* self, void* edx, int x, int y);
using FPickAbility    = void(__fastcall*)(void* self, void* edx, int slot);
using FSetupVeh       = void(__fastcall*)(void* self, void* edx, int unit, int flag);
using FReset          = void(__fastcall*)(void* self, void* edx);
using FDrawAbil2      = void(__fastcall*)(void* self, void* edx, int a2);

FOnClick   g_origOnClick = nullptr;
FOnHover   g_origOnHover = nullptr;

int HasTech(int tech, int faction)
{
    return reinterpret_cast<FHasTech>(At(kVA_HasTech))(tech, faction);
}

bool HasBiomachinery(int faction)
{
    if (faction < 0) return false;
    return HasTech(ability3::kTechBiomachinery, faction) != 0;
}

int CapFor(int faction)
{
    if (HasTech(ability3::kTechBiomachinery, faction)) return 3;
    const int ruleTech = Rd<int>(kVA_RuleTwoAbilityTech);
    return HasTech(ruleTech, faction) ? 2 : 1;
}

int CurrentScale()
{
    const int g = Rd<int>(kVA_PopupScaleNum);
    return g <= 16 ? 16 : g;        // unpatched exe has 0 here: native layout
}

void RectToEngine(void* self, size_t off, const ability3::Rect& r)
{
    RECT& dst = Ref<RECT>(self, off);
    dst.left = r.l; dst.top = r.t; dst.right = r.r; dst.bottom = r.b;
}

bool PointInRect(const RECT& r, int x, int y)
{
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

// Preset buttons (0x438FBB..0x439039) rebuild only slots 0/1 and flags, leaving g_slot2 stale. Self-heal the
// three-slot view against the flags: consistent placement is preserved; otherwise all three slots are rebuilt
// ascending (a stale slot 2 drops to -1 when the flags only carry two bits).
void SyncSlot2(void* self)
{
    if (!self) return;
    const uint32_t flags = static_cast<uint32_t>(Ref<int>(self, kOffFlags));
    int slots[3] = { Ref<int>(self, kOffSlot0), Ref<int>(self, kOffSlot1), g_slot2 };
    ability3::SyncSlots(flags, slots);
    Ref<int>(self, kOffSlot0) = slots[0];
    Ref<int>(self, kOffSlot1) = slots[1];
    g_slot2 = slots[2];
}

// ---- validate / add / remove ----------------------------------------------------------------------------------
void __fastcall AbilValidateHook(void* self, void* /*edx*/)
{
    const int chassis = Ref<int>(self, kOffChassis);
    const BYTE* noAbil = At(kVA_ChassisNoAbility);
    if (noAbil[chassis * 0x90] != 0) {
        Ref<int>(self, kOffFlags) = 0;
        Ref<int>(self, kOffSlot0) = -1;
        Ref<int>(self, kOffSlot1) = -1;
        g_slot2 = -1;
        return;
    }
    const int faction = Ref<int>(self, kOffFaction);
    const int weapon  = Ref<int>(self, kOffWeapon);
    const int armor   = Ref<int>(self, kOffArmor);
    const int cap     = CapFor(faction);
    uint32_t flags    = static_cast<uint32_t>(Ref<int>(self, kOffFlags));
    flags = ability3::ValidateFlags(flags, cap, [&](int idx) {
        return reinterpret_cast<FAbilityAllowed>(At(kVA_AbilityAllowed))(idx, chassis, weapon, armor) != 0;
    });
    Ref<int>(self, kOffFlags) = static_cast<int>(flags);

    int slots[3] = { Ref<int>(self, kOffSlot0), Ref<int>(self, kOffSlot1), g_slot2 };
    ability3::SyncSlots(flags, slots);
    Ref<int>(self, kOffSlot0) = slots[0];
    Ref<int>(self, kOffSlot1) = slots[1];
    g_slot2 = slots[2];
}

void __fastcall AbilAddHook(void* self, void* edx, unsigned bit);
void __fastcall AbilAddHook(void* self, void* edx, unsigned bit)
{
    AbilValidateHook(self, edx);
    if ((Rd<uint32_t>(kVA_GamePreferences) & 0x4000u) == 0) return;

    const int faction = Ref<int>(self, kOffFaction);
    const int idx = ability3::IdxFromBit(bit);
    if (idx < 0 || idx >= ability3::kAbilities) return;

    const int16_t preq = *reinterpret_cast<const int16_t*>(At(kVA_AbilityTable + static_cast<uintptr_t>(idx) * 0x1C + 0x18));
    if (!HasTech(preq, faction)) return;

    const int chassis = Ref<int>(self, kOffChassis);
    const int weapon  = Ref<int>(self, kOffWeapon);
    const int armor   = Ref<int>(self, kOffArmor);
    if (reinterpret_cast<FAbilityAllowed>(At(kVA_AbilityAllowed))(idx, chassis, weapon, armor) == 0) return;

    uint32_t flags = static_cast<uint32_t>(Ref<int>(self, kOffFlags));
    if (!ability3::CanAdd(flags, CapFor(faction))) return;

    // The faction's intrinsic-ability table blocks an ability it already grants (vanilla 0x439DFB..0x439E43).
    const int current = Rd<int>(kVA_CurrentPlayer);
    const int32_t* a = reinterpret_cast<const int32_t*>(At(kVA_FactionIntrinA));
    const int32_t* b = reinterpret_cast<const int32_t*>(At(kVA_FactionIntrinB));
    const int base = current * 0x167;            // 0x59C bytes / 4
    for (int i = 0; i < 0x29; ++i) {
        if (a[base + i] == 0xF && b[base + i] == idx) return;
    }

    flags |= bit;
    Ref<int>(self, kOffFlags) = static_cast<int>(flags);
    int slots[3];
    ability3::RebuildSlots(flags, slots);
    Ref<int>(self, kOffSlot0) = slots[0];
    Ref<int>(self, kOffSlot1) = slots[1];
    g_slot2 = slots[2];
}

void __fastcall AbilRemoveHook(void* self, void* /*edx*/, unsigned bit)
{
    uint32_t flags = static_cast<uint32_t>(Ref<int>(self, kOffFlags));
    if ((flags & bit) == 0) return;
    flags &= ~bit;
    Ref<int>(self, kOffFlags) = static_cast<int>(flags);
    int slots[3];
    ability3::RebuildSlots(flags, slots);
    Ref<int>(self, kOffSlot0) = slots[0];
    Ref<int>(self, kOffSlot1) = slots[1];
    g_slot2 = slots[2];
}

// ---- pick_ability (slot 2 via override) -----------------------------------------------------------------------
int __cdecl PickEnterC(void* self, int slot)
{
    SyncSlot2(self);
    if (slot == 2) {
        // Unlocked: run the original with slot 0 so its store never touches the name at +0x14220.
        // Locked: no override/bypass is armed; leave slot 2 (PickStoreC rejects the store).
        if (self && HasBiomachinery(Ref<int>(self, kOffFaction))) {
            g_pickOverride = 2;
            return 0;
        }
        g_pickOverride = -1;
        return 2;
    }
    g_pickOverride = -1;
    return slot;
}

int __cdecl PickDupC(void* self, int curIdx, int slot)
{
    SyncSlot2(self);
    const bool bio = self && HasBiomachinery(Ref<int>(self, kOffFaction));
    const int slots[3] = { Ref<int>(self, kOffSlot0), Ref<int>(self, kOffSlot1),
                           bio ? g_slot2 : ability3::kNoSlot };
    return ability3::IsDuplicate(slots, slot, curIdx) ? 1 : 0;
}

void __cdecl PickStoreC(void* self, int slot, int result)
{
    if (!self) {
        g_pickOverride = -1;
        return;
    }
    SyncSlot2(self);
    const bool bio = HasBiomachinery(Ref<int>(self, kOffFaction));
    if (slot < 0 || slot >= ability3::kSlots) slot = 0;
    if (slot == 2 && !bio) {
        // A locked slot 2 must never be writable, even if an override leaked in.
        g_pickOverride = -1;
        return;
    }
    if (slot == 0) Ref<int>(self, kOffSlot0) = result;
    else if (slot == 1) Ref<int>(self, kOffSlot1) = result;
    else g_slot2 = result;
    const int slots[3] = { Ref<int>(self, kOffSlot0), Ref<int>(self, kOffSlot1),
                           bio ? g_slot2 : ability3::kNoSlot };
    Ref<int>(self, kOffFlags) = static_cast<int>(ability3::FlagsFromSlots(slots));
    if (!bio) g_slot2 = ability3::kNoSlot;
    g_pickOverride = -1;
}

BYTE* g_resumePickEntry = nullptr;
BYTE* g_resumePickDup   = nullptr;
BYTE* g_resumePickStore = nullptr;

// Entry: ecx = self, [esp+4] = slot. Calls PickEnterC, writes the adjusted slot back, then replays the SEH prologue.
__declspec(naked) void PickAbilityEntry()
{
    __asm {
        pushad
        mov  eax, dword ptr [esp + 36]      // original slot argument (past pushad's 32 bytes)
        push eax
        push ecx
        call PickEnterC
        add  esp, 8
        mov  dword ptr [esp + 36], eax
        popad
        push ebp
        mov  ebp, esp
        mov  eax, dword ptr fs:[0]
        jmp  dword ptr [g_resumePickEntry]
    }
}

// Duplicate loop at 0x43AFB9: edx must be 1 if the current ability index already sits in another slot.
__declspec(naked) void PickDupStub()
{
    __asm {
        pushad
        mov  eax, dword ptr [g_pickOverride]
        test eax, eax
        jns  have_slot
        mov  eax, dword ptr [ebp + 8]
    have_slot:
        push eax
        push dword ptr [ebp - 0x14]
        push esi
        call PickDupC
        add  esp, 12
        mov  dword ptr [esp + 20], eax      // saved edx in the pushad frame (EAX 28, ECX 24, EDX 20)
        popad
        jmp  dword ptr [g_resumePickDup]
    }
}

// Result store at 0x43BAE3: store the clamped result in the edited slot and rebuild all three flags bits.
__declspec(naked) void PickStoreStub()
{
    __asm {
        pushad
        mov  eax, dword ptr [g_pickOverride]
        test eax, eax
        jns  have_slot
        mov  eax, dword ptr [ebp + 8]
    have_slot:
        mov  edx, dword ptr [esp + 28]      // saved original eax = popup result
        cmp  edx, 0x1D
        jl   no_clamp
        or   edx, -1
    no_clamp:
        push edx
        push eax
        push esi
        call PickStoreC
        add  esp, 12
        popad
        jmp  dword ptr [g_resumePickStore]
    }
}

// ---- setup_veh / reset wrappers -------------------------------------------------------------------------------
BYTE* g_resumeSetupVeh = nullptr;
BYTE* g_resumeReset    = nullptr;

__declspec(naked) void SetupVehTrampoline()
{
    __asm {
        push ebp
        mov  ebp, esp
        sub  esp, 0x54
        jmp  dword ptr [g_resumeSetupVeh]
    }
}

__declspec(naked) void ResetTrampoline()
{
    __asm {
        push ebx
        push esi
        mov  esi, ecx
        push edi
        jmp  dword ptr [g_resumeReset]
    }
}

void __fastcall SetupVehHook(void* self, void* edx, int unit, int flag)
{
    reinterpret_cast<FSetupVeh>(&SetupVehTrampoline)(self, edx, unit, flag);
    const int faction = Ref<int>(self, kOffFaction);
    g_slot2 = HasBiomachinery(faction)
        ? ability3::ThirdBit(static_cast<uint32_t>(Ref<int>(self, kOffFlags)))
        : ability3::kNoSlot;
}

void __fastcall ResetHook(void* self, void* edx)
{
    reinterpret_cast<FReset>(&ResetTrampoline)(self, edx);
    g_slot2 = -1;
}

// ---- draw_abil2_box wrapper (draws SP2 then SP3) --------------------------------------------------------------
BYTE* g_resumeDrawAbil2 = nullptr;

__declspec(naked) void DrawAbil2Trampoline()
{
    __asm {
        push ebp
        mov  ebp, esp
        sub  esp, 0x20
        jmp  dword ptr [g_resumeDrawAbil2]
    }
}

void __fastcall DrawAbil2Hook(void* self, void* edx, int a2)
{
    FDrawAbil2 tramp = reinterpret_cast<FDrawAbil2>(&DrawAbil2Trampoline);
    const bool bio = HasBiomachinery(Ref<int>(self, kOffFaction));
    if (bio) SyncSlot2(self);                                         // heal before saving slot1/rect
    const RECT savedRect = Ref<RECT>(self, kOffPartBox + 5 * 0x10);   // +0xAFC (SP2)
    const int  savedSlot = Ref<int>(self, kOffSlot1);
    tramp(self, edx, a2);                                             // SP2
    if (!bio) return;

    const RECT sp3 = Ref<RECT>(self, kOffSp3Rect);
    Ref<RECT>(self, kOffPartBox + 5 * 0x10) = sp3;
    Ref<int>(self, kOffSlot1) = g_slot2;
    g_titleDigit[0] = '3';
    tramp(self, edx, a2);                                             // SP3
    g_titleDigit[0] = '2';
    Ref<RECT>(self, kOffPartBox + 5 * 0x10) = savedRect;
    Ref<int>(self, kOffSlot1) = savedSlot;
}

// ---- draw_unit_preview SP3 line -------------------------------------------------------------------------------
BYTE* g_resumePreviewEpi = nullptr;

int __cdecl PreviewSp3C(void* buf, int x, int y)
{
    // At 0x437990 ESI no longer holds DesignWin self (draw_unit_preview overwrote it with abil_slot[1] at
    // 0x4378D2), so take the single DesignWin_g global instead. EBX is the canvas, [ebp-4] is x, EDI is y.
    void* self = At(kVA_DesignWin);
    if (!self || !buf || !HasBiomachinery(Ref<int>(self, kOffFaction))) return 0;
    SyncSlot2(self);
    const BYTE* font = static_cast<const BYTE*>(self) + kOffFontTitle;
    const int leading = *reinterpret_cast<const int*>(font);
    const int pitch = leading >= 0
        ? *reinterpret_cast<const int*>(font + 0x10) + leading
        : *reinterpret_cast<const int*>(font + 0xC);

    char text[128];
    lstrcpyA(text, "{SP3:} ");
    if (g_slot2 >= 0 && g_slot2 < ability3::kAbilities) {
        const char* raw = *reinterpret_cast<char* const*>(At(kVA_AbilityTable + static_cast<uintptr_t>(g_slot2) * 0x1C));
        char* name = raw ? reinterpret_cast<FStringsGet>(At(kVA_StringsGet))(At(kVA_TextTable), nullptr, raw) : nullptr;
        if (name) {
            const int len = lstrlenA(text);
            lstrcpynA(text + len, name, static_cast<int>(sizeof text) - len);
        } else {
            lstrcatA(text, "-");
        }
    } else {
        lstrcatA(text, "-");
    }
    const int len = lstrlenA(text);
    reinterpret_cast<FBufferWriteL3>(At(kVA_BufferWriteL3))(buf, nullptr, text, x, y + pitch, len);
    return 1;
}

__declspec(naked) void PreviewEpilogueStub()
{
    __asm {
        pushad
        push edi                    // y
        push dword ptr [ebp - 4]    // x
        push ebx                    // canvas
        call PreviewSp3C
        add  esp, 12
        popad
        pop  edi
        pop  esi
        pop  ebx
        mov  esp, ebp
        jmp  dword ptr [g_resumePreviewEpi]
    }
}

// ---- on_click / on_hover SP3 hit target ------------------------------------------------------------------------
void ShowSp3Bubble(void* self, int x, int y)
{
    const BYTE* labelsPtr = *reinterpret_cast<const BYTE* const*>(At(kVA_TextLabels));
    const char* raw = labelsPtr
        ? *reinterpret_cast<const char* const*>(labelsPtr + 0xCE4)   // labels[825]
        : nullptr;
    char* text = raw ? reinterpret_cast<FStringsGet>(At(kVA_StringsGet))(At(kVA_TextTable), nullptr, raw) : nullptr;
    int sx = x, sy = y;
    reinterpret_cast<FLocalToScreen>(At(kVA_LocalToScreen))(self, nullptr, &sx, &sy);
    RECT anchor = { sx, sy, sx, sy };
    reinterpret_cast<FSetBubbleText>(At(kVA_SetBubbleText))(self, nullptr, text, &anchor);
}

using FTutorialDismiss = void(__fastcall*)(void* self, void* edx);
void DismissTutorial()
{
    // Original on_click 0x439960 / on_hover 0x439700 call 0x4BDDE0(ecx = TutWin) before Spot_check.
    reinterpret_cast<FTutorialDismiss>(At(kVA_TutorialDismiss))(At(kVA_TutWin), nullptr);
}

void __fastcall OnClickHook(void* self, void* edx, int x, int y)
{
    if (self && HasBiomachinery(Ref<int>(self, kOffFaction)) &&
        PointInRect(Ref<RECT>(self, kOffSp3Rect), x, y)) {
        DismissTutorial();
        reinterpret_cast<FPickAbility>(At(kVA_PickAbility))(self, nullptr, 2);
        g_pickOverride = -1;
        return;
    }
    g_origOnClick(self, edx, x, y);
}

void __fastcall OnHoverHook(void* self, void* edx, int x, int y)
{
    if (self && HasBiomachinery(Ref<int>(self, kOffFaction)) &&
        PointInRect(Ref<RECT>(self, kOffSp3Rect), x, y)) {
        DismissTutorial();
        ShowSp3Bubble(self, x, y);
        return;
    }
    g_origOnHover(self, edx, x, y);
}

// ---- exec / build hooks (backdrop plane + live layout + spots) ------------------------------------------------
BYTE* g_resumeExecBefore = nullptr;
BYTE* g_resumeExecAfter  = nullptr;
BYTE* g_resumeBuildPcx   = nullptr;

int __cdecl ExecEnterC(void* self, int rawFaction, int mode)
{
    (void)self;
    g_execFaction = rawFaction < 0 ? -rawFaction : rawFaction;
    g_inExec = true;
    // DesignWin_exec skips DesignWin_build when g_DesignWin_mode == 2 (0x43E9DB). If the compact state changed
    // since the last build (Biomachinery gained/lost), force a build so the PCX plane and layout match.
    const bool active = HasBiomachinery(g_execFaction);
    if (mode == 2 && active != g_buildCompact) return 0;
    return mode;
}

void __cdecl BuildAfterPcxC(void* self)
{
    const bool active = g_inExec && HasBiomachinery(g_execFaction);
    g_buildCompact = active;          // track even a startup build (g_inExec false -> false)
    if (!active) return;
    BYTE* pcx = static_cast<BYTE*>(self) + kOffPcx;
    const int w = *reinterpret_cast<const int*>(pcx + 0x80);
    int h = *reinterpret_cast<const int*>(pcx + 0x84);
    if (h < 0) h = -h;
    BYTE* data = *reinterpret_cast<BYTE**>(pcx + 0x54);
    if (!data || w != ability3::kPcxW || h != ability3::kPcxH) return;
    int pitch = *reinterpret_cast<const int*>(pcx + 0x4A8);
    if (pitch < w || pitch > w + 8) pitch = (w + 3) & ~3;
    for (int y = ability3::kPcxY0; y <= ability3::kPcxY1; ++y) {
        BYTE* row = data + y * pitch;
        for (int x = ability3::kPcxX0; x <= ability3::kPcxX1; ++x) row[x] = ability3::Sp3BackdropPixel(y, x);
    }
}

void ApplyLayout(void* self, int g)
{
    const ability3::Sp3Layout L = ability3::Layout(g);
    RectToEngine(self, kOffPartBox + 3 * 0x10, L.reactor);
    RectToEngine(self, kOffPartBox + 4 * 0x10, L.sp1);
    RectToEngine(self, kOffPartBox + 5 * 0x10, L.sp2);
    RectToEngine(self, kOffSp3Rect, L.sp3);

    void* spots = static_cast<BYTE*>(self) + kOffBoxSpots;
    reinterpret_cast<FSpotInit>(At(kVA_SpotInit))(spots, nullptr, 7);
    auto addSpot = [&](int i, const RECT& r) {
        reinterpret_cast<FSpotAdd>(At(kVA_SpotAdd))(spots, nullptr, i, i, r.left, r.top,
                                                     r.right - r.left, r.bottom - r.top);
    };
    for (int i = 0; i < 6; ++i) addSpot(i, Ref<RECT>(self, kOffPartBox + static_cast<size_t>(i) * 0x10));
    const RECT sp3 = { L.sp3.l, L.sp3.t, L.sp3.r, L.sp3.b };
    addSpot(6, sp3);
}

void __cdecl ExecAfterBuildC(void* self, int rawFaction)
{
    (void)rawFaction;
    const bool active = g_inExec && HasBiomachinery(g_execFaction);
    g_inExec = false;
    if (!active) return;
    ApplyLayout(self, CurrentScale());
}

__declspec(naked) void ExecBeforeBuildStub()
{
    __asm {
        pushad
        push dword ptr [esp + 28]       // saved eax = g_DesignWin_mode
        push dword ptr [ebp + 8]        // raw faction argument
        push esi                        // self
        call ExecEnterC
        add  esp, 12
        mov  dword ptr [esp + 28], eax  // write adjusted mode back into the saved eax slot
        popad
        xor  edi, edi
        cmp  eax, 2
        jmp  dword ptr [g_resumeExecBefore]
    }
}

__declspec(naked) void ExecAfterBuildStub()
{
    __asm {
        pushad
        push dword ptr [ebp + 8]
        push esi
        call ExecAfterBuildC
        add  esp, 8
        popad
        mov  ebx, dword ptr [ebp + 0xC]
        mov  ecx, dword ptr [ebp + 8]
        jmp  dword ptr [g_resumeExecAfter]
    }
}

__declspec(naked) void BuildAfterPcxStub()
{
    __asm {
        pushad
        push esi
        call BuildAfterPcxC
        add  esp, 4
        popad
        mov  ecx, 0x9156B0
        jmp  dword ptr [g_resumeBuildPcx]
    }
}

// ---- installation helpers --------------------------------------------------------------------------------------
bool WriteBytes(BYTE* p, const void* bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    std::memcpy(p, bytes, n);
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    return std::memcmp(p, bytes, n) == 0;
}

// Every patch site is recorded with its original bytes first; all writes are attempted (no short-circuit)
// and any failure restores every original, so a partial install can never be left active.
struct PatchSite {
    uintptr_t va;
    BYTE orig[16];
    BYTE code[16];
    size_t n;
};

void SavePatch(PatchSite& p, uintptr_t va, size_t n)
{
    p.va = va;
    p.n = n;
    std::memset(p.orig, 0, sizeof p.orig);
    std::memset(p.code, 0, sizeof p.code);
    std::memcpy(p.orig, At(va), n);
}

bool MakeJmpPatch(PatchSite& p, void* target)
{
    if (p.n < 5 || p.n > 16) return false;
    BYTE* site = At(p.va);
    p.code[0] = 0xE9;
    const int32_t rel = static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(target) - (reinterpret_cast<uintptr_t>(site) + 5));
    std::memcpy(p.code + 1, &rel, 4);
    for (size_t i = 5; i < p.n; ++i) p.code[i] = 0x90;
    return true;
}

bool MakeDataPatch(PatchSite& p, const void* bytes, size_t n)
{
    if (n != p.n || n > sizeof p.code) return false;
    std::memcpy(p.code, bytes, n);
    return true;
}

bool Matches(uintptr_t va, const void* bytes, size_t n)
{
    return std::memcmp(At(va), bytes, n) == 0;
}

template <size_t N>
bool Matches(uintptr_t va, const BYTE (&bytes)[N]) { return Matches(va, bytes, N); }

// Pristine byte checks
const BYTE kExpectValidate[9] = { 0x57, 0x8B, 0xF9, 0x8B, 0x87, 0xFC, 0x41, 0x01, 0x00 };
const BYTE kExpectAdd[5]      = { 0x55, 0x8B, 0xEC, 0x51, 0x53 };
const BYTE kExpectRemove[6]   = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08 };
const BYTE kExpectPickEntry[9] = { 0x55, 0x8B, 0xEC, 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00 };
const BYTE kExpectPickDup[10]  = { 0x33, 0xD2, 0x33, 0xC0, 0x8D, 0x8E, 0x18, 0x42, 0x01, 0x00 };
const BYTE kExpectPickStore[10] = { 0x8B, 0x55, 0x08, 0x89, 0x84, 0x96, 0x18, 0x42, 0x01, 0x00 };
const BYTE kExpectSetupVeh[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x54 };
const BYTE kExpectReset[5]    = { 0x53, 0x56, 0x8B, 0xF1, 0x57 };
const BYTE kExpectDrawAbil2[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x20 };
const BYTE kExpectTitlePush[5] = { 0x68, 0x60, 0x35, 0x68, 0x00 };   // push 0x683560 ("2")
const BYTE kExpectOnClick[6]  = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08 };
const BYTE kExpectOnHover[6]  = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x18 };
const BYTE kExpectPreviewEpi[5] = { 0x5F, 0x5E, 0x5B, 0x8B, 0xE5 };
const BYTE kExpectExecBefore[5] = { 0x33, 0xFF, 0x83, 0xF8, 0x02 };
const BYTE kExpectExecAfter[6]  = { 0x8B, 0x5D, 0x0C, 0x8B, 0x4D, 0x08 };
const BYTE kExpectBuildPcx[5]   = { 0xB9, 0xB0, 0x56, 0x91, 0x00 };

} // namespace

void InstallAbility3()
{
    const uintptr_t vtClick = Rd<uintptr_t>(kVA_VtblOnClick);
    const uintptr_t vtHover = Rd<uintptr_t>(kVA_VtblOnHover);
    const bool ok =
        Matches(0x439C00, kExpectValidate) && Matches(0x439D30, kExpectAdd) &&
        Matches(0x439EB0, kExpectRemove) && Matches(0x43AC70, kExpectPickEntry) &&
        Matches(0x43AFB9, kExpectPickDup) && Matches(0x43BAE3, kExpectPickStore) &&
        Matches(0x43E490, kExpectSetupVeh) && Matches(0x43C1A0, kExpectReset) &&
        Matches(0x435DE0, kExpectDrawAbil2) && Matches(0x435EB7, kExpectTitlePush) &&
        Matches(0x439960, kExpectOnClick) && Matches(0x439700, kExpectOnHover) &&
        Matches(0x437990, kExpectPreviewEpi) && Matches(0x43E9D3, kExpectExecBefore) &&
        Matches(0x43E9E4, kExpectExecAfter) && Matches(0x43C6AF, kExpectBuildPcx) &&
        vtClick == kVA_OnClick && vtHover == kVA_OnHover &&
        std::memcmp(At(0x683560), "2\0", 2) == 0;
    if (!ok) {
        UimodLog("[uimod] ability3: unexpected bytes at a Design Workshop site -> third special-ability slot NOT "
                 "installed\n");
        return;
    }

    // Resume addresses for the replayed prologues/sites.
    g_resumePickEntry = At(0x43AC79);
    g_resumePickDup   = At(0x43AFDD);
    g_resumePickStore = At(0x43BB1B);
    g_resumeSetupVeh  = At(0x43E496);
    g_resumeReset     = At(0x43C1A5);
    g_resumeDrawAbil2 = At(0x435DE6);
    g_resumePreviewEpi = At(0x437995);
    g_resumeExecBefore = At(0x43E9D8);
    g_resumeExecAfter  = At(0x43E9EA);
    g_resumeBuildPcx   = At(0x43C6B4);
    g_origOnClick = reinterpret_cast<FOnClick>(vtClick);
    g_origOnHover = reinterpret_cast<FOnHover>(vtHover);

    // Build the full patch table and save every original byte before any write.
    PatchSite patches[16];
    size_t count = 0;
    bool prepared = true;
    auto addJmp = [&](uintptr_t va, void* target, size_t n) {
        PatchSite& p = patches[count++];
        SavePatch(p, va, n);
        if (!MakeJmpPatch(p, target)) prepared = false;
    };
    auto addData = [&](uintptr_t va, const void* bytes, size_t n) {
        PatchSite& p = patches[count++];
        SavePatch(p, va, n);
        if (!MakeDataPatch(p, bytes, n)) prepared = false;
    };

    addJmp(0x439C00, &AbilValidateHook, sizeof kExpectValidate);
    addJmp(0x439D30, &AbilAddHook, sizeof kExpectAdd);
    addJmp(0x439EB0, &AbilRemoveHook, sizeof kExpectRemove);
    addJmp(0x43AC70, &PickAbilityEntry, sizeof kExpectPickEntry);
    addJmp(0x43AFB9, &PickDupStub, sizeof kExpectPickDup);
    addJmp(0x43BAE3, &PickStoreStub, sizeof kExpectPickStore);
    addJmp(0x43E490, &SetupVehHook, sizeof kExpectSetupVeh);
    addJmp(0x43C1A0, &ResetHook, sizeof kExpectReset);
    addJmp(0x435DE0, &DrawAbil2Hook, sizeof kExpectDrawAbil2);
    addJmp(0x437990, &PreviewEpilogueStub, sizeof kExpectPreviewEpi);
    addJmp(0x43E9D3, &ExecBeforeBuildStub, sizeof kExpectExecBefore);
    addJmp(0x43E9E4, &ExecAfterBuildStub, sizeof kExpectExecAfter);
    addJmp(0x43C6AF, &BuildAfterPcxStub, sizeof kExpectBuildPcx);
    // Retarget draw_abil2_box's title digit push (0x435EB7: 68 60 35 68 00) to our mutable "2"/"3" buffer.
    const uintptr_t digitPtr = reinterpret_cast<uintptr_t>(g_titleDigit);
    addData(0x435EB8, &digitPtr, sizeof digitPtr);
    // Vtable slots for the SP3 hit target (on_click +0x4C, on_hover +0x58).
    const uintptr_t clickHook = reinterpret_cast<uintptr_t>(&OnClickHook);
    const uintptr_t hoverHook = reinterpret_cast<uintptr_t>(&OnHoverHook);
    addData(kVA_VtblOnClick, &clickHook, sizeof clickHook);
    addData(kVA_VtblOnHover, &hoverHook, sizeof hoverHook);

    if (!prepared) {
        UimodLog("[uimod] ability3: could not prepare a patch -> third special-ability slot NOT installed\n");
        return;
    }

    // Apply every write without short-circuit; on any failure restore all originals.
    bool wrote = true;
    for (size_t i = 0; i < count; ++i) {
        if (!WriteBytes(At(patches[i].va), patches[i].code, patches[i].n)) wrote = false;
    }
    if (!wrote) {
        bool restored = true;
        for (size_t i = 0; i < count; ++i) {
            if (!WriteBytes(At(patches[i].va), patches[i].orig, patches[i].n)) restored = false;
        }
        g_origOnClick = nullptr;
        g_origOnHover = nullptr;
        UimodLog(restored
            ? "[uimod] ability3: a write failed -> third special-ability slot NOT installed (originals restored)\n"
            : "[uimod] ability3: a write failed -> third special-ability slot NOT installed (ROLLBACK FAILED)\n");
        return;
    }
    UimodLog("[uimod] ability3: installed (third special-ability slot after Biomachinery, human Design Workshop; "
             "16 sites, 2 vtable slots)\n");
}
