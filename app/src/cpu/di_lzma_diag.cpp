// di-nx (2026-12-15, t28): the loading screens' art stays black (the game binds its 4x4 fallback texture). The art is
// the only GPU data in LZMA (the *_load_XBOX.rpack, header version 2: 14 LZMA streams in section 0x22); everything
// else is zlib and shows. This logs the game's LZMA step, sub_825A87A8 (called through a vtable; it calls the
// LzmaDec_DecodeToDic of the game, sub_825A8100), to tell apart: no call during the loading (the streamer never
// runs), a failed call or wrong bytes (a codegen bug in the decoder), or right bytes (the fault is after it).
//   this+124 source pointer, +128 destination pointer, +132 source bytes left, +136 destination room left;
//   r4: out, the bytes written; r3 back: 1 = ok.
// One line per call (at most kMaxLines) and one per finished stream: its size and CRC-32 of the bytes written, to
// compare with tools' table (act1a_load: #0 162CE3B5 0x160000, #9 C1E38EFA, ...). Off by default.
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

#include <fmt/format.h>
#include <unordered_map>

#include "renut_engine/renut_logging.h"
namespace renut::gpu { uint32_t DiGuestDeviceVa(); }  // t43: video.cpp (Video::GuestDevice; its header needs plume)

REXCVAR_DEFINE_BOOL(di_diag_lzma, false, "DeadIsland/Diagnostics",
                    "Log the game's LZMA decoder (sub_825A87A8): every call and each stream's size and CRC-32 "
                    "(loading-screen art)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr uint32_t kMaxLines = 1500;

uint32_t Load32(const uint8_t* base, uint32_t addr) {
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}

uint32_t Crc32(uint32_t crc, const uint8_t* p, uint32_t n) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
    ready = true;
  }
  crc = ~crc;
  for (uint32_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

struct Stream {
  uint32_t start = 0;  // destination of its first call
  uint32_t next = 0;   // where the next call writes if it continues this stream
  uint32_t total = 0;
  uint32_t crc = 0;
  uint32_t calls = 0;
  uint32_t fails = 0;
};

std::mutex g_mutex;
std::unordered_map<uint32_t, Stream> g_streams;
uint32_t g_lines = 0;
uint32_t g_ended = 0;

void EndStream(uint32_t self, Stream& s, const char* why) {
  if (!s.calls) return;
  RNUT_INFO("[lzma] stream END ({}) obj {:08X} dst {:08X} size {:X} crc32 {:08X} calls {} fails {} (#{})", why, self,
            s.start, s.total, s.crc, s.calls, s.fails, g_ended++);
  s = Stream{};
}
}  // namespace

REX_EXTERN(__imp__sub_825A87A8);
REX_HOOK_RAW(sub_825A87A8) {
  if (!REXCVAR_GET(di_diag_lzma)) {
    __imp__sub_825A87A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32, out = ctx.r4.u32, lr = uint32_t(ctx.lr);
  const uint32_t src0 = Load32(base, self + 124), dst0 = Load32(base, self + 128);
  const uint32_t srcLeft0 = Load32(base, self + 132), dstRoom0 = Load32(base, self + 136);
  __imp__sub_825A87A8(ctx, base);
  const uint32_t ok = ctx.r3.u32;
  const uint32_t written = out ? Load32(base, out) : 0;
  const uint32_t srcLeft1 = Load32(base, self + 132), dstRoom1 = Load32(base, self + 136);

  std::lock_guard<std::mutex> lock(g_mutex);
  Stream& s = g_streams[self];
  if (s.calls && dst0 != s.next) EndStream(self, s, "new destination");
  if (!s.calls) s.start = dst0;
  ++s.calls;
  if (!ok) ++s.fails;
  if (written && written <= 0x4000000u && dst0 && dst0 < 0xF0000000u)
    s.crc = Crc32(s.crc, base + dst0, written);
  s.total += written;
  s.next = dst0 + written;
  if (g_lines < kMaxLines) {
    ++g_lines;
    RNUT_INFO("[lzma] call obj {:08X} lr {:08X} src {:08X} left {:X}->{:X} dst {:08X} room {:X}->{:X} wrote {:X} ok {}",
              self, lr, src0, srcLeft0, srcLeft1, dst0, dstRoom0, dstRoom1, written, ok);
  }
  if (!ok) EndStream(self, s, "FAILED");
  else if (dstRoom1 == 0) EndStream(self, s, "destination full");
  else if (srcLeft1 == 0 && written == 0) EndStream(self, s, "source done");
}

// di-nx (2026-12-15, t29): t28 proved the LZMA output right (263/263 blocks = the PC decode), so the art goes wrong
// after it. Static trace of the texture stream-in (all guest): 827757D0 queues a texture's stream object; the tick
// 823CF968 asks for it; 823CF690 takes a buffer from the stream pool (made by 82775708, handle at 833E0BAC) and
// submits the job; the worker calls 825AA1A8 (read + decode, >= 0 ok) and the callback 823CFBA0 (r4 1 ok / 2 fail);
// on 1 the next tick calls 827755C8 (activate: writes the real header), on 2 823CF888 frees it and the 4x4 fallback
// stays. Same cvar (di_diag_lzma); a line per call, up to kStepLines per step.
namespace {
constexpr uint32_t kStepLines = 300;
uint32_t g_step_lines[26];
bool StepLine(int i) {
  std::lock_guard<std::mutex> lock(g_mutex);
  // t30d: filtered names up to 2000; ACTIVATE (6) and callback (5) as in t29; the rest 80 (boot spam crashed t30).
  const uint32_t limit = (i == 1 || i == 9) ? 2000u : (i == 5 || i == 6) ? kStepLines : 80u;
  return g_step_lines[i] < limit ? (++g_step_lines[i], true) : false;
}
// t30e: t30/t30b/t30d crashed reading guest 0C3xxxxx (a garbage r4 + 8 in the request hook): only read the guest heaps
// (40000000-7FFFFFFF virtual, 80000000-8FFFFFFF image/data, A0000000-EFFFFFFF physical views); the rest is unmapped.
bool Mapped(uint32_t addr, uint32_t len) {
  const uint64_t end = uint64_t(addr) + len;
  auto in = [&](uint64_t lo, uint64_t hi) { return addr >= lo && end <= hi; };
  return in(0x40000000u, 0x80000000u) || in(0x82000000u, 0x90000000u) || in(0xA0000000u, 0xF0000000u);
}
std::string Words(const uint8_t* base, uint32_t addr, int n) {
  if (!Mapped(addr, 4u * uint32_t(n))) return "-";  // not a guest pointer: no read
  std::string s;
  for (int i = 0; i < n; ++i) s += fmt::format("{}{:08X}", i ? " " : "", Load32(base, addr + 4 * i));
  return s;
}
// t30: a guest C string, up to 96 chars ("-" if not a pointer).
std::string Str(const uint8_t* base, uint32_t addr) {
  if (!Mapped(addr, 96u)) return "-";
  std::string s;
  for (uint32_t i = 0; i < 96; ++i) {
    const char c = char(base[addr + i]);
    if (!c) break;
    s += (c >= 32 && c < 127) ? c : '?';
  }
  return s;
}
// t30d: names worth a line: the loading screens' art.
bool Interesting(const std::string& name) {
  std::string s = name;
  for (char& c : s) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
  return s.find("load") != std::string::npos || s.find("bg_") != std::string::npos ||
         s.find("background") != std::string::npos;
}
}  // namespace


REX_EXTERN(__imp__sub_826F1E78);
REX_HOOK_RAW(sub_826F1E78) {
  const uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;
  const std::string name = REXCVAR_GET(di_diag_lzma) ? Str(base, r3) : std::string();
  __imp__sub_826F1E78(ctx, base);
  if (REXCVAR_GET(di_diag_lzma) && (ctx.r3.u32 == 0 || Interesting(name)) && StepLine(1))
    RNUT_INFO("[stream] REGISTER '{}' r3 {:08X} tex2d {:08X} cube {:08X} vol {:08X} -> {:08X} (0 = name taken)", name, r3,
              r4, r5, r6, ctx.r3.u32);
}








// di-nx (2026-12-15, t30): t29 hooks behind direct calls never ran (direct_calls.py ran before this file existed; the
// build now re-runs it). New: the texture manager (singleton 83301460). 826F0350 GetTexture(name) returns the
// DefaultTexture [833014AC] when the name is unknown and the loose file is missing; 826F1E78 Register rejects an rpack
// texture whose name is already in the map (hypothesis: the loading UI asks first, takes a placeholder, the art is
// dropped). Also the loose-file lookups and the wrapper creator, to tie headers to names.
REX_EXTERN(__imp__sub_826F0350);
REX_HOOK_RAW(sub_826F0350) {
  const uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32;
  const std::string name = REXCVAR_GET(di_diag_lzma) ? Str(base, r3) : std::string();
  __imp__sub_826F0350(ctx, base);
  const uint32_t def = REXCVAR_GET(di_diag_lzma) ? Load32(base, 0x833014ACu) : 0u;
  // t30d: only the requests that matter (t30: ~1500 lines at boot slowed the main thread and the intro crashed).
  const bool wanted = REXCVAR_GET(di_diag_lzma) &&
                      (Interesting(name) || (ctx.r3.u32 && ctx.r3.u32 == def) || ctx.r3.u32 == 0);
  if (wanted && StepLine(9)) {
    RNUT_INFO("[texmgr] GET '{}' r4 {:08X} r5 {:08X} flags {:08X} -> {:08X}{} | +0.. {}", name, r4, r5, r6, ctx.r3.u32,
              ctx.r3.u32 && ctx.r3.u32 == def ? " = DefaultTexture" : "", Words(base, ctx.r3.u32, 8));
  }
}


// t30b: the loose-file hooks (826859F0 load, 82685308 exists) were dropped: t30 crashed in the intro video thread
// (826986C8) right after 82685308 ran there (guest read of 0C3A6470); the t29 NRO without them played the intro.

// di-nx (2026-12-15, t31): the loading screen (BackgroundModuleScreenDI, "LS") picks its art through the texture
// alias "loading_alias" (static RE): Setup 8279E7F0 sets bit 0x80 of LS+316 and, with 0x20 clear, calls DefineAliases
// 8279FC10 (-> 824DE420, name at LS+660, only if halfword LS+664 != 0) and BindImage 827A3000 (type LS+360, 0 =
// static image, obj [[LS+0x210]+0x10]) -> SetImageAlias 824F87B0 (returns 1 early when the name is the same) ->
// ResolveAlias 824DCA90 (GetTexture once, cached for good at alias+16). The stream-in's ACTIVATE 827755C8 swaps the
// header into the texture at [r3+40]. One line per event, capped, every read checked (Mapped): which link breaks.
namespace {
uint32_t L32(const uint8_t* base, uint32_t a) { return Mapped(a, 4) ? Load32(base, a) : 0xDEADDEADu; }
uint32_t L16(const uint8_t* base, uint32_t a) { return Mapped(a, 2) ? (uint32_t(base[a]) << 8 | base[a + 1]) : 0xDEADu; }
uint32_t L8(const uint8_t* base, uint32_t a) { return Mapped(a, 1) ? base[a] : 0xDDu; }
bool LoadName(const std::string& s) {
  std::string l = s;
  for (char& c : l) c = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
  return l.find("load") != std::string::npos || l.find("alias") != std::string::npos;
}
}  // namespace

REX_EXTERN(__imp__sub_8279E7F0);
REX_HOOK_RAW(sub_8279E7F0) {
  const uint32_t ls = ctx.r3.u32;
  __imp__sub_8279E7F0(ctx, base);
  if (REXCVAR_GET(di_diag_lzma) && StepLine(12))
    RNUT_INFO("[loadscr] Setup LS {:08X} flags+316 {:02X} type+360 {:08X} name+660 '{}' len+664 {:04X} w/h {:08X} {:08X}",
              ls, L8(base, ls + 316), L32(base, ls + 360), Str(base, L32(base, ls + 660)), L16(base, ls + 664),
              L32(base, ls + 668), L32(base, ls + 672));
}

REX_EXTERN(__imp__sub_8279FC10);
REX_HOOK_RAW(sub_8279FC10) {
  const uint32_t ls = ctx.r3.u32;
  if (REXCVAR_GET(di_diag_lzma) && StepLine(13))
    RNUT_INFO("[loadscr] DefineAliases LS {:08X} name+660 '{}' len {:04X}", ls, Str(base, L32(base, ls + 660)),
              L16(base, ls + 664));
  __imp__sub_8279FC10(ctx, base);
}

REX_EXTERN(__imp__sub_824DE420);
REX_HOOK_RAW(sub_824DE420) {
  const uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32, r6 = ctx.r6.u32, r7 = ctx.r7.u32, r8 = ctx.r8.u32;
  const std::string n4 = REXCVAR_GET(di_diag_lzma) ? Str(base, r4) : std::string();
  const std::string n6 = REXCVAR_GET(di_diag_lzma) ? Str(base, r6) : std::string();
  const std::string n6p = REXCVAR_GET(di_diag_lzma) ? Str(base, L32(base, r6)) : std::string();
  __imp__sub_824DE420(ctx, base);
  if (REXCVAR_GET(di_diag_lzma) && (LoadName(n4) || LoadName(n6) || LoadName(n6p)) && StepLine(14))
    RNUT_INFO("[loadscr] DefineAlias r3 {:08X} r4 '{}' r5 {:08X} r6 '{}' [r6] '{}' r7 {:08X} r8 {:08X} -> {:08X}", r3, n4,
              r5, n6, n6p, r7, r8, ctx.r3.u32);
}

REX_EXTERN(__imp__sub_827A3000);
REX_HOOK_RAW(sub_827A3000) {
  const uint32_t ls = ctx.r3.u32;
  if (REXCVAR_GET(di_diag_lzma) && StepLine(15))
    RNUT_INFO("[loadscr] BindImage LS {:08X} type+360 {:08X} obj [[LS+0x210]+0x10] {:08X} flags+316 {:02X}", ls,
              L32(base, ls + 360), L32(base, L32(base, ls + 0x210) + 0x10), L8(base, ls + 316));
  __imp__sub_827A3000(ctx, base);
}

REX_EXTERN(__imp__sub_824F87B0);
REX_HOOK_RAW(sub_824F87B0) {
  const uint32_t r3 = ctx.r3.u32, r4 = ctx.r4.u32;
  const std::string n = REXCVAR_GET(di_diag_lzma) ? Str(base, r4) : std::string();
  const std::string np = REXCVAR_GET(di_diag_lzma) ? Str(base, L32(base, r4)) : std::string();
  __imp__sub_824F87B0(ctx, base);
  if (REXCVAR_GET(di_diag_lzma) && (LoadName(n) || LoadName(np)) && StepLine(16))
    RNUT_INFO("[loadscr] SetImageAlias obj {:08X} '{}' [r4] '{}' -> {:08X} state+644 {:08X}", r3, n, np, ctx.r3.u32,
              L32(base, r3 + 644));
}

REX_EXTERN(__imp__sub_824DCA90);
REX_HOOK_RAW(sub_824DCA90) {
  const uint32_t al = ctx.r3.u32;
  const uint32_t before = REXCVAR_GET(di_diag_lzma) ? L32(base, al + 16) : 0u;
  __imp__sub_824DCA90(ctx, base);
  if (!REXCVAR_GET(di_diag_lzma)) return;
  const std::string n = Str(base, al + 24), np = Str(base, L32(base, al + 24));
  if ((LoadName(n) || LoadName(np)) && StepLine(17)) {
    const uint32_t tex = L32(base, al + 16), hdr = L32(base, tex);
    RNUT_INFO("[loadscr] ResolveAlias {:08X} '{}' [+24] '{}' tex {:08X} (before {:08X}) -> {:08X} hdr {:08X} wh {}x{} hdr+16 {:08X}",
              al, n, np, tex, before, ctx.r3.u32, hdr, L16(base, tex + 22), L16(base, tex + 24), L32(base, hdr + 16));
  }
}

REX_EXTERN(__imp__sub_827755C8);
REX_HOOK_RAW(sub_827755C8) {
  // t32: the texture object and the header whole, before and after (which header the loading draw should sample).
  const uint32_t r3 = ctx.r3.u32;
  const bool on = REXCVAR_GET(di_diag_lzma) && g_step_lines[18] < 40;
  const uint32_t tex = on ? L32(base, r3 + 40) : 0u, hdr = on ? L32(base, r3 + 60) : 0u;
  const std::string before = on ? Words(base, tex, 24) : std::string();
  const std::string hb = on ? Words(base, hdr, 13) : std::string();
  __imp__sub_827755C8(ctx, base);
  if (on && StepLine(18)) {
    RNUT_INFO("[loadscr] ACTIVATE obj {:08X} {} tex {:08X} hdr {:08X} | hdr before {} | hdr after {}", r3,
              Str(base, L32(base, r3 + 8)), tex, hdr, hb, Words(base, hdr, 13));
    RNUT_INFO("[loadscr]   tex before {} | tex after {}", before, Words(base, tex, 24));
  }
}

// di-nx (2026-12-16, t34): the t33 census proved no draw ever binds the activated act1a_load_* textures, so the
// panels are never drawn. Static RE: 8279AC20 (loading screen from the level props r4) picks the material name
// (props+264 halfword 0 -> "bkgd_game.mat", else the LoadingMaterial string at props+260, here loading_act1a.mat)
// and calls [[this+92]+16]->vtable+1000 = SetMaterial 824F5110 on the background image (CUIImageAdvancedTexture,
// BackFakeImage). SetMaterial: state = obj+644 (+8 / +88 per buffer); if state+72 or +68 is set it goes to
// 824F4FA0 (material in slot +64), else the material manager [833E0B6C]->vtable+4(name) goes to slot +56. A
// missing material leaves the sentinel ([833E0928] for +56, [833E0934] for +64). One test shows which link fails.
namespace {
std::string StateDump(const uint8_t* base, uint32_t obj) {
  std::string s;
  for (uint32_t b : {8u, 88u}) {
    const uint32_t st = obj + 644 + b;
    s += fmt::format(" [+{}] m56 {:08X} m64 {:08X} t68 {:08X} t72 {:08X}", b, L32(base, st + 56), L32(base, st + 64),
                     L32(base, st + 68), L32(base, st + 72));
  }
  return s;
}
std::string MatDump(const uint8_t* base, uint32_t obj) {
  std::string s;
  for (uint32_t b : {8u, 88u}) {
    const uint32_t m = L32(base, obj + 644 + b + 56);
    if (m == 0 || m == 0xDEADDEADu) continue;
    s += fmt::format(" mat+{} {:08X} vt {:08X}:{}", b, m, L32(base, m), Words(base, m, 16));
  }
  return s;
}
// t40: the loading image draws with the same state and material class as the visible ones; what differs is the
// object at material+40 (40BB0A40 for the loading, 40B39360 for a visible image). Follow it two levels (24 words,
// then 16 words of each heap pointer in it, then 8 of each heap pointer in those) to find the texture object and its
// header, to compare with the [loadscr] ACTIVATE tex/hdr addresses (act1a_load_* at 40BA00xx).
std::string MatChain(const uint8_t* base, uint32_t obj) {
  const uint32_t m = L32(base, obj + 644 + 8 + 56);
  if (m == 0 || !Mapped(m + 44, 4)) return " chain -";
  const uint32_t p = L32(base, m + 44);  // t41: +44 (t40 read +40 = 0: the dump starts at the vtable word)
  std::string s = fmt::format(" chain m+44 {:08X}: {}", p, Words(base, p, 24));
  if (!Mapped(p, 96)) return s;
  auto heap = [](uint32_t w) { return w >= 0x40000000u && w < 0x50000000u; };
  for (int i = 0; i < 24; ++i) {
    const uint32_t w = Load32(base, p + 4 * i);
    if (!heap(w) || !Mapped(w, 64)) continue;
    s += fmt::format(" | [+{}] {:08X}: {}", 4 * i, w, Words(base, w, 16));
    int deeper = 0;
    for (int j = 0; j < 16 && deeper < 6; ++j) {
      const uint32_t v = Load32(base, w + 4 * j);
      if (!heap(v) || v == p || v == w || !Mapped(v, 32)) continue;
      ++deeper;
      s += fmt::format(" <[+{}] {:08X}: {}>", 4 * j, v, Words(base, v, 8));
    }
  }
  // t42: the t41 chain showed m+44 -> +44 (shader instance, id 0x539 loading / 0x1A7 visible) -> +20 a slot list whose
  // node +12 is the texture handle (loading: 43ECE7C0 = GET 'act1a_load_00.dds', +0 = tex 43CAD7B0, ACTIVATEd with
  // hdr 40BA0034); at GET time the handle held the 16x4 reserve's sizes (1/16, 1/4, 00100004). At draw time: the
  // handle, its tex, the tex's header pointer (+0) and embedded header (+4), per node (node +16 = next).
  const uint32_t inst = L32(base, p + 44);
  uint32_t node = heap(inst) ? L32(base, inst + 20) : 0;
  for (int k = 0; k < 4 && heap(node) && Mapped(node, 32); ++k, node = L32(base, node + 16)) {
    const uint32_t h = L32(base, node + 12);
    s += fmt::format(" || slot{} {:08X} n {:08X} h {:08X}", k, node, L32(base, node), h);
    if (!heap(h) || !Mapped(h, 48)) continue;
    const uint32_t t = L32(base, h);
    s += fmt::format(": {} tex {:08X}: {}", Words(base, h, 12), t, Words(base, t, 24));
    if (heap(t) && Mapped(t, 4)) {
      const uint32_t hd = L32(base, t);
      s += fmt::format(" hdr {:08X}: {}", hd, Words(base, hd, 13));
    }
  }
  return s;
}
// t43: the t42 chain showed the loading material, at draw time, holding the activated act1a_load_00 (handle -> tex ->
// header 40BA0034, fetch 2048x512); the t21b/t33 census saw the draw sample a 4x4 reserve and never 40BA00xx. The guest
// device's texture slots (SetTexture, device+0x31F8) at the loading image's setup entry / return and at the next
// image's setup entry say which header the game itself binds for it: each slot's header, fetch dwords 1-2 (base/format,
// size) and, when it is the loading tex's header, "= LOADING".
std::string DevSlots(const uint8_t* base, uint32_t want) {
  const uint32_t dev = renut::gpu::DiGuestDeviceVa();
  if (!dev || !Mapped(dev + 0x31F8, 16)) return " dev -";
  std::string s = fmt::format(" dev {:08X}", dev);
  for (uint32_t r = 0; r < 4; ++r) {
    const uint32_t h = Load32(base, dev + 0x31F8 + 4 * r);
    s += fmt::format(" t{} {:08X}", r, h);
    if (h && Mapped(h, 52))
      s += fmt::format(" f1 {:08X} f2 {:08X}{}", Load32(base, h + 32), Load32(base, h + 36), h == want ? " = LOADING" : "");
  }
  return s;
}
uint32_t g_loadhdr = 0;    // t43: the loading tex's header (from the chain at its setup)
bool g_after_load = false;  // t43: log the next image's setup entry
uint32_t g_loadimg = 0;  // t35: CUIImage that received a loading material (set by the SetMaterial hook)
}  // namespace

REX_EXTERN(__imp__sub_8279AC20);
REX_HOOK_RAW(sub_8279AC20) {
  const uint32_t self = ctx.r3.u32, props = ctx.r4.u32;
  if (REXCVAR_GET(di_diag_lzma) && StepLine(19))
    RNUT_INFO("[loadmat] Screen this {:08X} props {:08X} bg '{}' mat '{}' flag264 {:04X} obj92 {:08X} img {:08X}", self,
              props, Str(base, L32(base, props + 48)), Str(base, L32(base, props + 260)), L16(base, props + 264),
              L32(base, self + 92), L32(base, L32(base, self + 92) + 16));
  __imp__sub_8279AC20(ctx, base);
  if (REXCVAR_GET(di_diag_lzma) && StepLine(19)) {
    const uint32_t img = L32(base, L32(base, self + 92) + 16);
    RNUT_INFO("[loadmat] Screen done img {:08X}{}{}", img, StateDump(base, img), MatDump(base, img));
  }
}

REX_EXTERN(__imp__sub_824F5110);
REX_HOOK_RAW(sub_824F5110) {
  const uint32_t obj = ctx.r3.u32, name = ctx.r4.u32;
  const bool on = REXCVAR_GET(di_diag_lzma);
  const std::string n = on ? Str(base, name) : std::string();
  const bool want = on && LoadName(n);
  const std::string before = want ? StateDump(base, obj) : std::string();
  if (want) g_loadimg = obj;  // t35: the render-side hook below follows this object
  __imp__sub_824F5110(ctx, base);
  if (want && StepLine(20)) {
    const uint32_t mgr = L32(base, 0x833E0B6Cu);
    RNUT_INFO("[loadmat] SetMaterial obj {:08X} vt {:08X} '{}' sentinel56 {:08X} sentinel64 {:08X} mgr {:08X} load fn "
              "{:08X} | before{} | after{}{}",
              obj, L32(base, obj), n, L32(base, 0x833E0928u), L32(base, 0x833E0934u), mgr, L32(base, L32(base, mgr) + 4),
              before, StateDump(base, obj), MatDump(base, obj));
  }
}

REX_EXTERN(__imp__sub_824F4FA0);
REX_HOOK_RAW(sub_824F4FA0) {
  const uint32_t obj = ctx.r3.u32;
  const bool on = REXCVAR_GET(di_diag_lzma);
  const std::string n = on ? Str(base, ctx.r4.u32) : std::string();
  __imp__sub_824F4FA0(ctx, base);
  if (on && LoadName(n) && StepLine(21)) {
    std::string s;
    for (uint32_t b : {8u, 88u}) {
      const uint32_t m = L32(base, obj + 644 + b + 64);
      if (m && m != 0xDEADDEADu) s += fmt::format(" mat64+{} {:08X}:{}", b, m, Words(base, m, 16));
    }
    RNUT_INFO("[loadmat] SetMaterial64 obj {:08X} '{}' after{}{}", obj, n, StateDump(base, obj), s);
  }
}

// t35: 824FA8C0 = CUIImage vtable+0x3FC, the per-draw shader parameter setup the UI renderer calls (r4 = renderer:
// vt+60 matrix, vt+72 parameters, obj+828/+832 extra parameter list). If the loading image is ever visited at draw
// time this logs it ([loadmat] Draw); the t34 log showed its material set correctly in both state buffers, so "never
// visited" = the UI traversal skips it (visibility / alpha), "visited" = the material / texture binding drops it.
// StepLine(23) logs the first calls for any image as the baseline that this hook sees UI draws at all.
REX_EXTERN(__imp__sub_824FA8C0);
REX_HOOK_RAW(sub_824FA8C0) {
  if (REXCVAR_GET(di_diag_lzma)) {
    const uint32_t obj = ctx.r3.u32;
    if (obj == g_loadimg && obj != 0) {
      // t43: the loading tex's header through the t42 chain (m56 -> +44 -> +44 -> +20 slot -> +12 handle -> +0 tex -> +0)
      const uint32_t m = L32(base, obj + 644 + 8 + 56), p = L32(base, m + 44), in = L32(base, p + 44);
      const uint32_t tex = L32(base, L32(base, L32(base, in + 20) + 12));
      g_loadhdr = L32(base, tex);
      if (StepLine(24)) RNUT_INFO("[loadbind] setup entry img {:08X} tex {:08X} hdr {:08X}{}", obj, tex, g_loadhdr, DevSlots(base, g_loadhdr));
      __imp__sub_824FA8C0(ctx, base);
      if (StepLine(25)) RNUT_INFO("[loadbind] setup return{}", DevSlots(base, g_loadhdr));
      g_after_load = true;
      return;
    }
    if (g_after_load) {
      g_after_load = false;
      if (StepLine(24)) RNUT_INFO("[loadbind] next image {:08X} entry{}", obj, DevSlots(base, g_loadhdr));
    }
    if (obj == g_loadimg && obj != 0 && StepLine(22))
      RNUT_INFO("[loadmat] Draw img {:08X} renderer {:08X} n832 {:08X}{}{} obj:{}{}", obj, ctx.r4.u32, L32(base, obj + 832),
                StateDump(base, obj), MatDump(base, obj), Words(base, obj, 48), MatChain(base, obj));
    else if (StepLine(23))  // t36: a drawn (visible) image's state / material / object as the baseline for the loading one
      RNUT_INFO("[loadmat] DrawAny img {:08X} vt {:08X} loadimg {:08X} n832 {:08X}{}{} obj:{}{}", obj, L32(base, obj),
                g_loadimg, L32(base, obj + 832), StateDump(base, obj), MatDump(base, obj), Words(base, obj, 48),
                MatChain(base, obj));
  }
  __imp__sub_824FA8C0(ctx, base);
}
