// di-nx - gameplay crash of test 9 (2026-12-13): "read of guest 0x00200000" in sub_8314FD90.
//
// THE GAME
//   sub_82776020(owner r3, block r4): if block->[+4] != 0 and block->[+38] != 0 it calls
//   sub_8314FD90(*owner, block->[+4], 0), a D3D state/command apply that first reads [ptr+0] (type & 0xF == 10).
//   A null ptr is a normal input (it branches past the read).
//
// WHAT HAPPENED (diagnostico\logs-teste9, rex_crash.log)
//   After several minutes of gameplay block->[+4] held 0x00200000, an address no heap ever handed out (guest
//   0x00200000..0x30000000 unmapped). The first read faulted and the game closed.
//
// TEST 10 (same crash, guard did not fire): the faulting load is deep inside sub_8314FD90, not at [r4+0]. After the
//   state words it walks the chunk list at [r4+116] (chunk: +0 next, +4 count, +8 count pairs of 8 bytes), with no
//   null check: at 0x83150280 it copies pairs until index == count, then follows next. In the crash the list head
//   was 0, so it read pairs from guest 0 upward (x27 = 0x40000 pairs) until 0x00200000 faulted. A head of 0 never
//   happens in the original game (both paths after 0x83150058 walk the list unconditionally), so the block is
//   broken; a chunk with count 0 on the 0x83150280 path (flag 0x20 of [r4+108] clear) would run away the same way.
//
// THE GUARD (cvar di_state_guard, default on)
//   For a non-null block whose type ([r4+0] & 0xF) is not 10: skip the call when the block is not committed, the list
//   head is 0 / not committed, a chunk is not committed, or (0x83150280 path) a chunk count is 0. The case is logged
//   (first 16 times, then every 1000th) with the block words. Good blocks run the original code unchanged.

#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

REXCVAR_DEFINE_BOOL(di_state_guard, true, "DI/Fixes",
                    "Skip the game's state apply (sub_8314FD90) when its state block is broken (unmapped, or a null/runaway "
                    "chunk list) instead of crashing (tests 9-10 gameplay crash, read of guest 0x00200000)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

bool GuestCommitted(uint32_t address) {
  if (address >= 0x40000000u) return true;  // the game's heaps; the bad values seen are far below
  auto* memory = rex::system::kernel_state()->memory();
  auto* heap = memory ? memory->LookupHeap(address) : nullptr;
  if (!heap) return false;
  rex::memory::HeapAllocationInfo info{};
  if (!heap->QueryRegionInfo(address, &info)) return false;
  return (info.state & rex::memory::kMemoryAllocationCommit) != 0;
}

inline uint32_t Load32(uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, 4);
  return __builtin_bswap32(v);
}

// 0 = good; otherwise the reason code that is logged.
int BadBlock(uint8_t* base, uint32_t block) {
  if (!GuestCommitted(block) || !GuestCommitted(block + 120)) return 1;
  if ((Load32(base, block) & 0xF) == 10) return 0;  // other path (sub_8314F2C0), no list walk
  const bool copy_path = (Load32(base, block + 108) & 0x20) == 0;
  uint32_t chunk = Load32(base, block + 116);
  if (chunk == 0) return 2;
  for (int i = 0; chunk != 0; ++i) {
    if (i >= 4096 || !GuestCommitted(chunk) || !GuestCommitted(chunk + 7)) return 3;
    if (copy_path && Load32(base, chunk + 4) == 0) return 4;
    chunk = Load32(base, chunk);
  }
  return 0;
}

}  // namespace

REX_EXTERN(__imp__sub_8314FD90);
REX_HOOK_RAW(sub_8314FD90) {
  const uint32_t ptr = ctx.r4.u32;
  if (ptr != 0 && REXCVAR_GET(di_state_guard)) {
    if (const int why = BadBlock(base, ptr)) {
      static std::atomic<uint32_t> skipped{0};
      const uint32_t n = skipped.fetch_add(1, std::memory_order_relaxed) + 1;
      if (n <= 16 || n % 1000 == 0) {
        const bool readable = why != 1;
        REXLOG_WARN("[di_state_guard] skipped state apply #{}: block {:08X} reason {} (word0 {:08X} flags {:08X} list "
                    "{:08X}; device {:08X}, lr {:08X})",
                    n, ptr, why, readable ? Load32(base, ptr) : 0u, readable ? Load32(base, ptr + 108) : 0u,
                    readable ? Load32(base, ptr + 116) : 0u, ctx.r3.u32, uint32_t(ctx.lr));
      }
      return;
    }
  }
  __imp__sub_8314FD90(ctx, base);
}
