// di-nx (t49): the game's C runtime memcpy and memset in native code.
//
// sub_830238B0  memcpy (r3 destination, r4 source, r5 bytes; answers r3 = destination): byte, word and doubleword
//               loops with dcbt/dcbtst prefetches, no dcbz. 2.3-2.8 % of the main thread (t47 profile), 2651 call sites.
// sub_83024750  memset (r3 destination, r4 byte, r5 bytes; r3 untouched): byte loop to a word boundary, then words.
//
// Same idea as Gears 2 (gow2_perf_hooks.cpp, gow2_cpu_nativo) and Gears 1 (G16). The guest memcpy copies forward, so
// for a destination that starts inside the source (d > s, d < s + n) the result depends on its chunk size: that
// case (never seen in practice) runs the game's own code, so every result is the same bytes as before.
// Addresses map like the generated code (REX_RAW_ADDR).
// t50: the written range marks its store cards (banjo::hot::Card), as the guest stores do (REX_CARD): Renut sees a
// texture changed by them. t49 did not mark them (suspected cause of the logo movies not showing in t49).
// The hook takes effect because tools/direct_calls.py --redo sees the addresses here (the build runs it).

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

#include "cpu/banjo_hot_common.h"
#include "renut_engine/renut_logging.h"

REXCVAR_DEFINE_BOOL(di_native_mem, true, "DeadIsland/Performance",
                    "The game's memcpy (sub_830238B0) and memset (sub_83024750) in native code")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_830238B0);
REX_HOOK_RAW(sub_830238B0) {
  const uint32_t d = ctx.r3.u32, s = ctx.r4.u32, n = ctx.r5.u32;
  if (!REXCVAR_GET(di_native_mem) || (d > s && d - s < n)) {
    __imp__sub_830238B0(ctx, base);
    return;
  }
  if (n) {
    std::memmove(REX_RAW_ADDR(d), REX_RAW_ADDR(s), n);
    banjo::hot::Card(base, d, n);
  }
}

REX_EXTERN(__imp__sub_83024750);
REX_HOOK_RAW(sub_83024750) {
  if (!REXCVAR_GET(di_native_mem)) {
    __imp__sub_83024750(ctx, base);
    return;
  }
  if (const uint32_t n = ctx.r5.u32) {
    std::memset(REX_RAW_ADDR(ctx.r3.u32), int(ctx.r4.u32 & 0xFF), n);
    banjo::hot::Card(base, ctx.r3.u32, n);
  }
}
