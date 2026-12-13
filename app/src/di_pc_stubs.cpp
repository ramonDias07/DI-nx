// di-nx (2026-12-12): the PC build links the menu and the clock code (di_overlay.h, di_clock_impl.h) too; the Switch
// sources that define these (sdk/src/ui/switch_apm.cpp, banjo_renut_deko3d.cpp) are Switch-only. Nothing to do off the
// console: no boost, never docked, no shader compiles in flight.
#include <cstdint>

#include "renut_engine/gpu/banjo_renut_deko3d.h"

extern "C" {
int RexSwitchApmRestore(void) { return 1; }
int RexSwitchApmActive(void) { return 0; }
int RexSwitchDockedEffective(void) { return 0; }
int RexSwitchClkRead(uint32_t* cpu_hz, uint32_t* gpu_hz, uint32_t* emc_hz) {
  if (cpu_hz) *cpu_hz = 0;
  if (gpu_hz) *gpu_hz = 0;
  if (emc_hz) *emc_hz = 0;
  return 0;
}
int RexSwitchClkSet(int, uint32_t) { return 0; }
void RexSwitchApmRequestGpuMhz(int) {}
void RexSwitchApmAllowRam1600(int) {}
void RexSwitchApmApply(void) {}
}

namespace banjo::renut_gpu::deko3d {
int CompilesInFlight() { return 0; }
}  // namespace banjo::renut_gpu::deko3d
