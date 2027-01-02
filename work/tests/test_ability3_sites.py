"""uimod ability3.cpp / ability3_core.h -- the Design Workshop's third special-ability slot (Biomachinery, TECH51).

Pinned here:
  1. every pristine byte check, prologue, vtable slot and resume address the DLL relies on;
  2. the pure core (cap rules, ascending slot rebuild, consistent-placement self-heal, duplicate check,
     validate filter, flags-from-slots, layout and PCX backdrop pixels);
  3. the C++ layout mirror of scaling_laws.dw_sp3_layout(g) across g 0..40;
  4. init.cpp wiring, vcxproj includes, and no Thinker dependency/overlap;
  5. the Design Workshop-only scope (no AI/Thinker design generation edits).
"""
from __future__ import annotations

import pathlib
import re
import struct
import subprocess
import sys

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))

import config  # noqa: E402
import cpp_harness  # noqa: E402
import pefile  # noqa: E402

BAK = config.terranx_bak(required=False)
pytestmark = pytest.mark.skipif(not BAK or not pathlib.Path(BAK).exists(), reason="pristine exe not available")

UIMOD = ROOT.parent / "src" / "uimod" / "src"
SRC = (UIMOD / "ability3.cpp").read_text(encoding="utf-8")
CORE = (UIMOD / "ability3_core.h").read_text(encoding="utf-8")
HDR = (UIMOD / "ability3.h").read_text(encoding="utf-8")
INIT = (UIMOD / "init.cpp").read_text(encoding="utf-8")
VCXPROJ = (ROOT.parent / "src" / "uimod" / "uimod.vcxproj").read_text(encoding="utf-8")
SCALING = (ROOT / "scripts" / "scaling_laws.py").read_text(encoding="utf-8")

# site VA -> (array name in ability3.cpp, patched/checked byte length)
SITES = {
    0x439C00: ("kExpectValidate", 9),
    0x439D30: ("kExpectAdd", 5),
    0x439EB0: ("kExpectRemove", 6),
    0x43AC70: ("kExpectPickEntry", 9),
    0x43AFB9: ("kExpectPickDup", 10),
    0x43BAE3: ("kExpectPickStore", 10),
    0x43E490: ("kExpectSetupVeh", 6),
    0x43C1A0: ("kExpectReset", 5),
    0x435DE0: ("kExpectDrawAbil2", 6),
    0x435EB7: ("kExpectTitlePush", 5),
    0x439960: ("kExpectOnClick", 6),
    0x439700: ("kExpectOnHover", 6),
    0x437990: ("kExpectPreviewEpi", 5),
    0x43E9D3: ("kExpectExecBefore", 5),
    0x43E9E4: ("kExpectExecAfter", 6),
    0x43C6AF: ("kExpectBuildPcx", 5),
}

# resume global -> (VA, bytes that must start there)
RESUMES = {
    "g_resumePickEntry": (0x43AC79, bytes.fromhex("6A FF")),
    "g_resumePickDup": (0x43AFDD, bytes.fromhex("85 D2")),
    "g_resumePickStore": (0x43BB1B, bytes.fromhex("6A 00")),
    "g_resumeSetupVeh": (0x43E496, bytes.fromhex("8B 45 08")),
    "g_resumeReset": (0x43C1A5, bytes.fromhex("BB 19 00 00 00")),
    "g_resumeDrawAbil2": (0x435DE6, bytes.fromhex("53 56 57")),
    "g_resumePreviewEpi": (0x437995, bytes.fromhex("5D C2 04 00")),
    "g_resumeExecBefore": (0x43E9D8, bytes.fromhex("89 7D FC")),
    "g_resumeExecAfter": (0x43E9EA, bytes.fromhex("33 C0")),
    "g_resumeBuildPcx": (0x43C6B4, bytes.fromhex("85 C9")),
}


@pytest.fixture(scope="module")
def pe():
    return pefile.PE(str(BAK), fast_load=True)


def rd(pe, va, n):
    return pe.get_data(va - pe.OPTIONAL_HEADER.ImageBase, n)


def u32(pe, va):
    return struct.unpack("<I", rd(pe, va, 4))[0]


def _array(name: str) -> bytes:
    m = re.search(rf"const BYTE {name}\[[^\]]*\]\s*=\s*\{{(.*?)\}};", SRC, re.S)
    if not m:
        m = re.search(rf"const BYTE {name}\[[^\]]*\]\s*=\s*\{{(.*?)\}};", SRC, re.S)
    assert m, name
    return bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", m.group(1)))


# ---------------------------------------------------------------------------------------------- 1. sites
def test_checked_bytes_are_the_pristine_exe(pe):
    for va, (name, n) in SITES.items():
        arr = _array(name)
        assert len(arr) == n, name
        assert arr == rd(pe, va, n), (name, hex(va))
    # the title digit literal is "2\0"
    assert rd(pe, 0x683560, 2) == b"2\0"


def test_vtable_slots_hold_the_wrapped_handlers(pe):
    assert u32(pe, 0x66B194) == 0x439960
    assert u32(pe, 0x66B1A0) == 0x439700
    assert u32(pe, 0x66B148 + 0x4C) == 0x439960
    assert u32(pe, 0x66B148 + 0x58) == 0x439700
    assert "kVA_VtblOnClick       = 0x0066B194" in SRC
    assert "kVA_VtblOnHover       = 0x0066B1A0" in SRC
    assert "vtClick == kVA_OnClick && vtHover == kVA_OnHover" in SRC


def test_resume_addresses_are_instruction_boundaries_and_match_source(pe):
    for name, (va, want) in RESUMES.items():
        assert re.search(rf"{name}\s*=\s*At\(0x{va:X}\)", SRC), name
        assert rd(pe, va, len(want)) == want, (name, hex(va))
    # the explicit bug guard: 0x43E9E4's two 3-byte movs end at 0x43E9EA (not 0x43E9E9)
    assert "g_resumeExecAfter  = At(0x43E9EA)" in SRC
    # pushad frame offsets (EAX +28, ECX +24, EDX +20, EBX +16, ESP +12, EBP +8, ESI +4, EDI +0)
    assert "mov  dword ptr [esp + 20], eax" in SRC       # PickDupStub -> saved EDX (result)
    assert "mov  edx, dword ptr [esp + 28]" in SRC       # PickStoreStub <- saved EAX (result)
    assert "mov  eax, dword ptr [esp + 36]" in SRC       # PickAbilityEntry <- original slot arg


def test_source_constants_are_the_measured_addresses():
    for needle in (
        "kVA_HasTech           = 0x005B9F20",
        "kVA_AbilityAllowed    = 0x00584B50",
        "kVA_AbilityTable      = 0x009AB538",
        "kVA_RuleTwoAbilityTech = 0x00949780",
        "kVA_CurrentPlayer     = 0x00939284",
        "kVA_GamePreferences   = 0x009A6490",
        "kVA_FactionIntrinA    = 0x00946F60",
        "kVA_FactionIntrinB    = 0x00946F80",
        "kVA_ChassisNoAbility  = 0x0094A37D",
        "kVA_PopupScaleNum     = 0x00668740",
        "kVA_DesignWin         = 0x0071F2B0",
        "kVA_TutWin            = 0x008C6E68",
        "kVA_TutorialDismiss   = 0x004BDDE0",
        "kVA_OnClick           = 0x00439960",
        "kVA_OnHover           = 0x00439700",
        "kVA_PickAbility       = 0x0043AC70",
        "kVA_SpotInit          = 0x005FA8A0",
        "kVA_SpotAdd           = 0x005FA960",
        "kVA_StringsGet        = 0x006169A0",
        "kVA_TextTable         = 0x009B90D8",
        "kVA_TextLabels        = 0x009B90F8",
        "kVA_LocalToScreen     = 0x005ED240",
        "kVA_SetBubbleText     = 0x005F83D0",
        "kVA_BufferWriteL3     = 0x005DCEA0",
        "kOffPartBox     = 0xAAC",
        "kOffBoxSpots    = 0x12764",
        "kOffPcx         = 0x13C6C",
        "kOffFaction     = 0x141F4",
        "kOffChassis     = 0x141FC",
        "kOffWeapon      = 0x14200",
        "kOffArmor       = 0x14204",
        "kOffFlags       = 0x14208",
        "kOffSlot0       = 0x14218",
        "kOffSlot1       = 0x1421C",
        "kOffSp3Rect     = 0x14240",
        "kOffFontTitle   = 0x14568",
    ):
        assert needle in SRC, needle
    # design rules encoded in the core
    assert "kTechBiomachinery = 51" in CORE
    assert "kAbilities = 29" in CORE
    assert "kSlots = 3" in CORE


def _fn(name: str) -> str:
    """Body of a C/C++ function defined in ability3.cpp (up to its closing brace at column 0)."""
    m = re.search(rf"^{re.escape(name)}\([^\n]*\n\{{(.*?)\n\}}", SRC, re.M | re.S)
    assert m, name
    return m.group(1)


def test_preview_sp3_uses_designwin_global_not_esi():
    # At 0x437990 ESI is abil_slot[1] (overwritten at 0x4378D2), not DesignWin self.
    body = _fn("int __cdecl PreviewSp3C")
    assert "At(kVA_DesignWin)" in body
    assert "PreviewSp3C(void* buf, int x, int y)" in SRC
    stub = re.search(r"__declspec\(naked\) void PreviewEpilogueStub\(\).*?\n\}", SRC, re.S).group(0)
    assert "push esi" not in stub
    assert "push ebx" in stub and "push edi" in stub and "push dword ptr [ebp - 4]" in stub
    assert "add  esp, 12" in stub


def test_setup_veh_slot2_requires_biomachinery():
    body = _fn("void __fastcall SetupVehHook")
    assert re.search(r"g_slot2\s*=\s*HasBiomachinery\([^)]*\)\s*\?\s*ability3::ThirdBit\([^;]*\)\s*:\s*"
                     r"(ability3::kNoSlot|-1)\s*;", body, re.S), body


def test_pick_slot2_locked_guards_and_override_clear():
    store = _fn("void __cdecl PickStoreC")
    assert "HasBiomachinery" in store
    assert re.search(r"slot\s*==\s*2\s*&&\s*!bio", store)
    assert "g_pickOverride = -1" in store
    dup = _fn("int __cdecl PickDupC")
    assert "HasBiomachinery" in dup and "ability3::kNoSlot" in dup
    enter = _fn("int __cdecl PickEnterC")
    # override only armed for Biomachinery slot 2; locked slot 2 returns 2 without an override
    assert re.search(r"if\s*\(self\s*&&\s*HasBiomachinery\(Ref<int>\(self, kOffFaction\)\)\)\s*\{\s*"
                     r"g_pickOverride\s*=\s*2;", enter, re.S)
    assert "g_pickOverride = -1" in enter
    click = _fn("void __fastcall OnClickHook")
    pick = click.index("At(kVA_PickAbility)")
    assert click.index("g_pickOverride = -1", pick) > pick


def test_sync_slot2_helper_used_on_stale_slot_paths():
    body = _fn("void SyncSlot2")
    assert "ability3::SyncSlots" in body
    assert "kOffSlot0" in body and "kOffSlot1" in body and "g_slot2" in body
    for name in ("void __fastcall DrawAbil2Hook", "int __cdecl PreviewSp3C", "int __cdecl PickEnterC",
                 "int __cdecl PickDupC", "void __cdecl PickStoreC"):
        assert "SyncSlot2(" in _fn(name), name
    draw = _fn("void __fastcall DrawAbil2Hook")
    # self-heal before capturing the SP2 rect/slot, so restoring them cannot undo a healed slot1
    assert draw.index("SyncSlot2(self)") < draw.index("savedRect")
    assert draw.index("SyncSlot2(self)") < draw.index("savedSlot")


def test_exec_mode2_force_build_helper_and_build_compact():
    enter = _fn("int __cdecl ExecEnterC")
    assert "g_buildCompact" in enter and "mode == 2" in enter and "return 0" in enter
    assert "HasBiomachinery(g_execFaction)" in enter
    build = _fn("void __cdecl BuildAfterPcxC")
    assert "const bool active = g_inExec && HasBiomachinery(g_execFaction);" in build
    assert "g_buildCompact = active;" in build
    stub = re.search(r"__declspec\(naked\) void ExecBeforeBuildStub\(\).*?\n\}", SRC, re.S).group(0)
    assert "mov  dword ptr [esp + 28], eax" in stub       # adjusted mode -> saved eax in pushad frame
    assert "push dword ptr [esp + 28]" in stub            # mode argument read from saved eax
    assert "xor  edi, edi" in stub and "cmp  eax, 2" in stub


def test_install_rolls_back_all_originals_on_write_failure():
    install = _fn("void InstallAbility3")
    assert "PatchSite patches[" in install
    assert "SavePatch" in install
    assert "orig[" in SRC and "MakeJmpPatch" in SRC and "MakeDataPatch" in SRC
    assert "if (!WriteBytes(At(patches[i].va), patches[i].code, patches[i].n)) wrote = false;" in install
    assert "WriteBytes(At(patches[i].va), patches[i].orig, patches[i].n)" in install
    assert "wrote = wrote &&" not in SRC                    # no short-circuit partial-install path
    assert "originals restored" in install
    assert "ROLLBACK FAILED" in install


def test_tutorial_dismiss_called_before_sp3():
    assert "At(kVA_TutorialDismiss)" in SRC and "At(kVA_TutWin)" in SRC
    assert "FTutorialDismiss" in SRC
    for name, call in (("void __fastcall OnClickHook", "At(kVA_PickAbility)"),
                       ("void __fastcall OnHoverHook", "ShowSp3Bubble(")):
        body = _fn(name)
        # SP3 branch dismisses the tutorial once before PickAbility/ShowBubble; the non-SP3 path calls the
        # original handler (which dismisses once itself), so DismissTutorial() must not be called unconditionally.
        assert body.count("DismissTutorial()") == 1, name
        branch = body.index("if (self && HasBiomachinery")
        rect = body.index("PointInRect", branch)
        dismiss = body.index("DismissTutorial()")
        assert branch < rect < dismiss < body.index(call), name
        assert dismiss > branch, name


def test_engine_ability_table_stride_and_fields(pe):
    # 0x9AB538 + 29 * 0x1C == 0x9AB864 (the picker loop's cursor starts at table+0xC and stops at 0x9AB870)
    assert 0x9AB538 + 29 * 0x1C == 0x9AB864 and 0x9AB864 + 0xC == 0x9AB870
    assert rd(pe, 0x43AF2A, 4) == bytes.fromhex("0F BF 4B 0C")          # movsx ecx, word [ebx+0xC] (table+0x18)
    assert rd(pe, 0x43B6CD, 6) == bytes.fromhex("81 FB 70 B8 9A 00")     # cmp ebx, 0x9AB870


def test_sp3_storage_does_not_touch_name_or_14210():
    code = "\n".join(line.split("//")[0] for line in SRC.splitlines())
    assert "14210" not in code
    assert "14220" not in code
    assert "kOffSp3Rect     = 0x14240" in SRC
    assert code.count("0x14218") == 1 and code.count("0x1421C") == 1   # only the named slot constants
    assert "kOffSlot0" in code and "kOffSlot1" in code and "g_slot2" in code


# ---------------------------------------------------------------------------------------------- 2. wiring / scope
def test_installed_in_init_and_vcxproj():
    assert '#include "ability3.h"' in INIT
    assert "InstallAbility3();" in INIT
    assert r'<ClCompile Include="src\ability3.cpp" />' in VCXPROJ
    assert r'<ClInclude Include="src\ability3.h" />' in VCXPROJ
    assert r'<ClInclude Include="src\ability3_core.h" />' in VCXPROJ
    assert "void InstallAbility3();" in HDR


def test_no_thinker_or_ai_generation_edits():
    code = "\n".join(line.split("//")[0] for line in SRC.splitlines())
    for needle in ("thinker", "Thinker", "thinkercompat", "thinkeraivis", "DesignWin_design_it",
                   "Vehs", "Factions", "ai_"):
        assert needle not in code, needle
    # human-only: the Design Workshop UI hooks are the only sites (no AI/Thinker modules touched)
    assert "ThinkerLoaded" not in code and "ThinkerRange" not in code


def test_no_thinker_write_touches_our_sites_if_source_available():
    import thinker_overlap as T
    if not T.THINKER_SRC.exists():
        pytest.skip("the Thinker source clone (refs/thinker) is not present")
    thinker = T.load_thinker(T.THINKER_SRC)
    img = T.Image(BAK)
    for va, (_, n) in SITES.items():
        hits = [(hex(w.addr), w.kind) for w in thinker["writes"]
                if w.addr < va + n and va < w.addr + max(1, T.footprint(w, img))]
        assert hits == [], (hex(va), hits)


# ---------------------------------------------------------------------------------------------- 3. pure core
@pytest.fixture(scope="module")
def core():
    if not cpp_harness.have_toolchain():
        pytest.skip("Visual Studio x86 toolchain not available")
    exe = cpp_harness.build(ROOT / "tests" / "ability3_selftest.cpp", "ability3_selftest_")

    def run(lines):
        out = subprocess.run([str(exe)], input="\n".join(lines) + "\n", capture_output=True, text=True,
                             check=True, timeout=60).stdout.splitlines()
        assert len(out) == len(lines), (len(out), len(lines), out[:5])
        return out
    return run


def test_core_caps_and_bits(core):
    out = core(["cap 0 0", "cap 0 1", "cap 1 0", "cap 1 1",
                "idx 1", "idx 0x80", "idx 0",
                "third 0", "third 0x24", "third 0xA4", "third 0x11A"])
    assert out[:4] == ["1", "2", "3", "3"]
    assert out[4:7] == ["0", "7", "-1"]
    assert out[7:] == ["-1", "-1", "7", "4"]     # 0xA4 = bits 2,5,7 -> 7; 0x11A = 1,3,4,8 -> 4


def test_core_rebuild_sync_and_duplicates(core):
    lines = [
        "rebuild 0",
        "rebuild 0x4",
        "rebuild 0x24",
        "rebuild 0xA4",
        "rebuild 0x1A4",                       # four bits: only the first three slots
        "sync 0x24 -1 2 5",                   # consistent placement (slot2 used first) preserved
        "sync 0x24 5 2 -1",                   # consistent, non-ascending order preserved
        "sync 0x24 2 2 -1",                   # duplicate -> rebuild
        "sync 0x24 2 -1 -1",                  # missing bit -> rebuild
        "sync 0x24 2 5 9",                    # out-of-range -> rebuild
        "sync 0xA4 2 5 -1",                   # flags has 7, slots miss it -> rebuild
        "sync 0x24 2 5 7",                    # slot names bit not in flags -> rebuild
        "sync 0xA4 2 5 7",                    # exact -> preserved
        "dup 2 5 7 0 5", "dup 2 5 7 1 5", "dup 2 5 7 2 5",
        "dup 2 5 7 1 7", "dup 2 5 7 2 9",
        "flags 2 5 -1", "flags 2 2 5", "flags 2 30 -1",
    ]
    out = core(lines)
    assert out[:5] == ["-1 -1 -1", "2 -1 -1", "2 5 -1", "2 5 7", "2 5 7"]
    assert out[5] == "0 -1 2 5"
    assert out[6] == "0 5 2 -1"
    assert out[7] == "1 2 5 -1"
    assert out[8] == "1 2 5 -1"
    assert out[9] == "1 2 5 -1"
    assert out[10] == "1 2 5 7"
    assert out[11] == "1 2 5 -1"
    assert out[12] == "0 2 5 7"
    assert out[13:18] == ["1", "0", "1", "1", "0"]
    assert out[18] == str((1 << 2) | (1 << 5))
    assert out[19] == str((1 << 2) | (1 << 5))
    assert out[20] == str(1 << 2)


def test_core_validate_filter_and_can_add(core):
    bit = lambda *xs: sum(1 << x for x in xs)
    all_ok = (1 << 29) - 1
    lines = [
        f"validate {bit(2, 5)} 1 {all_ok}",              # cap 1: lowest removed, highest kept
        f"validate {bit(2, 5, 7)} 2 {all_ok}",           # cap 2: lowest removed
        f"validate {bit(2, 5, 7, 9)} 3 {all_ok}",        # cap 3: lowest removed
        f"validate {bit(2, 5, 7, 9)} 3 {all_ok & ~(1 << 5)}",
        f"validate {bit(6, 7)} 3 {all_ok}",              # vanilla bit7/bit6 mutual exclusion removes 7
        f"validate {bit(7)} 3 {all_ok}",                 # 7 alone stays
        f"validate {bit(6, 7)} 1 {all_ok}",              # cap removal first can also drop 6 -> 7 survives
        f"validate {bit(6, 7)} 2 {all_ok}",
        "canadd 0 1", f"canadd {bit(2)} 1", f"canadd {bit(2)} 2",
        f"canadd {bit(2, 5)} 2", f"canadd {bit(2, 5)} 3", f"canadd {bit(2, 5, 7)} 3",
    ]
    out = core(lines)
    assert int(out[0]) == bit(5)
    assert int(out[1]) == bit(5, 7)
    assert int(out[2]) == bit(5, 7, 9)
    assert int(out[3]) == bit(7, 9)
    assert int(out[4]) == bit(6)
    assert int(out[5]) == bit(7)
    assert int(out[6]) == bit(7)
    assert int(out[7]) == bit(6)
    assert out[8:] == ["1", "0", "1", "0", "1", "0"]


def _load_deswin_plane():
    p = config.game_dir(required=False)
    p = (p / "deswin.pcx") if p else None
    if not p or not p.exists():
        return None
    b = p.read_bytes()
    xmin, ymin, xmax, ymax = struct.unpack_from("<4H", b, 4)
    bpl = struct.unpack_from("<H", b, 0x42)[0]
    w, h = xmax - xmin + 1, ymax - ymin + 1
    out = bytearray(bpl * h)
    i, o = 128, 0
    end = len(b) - 769 if b[-769] == 0x0C else len(b)
    while o < bpl * h and i < end:
        v = b[i]
        i += 1
        if (v & 0xC0) == 0xC0:
            n, v = v & 0x3F, b[i]
            i += 1
        else:
            n = 1
        out[o:o + n] = bytes([v]) * n
        o += n
    return bytearray((v + 10) & 0xFF for v in out), w, h, bpl


def _detected_stroke_rows(src, w, h, bpl):
    """assemble_dw / py_backdrop's lrow detector: >=60-px non-key/non-family/non-variant runs."""
    cnt, vrun = [0] * 256, [0] * 256
    for x in range(w):
        prev, run = -1, 0
        for y in range(h):
            v = src[y * bpl + x]
            cnt[v] += 1
            run = run + 1 if v == prev else 1
            prev = v
            vrun[v] = max(vrun[v], run)
    fam = [v != 9 and cnt[v] * 50 >= w * h and vrun[v] <= 2 for v in range(256)]
    cntE, cntS = [0] * 256, [0] * 256
    for y in range(h):
        for x in range(w):
            v = src[y * bpl + x]
            if v == 9 or fam[v]:
                continue
            if (y & 1) == 0:
                cntE[v] += 1
            if 0 < y < h - 1:
                u, d = src[(y - 1) * bpl + x], src[(y + 1) * bpl + x]
                if u == d and fam[u]:
                    cntS[v] += 1
    var = [v != 9 and not fam[v] and cnt[v] >= 40 and max(cntE[v], cnt[v] - cntE[v]) >= 0.95 * cnt[v]
           and cntS[v] >= 0.8 * cnt[v] for v in range(256)]
    ink = lambda v: v != 9 and not fam[v] and not var[v]    # noqa: E731
    rows, best_by_row = [], {}
    for y in range(h):
        run = best = 0
        for x in range(w):
            run = run + 1 if ink(src[y * bpl + x]) else 0
            best = max(best, run)
        best_by_row[y] = best
        if best >= 60:
            rows.append(y)
    return rows, best_by_row


def test_modified_pcx_line_axis_map_vs_stock():
    # The right-column rewrite paints separator rows 72,74,141,143,210,212, but the 1px dither gap at
    # kSeparatorGapX splits each 103-px ink line into two <60-px runs. The modified plane therefore keeps the
    # stock lrow set and line_axis_map maps are IDENTICAL to stock for every g=17..40.
    import scaling_laws as SL
    stock = [0, 4, 94, 98, 188, 192, 282]
    sep = [72, 74, 141, 143, 210, 212]
    plane = _load_deswin_plane()
    if plane is None:
        pytest.skip("deswin.pcx not found in the game dir")
    src, w, h, bpl = plane
    assert (w, h) == (623, 368)
    stock_rows, _ = _detected_stroke_rows(src, w, h, bpl)
    assert stock_rows == stock

    mod = bytearray(src)
    for y in range(5, 282):
        dither = 196 if y % 2 == 0 else 65
        for x in range(460, 563):
            mod[y * bpl + x] = dither if (y in sep and x == 511) else (34 if y in sep else dither)
    mod_rows, mod_best = _detected_stroke_rows(mod, w, h, bpl)
    assert mod_rows == stock
    for y in sep:
        assert mod[y * bpl + 511] == (196 if y % 2 == 0 else 65), y
        assert mod[y * bpl + 510] == 34 and mod[y * bpl + 512] == 34, y
        assert mod_best[y] < 60, (y, mod_best[y])

    for g in range(17, 41):
        dst = SL.scale_px(368, g)
        a = SL.line_axis_map(368, dst, stock, g)
        b = SL.line_axis_map(368, dst, mod_rows, g)
        assert a is not None and b is not None and len(a) == len(b) == dst
        assert a == b, g


def test_core_layout_matches_python_and_backdrop_pixels(core):
    import scaling_laws as SL
    gs = list(range(0, 41))
    out = core([f"layout {g}" for g in gs])
    for g, line in zip(gs, out):
        vals = [int(x) for x in line.split()]
        assert len(vals) == 16
        got = {n: tuple(vals[i * 4:i * 4 + 4]) for i, n in enumerate(("reactor", "sp1", "sp2", "sp3"))}
        assert got == SL.dw_sp3_layout(g), g

    # backdrop pixel law: even rows 196, odd rows 65, separator rows 34 except the x=511 dither gap
    sep = (72, 74, 141, 143, 210, 212)
    ys = [4, 5, 6, 7, 71, 72, 73, 74, 75, 141, 143, 210, 212, 213, 281, 282]
    out = core([f"backdrop {y}" for y in ys])
    for y, line in zip(ys, out):
        want = 34 if y in sep else (196 if y % 2 == 0 else 65)
        assert int(line) == want, y
    for y in sep:
        want = 196 if y % 2 == 0 else 65
        row = core([f"backdrop {y} {x}" for x in range(460, 563)])
        assert row[511 - 460] == str(want), y
        run = best = 0
        for v in row:
            run = run + 1 if v == "34" else 0
            best = max(best, run)
        assert best == 51 and best < 60, (y, best)
    assert "kPcxX0 = 460, kPcxX1 = 562" in CORE
    assert "kPcxY0 = 5, kPcxY1 = 281" in CORE
    assert "kDitherEven = 196" in CORE and "kDitherOdd = 65" in CORE and "kSeparator = 34" in CORE
    assert "kSeparatorGapX = 511" in CORE
    assert "Sp3BackdropPixel(y, x)" in SRC
