// di-nx (2026-12-17, t48): the game's zlib 1.2.5 inflate_fast (sub_82770840) as native C++.
//
// t47 console profile (rex_profile, Main XThread): sub_82770840 is 10.6% self of the game's main thread, the top
// function (streaming and loading decompress through it). Identified from the generated code: z_stream fields at
// +0 next_in, +4 avail_in, +12 next_out, +16 avail_out, +24 msg, +28 state; inflate_state +0 mode, +40 wsize,
// +44 whave, +48 wnext, +52 window, +56 hold, +60 bits, +76 lencode, +80 distcode, +84 lenbits, +88 distbits,
// +7104 sane; modes TYPE 11 / BAD 29; messages at 0x820B81A8 / 0x820B81C4 / 0x820B81DC ("inflate 1.2.5" in the
// image). Built without INFLATE_STRICT and INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR, as the guest code shows.
//
// The tables are the guest's `code` structs (op u8, bits u8, val u16 big-endian); every buffer is guest memory.
// The same algorithm, byte for byte: the output equals the game's by construction. The first kCheck calls also run
// the game's function on the same input (state restored in between) and compare every field and output byte; any
// difference logs a warning and goes back to the game's function for good. That check also times both.
// t50: every guest byte written marks its store cards (banjo::hot::Card), as the guest stores do (REX_CARD); t48/t49
// wrote without them, so Renut could keep a stale copy of a buffer the inflate filled.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <vector>
#include <rex/ppc.h>

#include "cpu/banjo_hot_common.h"
#include "renut_engine/renut_logging.h"

REXCVAR_DEFINE_BOOL(di_native_inflate, true, "DeadIsland/Performance",
                    "The game's zlib inflate_fast (sub_82770840, top of the main thread in t47) as native code")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr uint32_t kModeType = 11, kModeBad = 29;
constexpr uint32_t kMsgLitLen = 0x820B81A8u, kMsgDist = 0x820B81C4u, kMsgTooFar = 0x820B81DCu;
constexpr int kCheck = 512;

std::atomic<int> g_checked{0};
std::atomic<bool> g_off{false};
std::atomic<int> g_warned{0};
std::atomic<uint64_t> g_native_ns{0}, g_game_ns{0}, g_bytes{0};

// Same mapping as the generated code (REX_RAW_ADDR): the 0xE0000000+ window is 0x1000 further only on Windows/macOS
// arm64; on the Switch the offset is 0 (t48 had a fixed 0x1000, wrong for buffers in that window).
inline uint8_t* P(uint8_t* base, uint32_t a) { return base + a + REX_PHYS_HOST_OFFSET(a); }
inline uint32_t L32(uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, P(base, a), 4);
  return __builtin_bswap32(v);
}
inline void S32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(P(base, a), &v, 4);
  banjo::hot::Card(base, a, 4);
}

struct Code {
  uint32_t op, bits, val;
};
inline Code Entry(const uint8_t* t, uint32_t i) {
  const uint8_t* e = t + 4u * i;
  return {e[0], e[1], uint32_t(e[2]) << 8 | e[3]};
}

// zlib 1.2.5 inffast.c, guest memory in and out.
void InflateFast(uint8_t* base, uint32_t strm, uint32_t start) {
  const uint32_t st = L32(base, strm + 28);
  const uint32_t g_in = L32(base, strm + 0), avail_in = L32(base, strm + 4);
  const uint32_t g_out = L32(base, strm + 12), avail_out = L32(base, strm + 16);
  const uint8_t* in = P(base, g_in);
  const uint8_t* last = in + (avail_in - 5);
  uint8_t* out = P(base, g_out);
  uint8_t* const beg = out - (start - avail_out);
  uint8_t* const end = out + (avail_out - 257);
  const uint32_t wsize = L32(base, st + 40), whave = L32(base, st + 44), wnext = L32(base, st + 48);
  uint8_t* const window = P(base, L32(base, st + 52));
  uint32_t hold = L32(base, st + 56), bits = L32(base, st + 60);
  const uint8_t* lcode = P(base, L32(base, st + 76));
  const uint8_t* dcode = P(base, L32(base, st + 80));
  const uint32_t lmask = (1u << L32(base, st + 84)) - 1, dmask = (1u << L32(base, st + 88)) - 1;
  uint32_t msg = 0, mode = 0;
  Code here;
  uint32_t op, len, dist;
  const uint8_t* from;

  do {
    if (bits < 15) {
      hold += uint32_t(*in++) << bits;
      bits += 8;
      hold += uint32_t(*in++) << bits;
      bits += 8;
    }
    here = Entry(lcode, hold & lmask);
  dolen:
    op = here.bits;
    hold >>= op;
    bits -= op;
    op = here.op;
    if (op == 0) {
      *out++ = uint8_t(here.val);
    } else if (op & 16) {
      len = here.val;
      op &= 15;
      if (op) {
        if (bits < op) {
          hold += uint32_t(*in++) << bits;
          bits += 8;
        }
        len += hold & ((1u << op) - 1);
        hold >>= op;
        bits -= op;
      }
      if (bits < 15) {
        hold += uint32_t(*in++) << bits;
        bits += 8;
        hold += uint32_t(*in++) << bits;
        bits += 8;
      }
      here = Entry(dcode, hold & dmask);
    dodist:
      op = here.bits;
      hold >>= op;
      bits -= op;
      op = here.op;
      if (op & 16) {
        dist = here.val;
        op &= 15;
        if (bits < op) {
          hold += uint32_t(*in++) << bits;
          bits += 8;
          if (bits < op) {
            hold += uint32_t(*in++) << bits;
            bits += 8;
          }
        }
        dist += hold & ((1u << op) - 1);
        hold >>= op;
        bits -= op;
        op = uint32_t(out - beg);
        if (dist > op) {
          op = dist - op;
          if (op > whave && L32(base, st + 7104) != 0) {
            msg = kMsgTooFar;
            mode = kModeBad;
            break;
          }
          from = window;
          if (wnext == 0) {
            from += wsize - op;
            if (op < len) {
              len -= op;
              do *out++ = *from++;
              while (--op);
              from = out - dist;
            }
          } else if (wnext < op) {
            from += wsize + wnext - op;
            op -= wnext;
            if (op < len) {
              len -= op;
              do *out++ = *from++;
              while (--op);
              from = window;
              if (wnext < len) {
                op = wnext;
                len -= op;
                do *out++ = *from++;
                while (--op);
                from = out - dist;
              }
            }
          } else {
            from += wnext - op;
            if (op < len) {
              len -= op;
              do *out++ = *from++;
              while (--op);
              from = out - dist;
            }
          }
          while (len > 2) {
            out[0] = from[0];
            out[1] = from[1];
            out[2] = from[2];
            out += 3;
            from += 3;
            len -= 3;
          }
          if (len) {
            *out++ = *from++;
            if (len > 1) *out++ = *from++;
          }
        } else {
          from = out - dist;
          if (dist >= len) {
            std::memcpy(out, from, len);  // no overlap: the byte loop's result
            out += len;
          } else {
            do {
              out[0] = from[0];
              out[1] = from[1];
              out[2] = from[2];
              out += 3;
              from += 3;
              len -= 3;
            } while (len > 2);
            if (len) {
              *out++ = *from++;
              if (len > 1) *out++ = *from++;
            }
          }
        }
      } else if ((op & 64) == 0) {
        here = Entry(dcode, here.val + (hold & ((1u << op) - 1)));
        goto dodist;
      } else {
        msg = kMsgDist;
        mode = kModeBad;
        break;
      }
    } else if ((op & 64) == 0) {
      here = Entry(lcode, here.val + (hold & ((1u << op) - 1)));
      goto dolen;
    } else if (op & 32) {
      mode = kModeType;
      break;
    } else {
      msg = kMsgLitLen;
      mode = kModeBad;
      break;
    }
  } while (in < last && out < end);

  len = bits >> 3;
  in -= len;
  bits -= len << 3;
  hold &= (1u << bits) - 1;
  S32(base, strm + 0, g_in + uint32_t(in - P(base, g_in)));
  S32(base, strm + 12, g_out + uint32_t(out - P(base, g_out)));
  S32(base, strm + 4, in < last ? uint32_t(5 + (last - in)) : uint32_t(5 - (in - last)));
  S32(base, strm + 16, out < end ? uint32_t(257 + (end - out)) : uint32_t(257 - (out - end)));
  if (msg) S32(base, strm + 24, msg);
  if (mode) S32(base, st + 0, mode);
  S32(base, st + 56, hold);
  S32(base, st + 60, bits);
  banjo::hot::Card(base, g_out, uint32_t(out - P(base, g_out)));
}

uint64_t NowNs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count());
}
}  // namespace

REX_EXTERN(__imp__sub_82770840);
REX_HOOK_RAW(sub_82770840) {
  if (!REXCVAR_GET(di_native_inflate) || g_off.load(std::memory_order_relaxed)) {
    __imp__sub_82770840(ctx, base);
    return;
  }
  const uint32_t strm = ctx.r3.u32, start = ctx.r4.u32;
  if (g_checked.load(std::memory_order_relaxed) >= kCheck) {
    InflateFast(base, strm, start);
    return;
  }
  // Check: native, keep its results, put the input back, run the game's, compare.
  const uint32_t st = L32(base, strm + 28);
  uint32_t s0[8], m0[4];
  for (int i = 0; i < 8; ++i) s0[i] = L32(base, strm + 4 * i);
  m0[0] = L32(base, st + 0), m0[1] = L32(base, st + 56), m0[2] = L32(base, st + 60), m0[3] = 0;
  const uint32_t out0 = s0[3];
  uint64_t t0 = NowNs();
  InflateFast(base, strm, start);
  uint64_t t1 = NowNs();
  uint32_t s1[8], m1[3];
  for (int i = 0; i < 8; ++i) s1[i] = L32(base, strm + 4 * i);
  m1[0] = L32(base, st + 0), m1[1] = L32(base, st + 56), m1[2] = L32(base, st + 60);
  const uint32_t n = s1[3] - out0;
  static thread_local std::vector<uint8_t> nat;
  nat.assign(P(base, out0), P(base, out0) + n);
  for (int i = 0; i < 8; ++i) S32(base, strm + 4 * i, s0[i]);
  S32(base, st + 0, m0[0]), S32(base, st + 56, m0[1]), S32(base, st + 60, m0[2]);
  uint64_t t2 = NowNs();
  __imp__sub_82770840(ctx, base);
  uint64_t t3 = NowNs();
  uint32_t s2[8], m2[3];
  for (int i = 0; i < 8; ++i) s2[i] = L32(base, strm + 4 * i);
  m2[0] = L32(base, st + 0), m2[1] = L32(base, st + 56), m2[2] = L32(base, st + 60);
  bool same = std::memcmp(s1, s2, sizeof s1) == 0 && std::memcmp(m1, m2, sizeof m1) == 0 &&
              std::memcmp(nat.data(), P(base, out0), n) == 0;
  if (!same) {
    g_off.store(true);
    if (g_warned.fetch_add(1) < 4)
      RNUT_WARN("[inflate] native inflate_fast differs from the game's (out {} vs {} bytes, mode {} vs {}): "
                  "back to the game's function",
                  n, s2[3] - out0, m1[0], m2[0]);
    return;
  }
  g_native_ns += t1 - t0;
  g_game_ns += t3 - t2;
  g_bytes += n;
  if (g_checked.fetch_add(1) + 1 == kCheck)
    RNUT_INFO("[inflate] native inflate_fast: {} calls checked, all equal; {} KB out, native {} us, game {} us",
                kCheck, g_bytes.load() / 1024, g_native_ns.load() / 1000, g_game_ns.load() / 1000);
}
