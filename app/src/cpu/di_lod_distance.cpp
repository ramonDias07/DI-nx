// di-nx (2026-12-17, t46): farther level-of-detail switches (user, t45: decks change from flat to broken planks a few
// metres ahead, vases/planks/plants appear late). The engine has no cross-fade between mesh LODs (only the ground
// foliage dissolves), so the switches are moved farther out, where they are smaller on screen.
//
// Data0.pak Data/meshvisibilityparams.scr: default() and one mesh("x.msh") block per mesh with
//   vrng(d)           visible range      -> entry +28, squared +56
//   glod(d0, d1, d2)  geometry LOD steps -> entry +4/+8/+12, squared +32/+36/+40
//   shlod(...)        shadow LOD steps   -> entry +16/+20/+24, squared +44/+48/+52 (t51: menu OBJECT SHADOWS)
// sub_826F7790 (vtable 820B0DEC; r3 = params object) parses it: default entry at +172, entries in a tree at +156
// (node p: [p-4] = entry, children [p+0] and [p+8]; sub_82C37948 frees it the same way). After the parse every entry
// is scaled once (the file is parsed again from scratch if ever reloaded, so nothing compounds).
//
// The material ("shader") LOD of meshes -- the detail/relief layer that switches on near the camera -- is set each
// frame by sub_82489560: distances = settings(+16/+20/+24) * [r4+568], given to the shaders as mesh_shader_lod and
// mesh_shader_lod_sqr. The factor at r4+568 is scaled for the call only.
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

#include <atomic>
#include <cctype>
#include <string>
#include <cstdint>
#include <cstring>
#include <unordered_set>
#include <vector>

#include "renut_engine/renut_logging.h"

REXCVAR_DEFINE_DOUBLE(di_lod_distance_scale, 1.0, "DeadIsland/Enhancements",
                      "Multiplies the distances at which meshes switch to a simpler model, appear, and switch their "
                      "detailed material (meshvisibilityparams vrng/glod + mesh_shader_lod). 1 = the game's; more = "
                      "less pop-in, more GPU work")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// t47 (the user, t46: "3 options: the current one, half of the current increase, and the original"): the menu's VIEW
// DISTANCE row. Far = 1.5 (t46's LOD + plant range), Medium = 1.25, Original = 1.0. It sets both scales; a numeric
// di_lod_distance_scale / di_foliage_range_scale other than 1 still wins (tests).
REXCVAR_DEFINE_STRING(di_view_distance, "Far", "DeadIsland/Enhancements",
                      "Far (1.5x the game's LOD and plant distances), Medium (1.25x) or Original")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// t51 (2026-12-18, the user: "cheaper shadows ... like other ports do, off, reduced, game", "Gears 2 has world and
// characters apart"): the menu's OBJECT SHADOWS row (the sun on/off and its cascades are the SHADOWS row,
// di_motion_blur.cpp). The shadow pass (560x512 depth, ~527 draws, 4.8 ms of t50's 27.0 ms GPU frame) draws each
// mesh of meshvisibilityparams.scr with the model its shlod steps pick by distance (default 1500 / 3000 / 10000, most
// meshes 1500 / 6000 / 10000-24000). Game = the file's; Reduced = every step at half the distance; Off = 1/1000 (the
// t51 test measures how many shadow draws each takes away). Characters are not in that file.
REXCVAR_DEFINE_STRING(di_object_shadows, "Game", "DeadIsland/Enhancements",
                      "Shadow detail of the world's objects: Game (the file's shadow LOD distances), Reduced (half the "
                      "distances) or Off (1/1000). Applies at the next start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

float DiShadowScale() {
  static const float r = [] {
    std::string v = REXCVAR_GET(di_object_shadows);
    for (char &c : v) c = char(std::tolower(static_cast<unsigned char>(c)));
    const float f = v == "off" ? 0.001f : v == "reduced" ? 0.5f : 1.0f;
    RNUT_INFO("[shadows] di_object_shadows '{}': shadow LOD distance x{:.3f}", v, f);
    return f;
  }();
  return r;
}

// Read once (kInitOnly): the material hook below runs per draw.
double DiViewDistanceScale(double numeric) {
  if (numeric < 0.999 || numeric > 1.001) return numeric;
  static const double preset = [] {
    std::string v = REXCVAR_GET(di_view_distance);
    for (char &c : v) c = char(std::tolower(static_cast<unsigned char>(c)));
    const double r = v == "original" ? 1.0 : v == "medium" ? 1.25 : 1.5;
    RNUT_INFO("[lod] di_view_distance '{}': scale {:.2f}", v, r);
    return r;
  }();
  return preset;
}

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
bool GuestPtr(uint32_t p) { return p >= 0x10000 && p < 0xF0000000u; }

// One distance and its square; 0 (no step) and the file's "never" values (1e6 and up) stay as they are.
void ScaleOne(uint8_t* base, uint32_t at, uint32_t sq_at, float s) {
  const float d = LoadF(base, at);
  if (!(d > 0.0f) || d >= 1.0e6f) return;
  const float n = d * s;
  StoreF(base, at, n);
  StoreF(base, sq_at, n * n);
}
void ScaleEntry(uint8_t* base, uint32_t e, float s) {
  ScaleOne(base, e + 28, e + 56, s);  // vrng
  for (uint32_t i = 0; i < 3; ++i) ScaleOne(base, e + 4 + 4 * i, e + 32 + 4 * i, s);  // glod
}
// Shadow steps: every step, the "never" values (1e6 and up) too, scaled; only when the squares sit where expected
// (a check of the entry layout: +44 = +16 squared), else the entry is left alone and counted.
bool ScaleShadow(uint8_t* base, uint32_t e, float s) {
  for (uint32_t i = 0; i < 3; ++i) {
    const float d = LoadF(base, e + 16 + 4 * i), q = LoadF(base, e + 44 + 4 * i);
    if (!(d > 0.0f)) continue;
    if (!(q > 0.0f) || q < d * d * 0.999f || q > d * d * 1.001f) return false;
  }
  for (uint32_t i = 0; i < 3; ++i) {
    const float d = LoadF(base, e + 16 + 4 * i);
    if (!(d > 0.0f)) continue;
    const float n = d * s;
    StoreF(base, e + 16 + 4 * i, n);
    StoreF(base, e + 44 + 4 * i, n * n);
  }
  return true;
}
std::atomic<uint32_t> g_shader_logged{0};
}  // namespace

REX_EXTERN(__imp__sub_826F7790);
REX_HOOK_RAW(sub_826F7790) {
  const uint32_t obj = ctx.r3.u32;
  __imp__sub_826F7790(ctx, base);
  const double s = DiViewDistanceScale(REXCVAR_GET(di_lod_distance_scale));
  const uint32_t def = obj + 172;
  RNUT_INFO("[lod] meshvisibilityparams default: vrng {:.0f}, glod {:.0f} {:.0f} {:.0f}, shlod {:.0f} {:.0f} {:.0f}",
            LoadF(base, def + 28), LoadF(base, def + 4), LoadF(base, def + 8), LoadF(base, def + 12),
            LoadF(base, def + 16), LoadF(base, def + 20), LoadF(base, def + 24));
  const bool lod = s > 1.001 && s <= 4.0;
  const float sh = DiShadowScale();
  const bool shadow = sh < 0.999f;
  if (!lod) RNUT_INFO("[lod] distance scale {:.2f}: the game's distances", s);
  if (!lod && !shadow) return;
  const float f = float(s);
  uint32_t sh_done = 0, sh_skipped = 0;
  if (lod) ScaleEntry(base, def, f);
  if (shadow) (ScaleShadow(base, def, sh) ? sh_done : sh_skipped)++;
  uint32_t entries = 0, nodes = 0;
  std::vector<uint32_t> stack;
  std::unordered_set<uint32_t> seen;
  const uint32_t root = Load32(base, obj + 156);
  if (GuestPtr(root)) stack.push_back(root);
  while (!stack.empty() && nodes < 50000) {
    const uint32_t p = stack.back();
    stack.pop_back();
    if (!seen.insert(p).second) continue;
    ++nodes;
    const uint32_t e = Load32(base, p - 4);
    if (GuestPtr(e) && e != def && seen.insert(e | 1u).second) {
      if (lod) ScaleEntry(base, e, f);
      if (shadow) (ScaleShadow(base, e, sh) ? sh_done : sh_skipped)++;
      ++entries;
    }
    const uint32_t l = Load32(base, p), r = Load32(base, p + 8);
    if (GuestPtr(l)) stack.push_back(l);
    if (GuestPtr(r)) stack.push_back(r);
  }
  if (shadow)
    RNUT_INFO("[shadows] shadow LOD x{:.3f}: {} entries scaled (default included), {} left alone (layout check); "
              "default now shlod {:.1f} {:.1f} {:.1f}",
              sh, sh_done, sh_skipped, LoadF(base, def + 16), LoadF(base, def + 20), LoadF(base, def + 24));
  if (!lod) return;
  RNUT_INFO("[lod] distance scale {:.2f}: {} mesh entries + default scaled ({} tree nodes); default now vrng {:.0f}, "
            "glod {:.0f} {:.0f} {:.0f}",
            s, entries, nodes, LoadF(base, def + 28), LoadF(base, def + 4), LoadF(base, def + 8),
            LoadF(base, def + 12));
}

REX_EXTERN(__imp__sub_82489560);
REX_HOOK_RAW(sub_82489560) {
  const double s = DiViewDistanceScale(REXCVAR_GET(di_lod_distance_scale));
  const uint32_t at = ctx.r4.u32 + 568;
  const float v = LoadF(base, at);
  const bool scale = s > 1.001 && s <= 4.0 && v > 0.0f && v < 1.0e6f;
  if (g_shader_logged.fetch_add(1, std::memory_order_relaxed) == 0)
    RNUT_INFO("[lod] mesh_shader_lod factor {:.3f} -> {:.3f}", v, scale ? v * float(s) : v);
  if (scale) StoreF(base, at, v * float(s));
  __imp__sub_82489560(ctx, base);
  if (scale) StoreF(base, at, v);
}
