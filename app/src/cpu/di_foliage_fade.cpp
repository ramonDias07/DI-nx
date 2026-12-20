// di-nx (2026-12-17, t45): softer appearance of the ground foliage (user, t44: plants pop in a few metres ahead).
// The game generates the small plants of a map (<map>_foliage.scr, chunk 8209E210 "TinyObjects") only up to
// GenerationRange and dissolves them in over the last BlendRange (act1a: 1500/450, 1000/250, 600/150 cm, i.e. 1.5 to
// 4.5 m: about a second's walk). sub_8257A750 sets a layer up (r3 = layer, r6 = parsed layer: +24 GenerationRange,
// +28 BlendRange) and stores them at +304 / +308; the draw (sub_8257CBD8) gives the shader DISTANCE_FADE =
// (Generation - Blend, Generation). Only the blend grows here: the same plants are generated and drawn, the dissolve
// just starts nearer. Nothing else reads +308.
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "renut_engine/renut_logging.h"

double DiViewDistanceScale(double numeric);  // di_lod_distance.cpp (menu VIEW DISTANCE)

REXCVAR_DEFINE_DOUBLE(di_foliage_blend, 0.6, "DeadIsland/Enhancements",
                      "The part of the small plants' generation range over which they dissolve in (the game's own is "
                      "0.25 to 0.3). Same plants, same range. 0 = the game's")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// t46: the small ground plants of the 600-800 cm layers still appear 6-8 m ahead (user prints). Their generation range
// (+304) and the radius in which plant cells are created (+296 = range + a cell margin, +300 = (that + a constant)^2,
// read by sub_8257A440) grow together; more plants drawn, so it costs GPU.
REXCVAR_DEFINE_DOUBLE(di_foliage_range_scale, 1.0, "DeadIsland/Enhancements",
                      "Multiplies the range up to which the small ground plants are generated (1 = the game's; more = "
                      "less pop-in, more plants drawn)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
uint32_t Load32(const uint8_t* base, uint32_t addr) {
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}
float LoadF(const uint8_t* base, uint32_t addr) {
  const uint32_t v = Load32(base, addr);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void StoreF(uint8_t* base, uint32_t addr, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  v = __builtin_bswap32(v);
  std::memcpy(base + addr, &v, 4);
}
std::atomic<uint32_t> g_layers{0};
std::atomic<uint32_t> g_seen[2] = {};  // layers (bit = index & 31) drawn with and without the fade
}  // namespace

REX_EXTERN(__imp__sub_8257A750);
REX_HOOK_RAW(sub_8257A750) {
  const uint32_t layer = ctx.r3.u32;
  __imp__sub_8257A750(ctx, base);
  const double rs = DiViewDistanceScale(REXCVAR_GET(di_foliage_range_scale));
  const float range0 = LoadF(base, layer + 304);
  if (rs > 1.001 && rs <= 3.0 && range0 > 0.0f && range0 < 100000.0f) {
    const float grow = range0 * float(rs - 1.0);
    const float rel = LoadF(base, layer + 296), rel_sq = LoadF(base, layer + 300);
    const float extra = rel_sq > 0.0f ? std::sqrt(rel_sq) - rel : 0.0f;
    StoreF(base, layer + 304, range0 + grow);
    StoreF(base, layer + 296, rel + grow);
    StoreF(base, layer + 300, (rel + grow + extra) * (rel + grow + extra));
  }
  const float range = LoadF(base, layer + 304), blend = LoadF(base, layer + 308);
  double part = REXCVAR_GET(di_foliage_blend);
  if (part > 0.95) part = 0.95;
  float wanted = float(part) * range;
  const bool longer = range > 0.0f && range < 100000.0f && blend >= 0.0f && wanted > blend;
  if (longer) StoreF(base, layer + 308, wanted);
  if (g_layers.fetch_add(1, std::memory_order_relaxed) < 64)
    RNUT_INFO("[foliage] layer {:08X}: range {:.0f} (file {:.0f}), blend {:.0f} -> {:.0f}", layer, range, range0, blend,
              longer ? wanted : blend);
}

// Which layers are drawn without the fade (bit 31 of the draw key: the game then skips DISTANCE_FADE): one line each.
REX_EXTERN(__imp__sub_8257CBD8);
REX_HOOK_RAW(sub_8257CBD8) {
  const uint32_t item = Load32(base, ctx.r5.u32 + 4);
  const uint32_t key = Load32(base, item + 16);
  const uint32_t index = (key >> 24) & 0x7F, no_fade = key >> 31;
  const uint32_t bit = 1u << (index & 31);
  if (!(g_seen[no_fade].load(std::memory_order_relaxed) & bit) &&
      !(g_seen[no_fade].fetch_or(bit, std::memory_order_relaxed) & bit))
    RNUT_INFO("[foliage] layer {} drawn {} the fade", index, no_fade ? "WITHOUT" : "with");
  __imp__sub_8257CBD8(ctx, base);
}
