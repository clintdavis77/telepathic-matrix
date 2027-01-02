// Self-test harness for ability3_core.h (tests\test_ability3_sites.py builds and runs it).
// One command per stdin line:
//   cap <bio> <rule>                    -> Cap
//   idx <bit>                           -> IdxFromBit
//   third <flags>                       -> ThirdBit
//   rebuild <flags>                     -> "s0 s1 s2"
//   sync <flags> <s0> <s1> <s2>         -> "changed s0 s1 s2"
//   dup <s0> <s1> <s2> <slot> <idx>     -> IsDuplicate
//   validate <flags> <cap> <allowedMask>-> filtered flags (allowedMask bit i = ability_allowed(i))
//   canadd <flags> <cap>                -> CanAdd
//   flags <s0> <s1> <s2>                -> FlagsFromSlots
//   layout <g>                          -> 16 ints (reactor l t r b, sp1, sp2, sp3)
//   backdrop <y> [x]                    -> Sp3BackdropPixel
// Prints one result per line ("bad" for a malformed line).
#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

#include "../../src/uimod/src/ability3_core.h"

int main()
{
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        std::istringstream in(line);
        std::string cmd;
        in >> cmd;
        auto u = [&]() -> uint32_t {
            std::string t;
            in >> t;
            return static_cast<uint32_t>(std::stoul(t, nullptr, 0));
        };
        auto i = [&]() -> int {
            std::string t;
            in >> t;
            return std::stoi(t, nullptr, 0);
        };
        if (cmd == "cap") {
            const int bio = i(), rule = i();
            std::printf("%d\n", ability3::Cap(bio != 0, rule != 0));
        } else if (cmd == "idx") {
            const uint32_t bit = u();
            std::printf("%d\n", ability3::IdxFromBit(bit));
        } else if (cmd == "third") {
            const uint32_t flags = u();
            std::printf("%d\n", ability3::ThirdBit(flags));
        } else if (cmd == "rebuild") {
            const uint32_t flags = u();
            int slots[3];
            ability3::RebuildSlots(flags, slots);
            std::printf("%d %d %d\n", slots[0], slots[1], slots[2]);
        } else if (cmd == "sync") {
            const uint32_t flags = u();
            int slots[3] = { i(), i(), i() };
            const bool changed = ability3::SyncSlots(flags, slots);
            std::printf("%d %d %d %d\n", changed ? 1 : 0, slots[0], slots[1], slots[2]);
        } else if (cmd == "dup") {
            const int slots[3] = { i(), i(), i() };
            const int slot = i(), idx = i();
            std::printf("%d\n", ability3::IsDuplicate(slots, slot, idx) ? 1 : 0);
        } else if (cmd == "validate") {
            const uint32_t flags = u();
            const int cap = i();
            const uint32_t mask = u();
            const uint32_t out = ability3::ValidateFlags(flags, cap, [&](int idx) { return (mask & (1u << idx)) != 0; });
            std::printf("%u\n", out);
        } else if (cmd == "canadd") {
            const uint32_t flags = u();
            const int cap = i();
            std::printf("%d\n", ability3::CanAdd(flags, cap) ? 1 : 0);
        } else if (cmd == "flags") {
            const int slots[3] = { i(), i(), i() };
            std::printf("%u\n", ability3::FlagsFromSlots(slots));
        } else if (cmd == "layout") {
            const int g = i();
            const ability3::Sp3Layout L = ability3::Layout(g);
            std::printf("%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
                        L.reactor.l, L.reactor.t, L.reactor.r, L.reactor.b,
                        L.sp1.l, L.sp1.t, L.sp1.r, L.sp1.b,
                        L.sp2.l, L.sp2.t, L.sp2.r, L.sp2.b,
                        L.sp3.l, L.sp3.t, L.sp3.r, L.sp3.b);
        } else if (cmd == "backdrop") {
            const int y = i();
            std::string t;
            const int x = (in >> t) ? std::stoi(t, nullptr, 0) : -1;
            std::printf("%d\n", static_cast<int>(ability3::Sp3BackdropPixel(y, x)));
        } else {
            std::printf("bad\n");
        }
    }
    return 0;
}
