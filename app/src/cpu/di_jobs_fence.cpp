// di-nx (2026-12-17, t44): a lost wake-up in the game's job system froze the game (t43 run 1: no frame for 2 s and
// never again; main waits on Event 0xf8000044 with no timeout, five XT@826986C8 workers wait on their events, the
// audio thread goes on, so the music plays).
//   Waiter (sub_8269A430 / sub_8269A240): stores its flag byte (base+34000+idx) = 1, resets its event, `sync`,
//   reloads the group's job counter; zero -> waits.
//   Producer (sub_8269A0D8, loc_8269A200): stwcx decrements the counter; old value 1 -> `lwsync` -> sub_8269A510,
//   which loads the waiters' flags and sets their events.
// That is a Dekker pattern: the producer's counter store must be ordered before its flag load. On the Xbox 360 the
// guest's lwsync and reservations make it hold; here the CAS is relaxed (REX_GUEST_CAS_ORDER) and lwsync is
// dmb ishld + dmb ishst, which do not order a store before a later load. So the producer can read flag 0 while the
// waiter reads the old counter: nobody sets the event. A full dmb ish at the entry of sub_8269A510 (its only job is
// that load-and-wake; every caller - 8269A0D8 twice, 82699730, 8269A328, 82698EC8 - reaches it after its store)
// restores the order. Cost: one barrier per wake call (a few thousand a second at most).
//
// di-nx (2026-12-30): the freeze came back twice with the barrier on (v1.0.1 on 12-23, and 12-30 with the stall dump:
// main and the five workers each waiting on its job event, no timeout, every event last set and reset at the instant
// the frames stopped). Which wake-up is lost is not proven. Both waiters are re-check loops (after the wait: flag
// off, counter and queues looked at again), so a wake-up nobody asked for is harmless. The watchdog below looks at
// the job system every 50 ms; when every enabled thread of sub_8269A510's own list has its "about to sleep" flag on
// in two looks in a row, it sets their events - what sub_8269A510 would do - and says so in the log (a warning, at
// most one line every 10 s). A lost wake-up becomes a stop of about 0.1 s; a job that is really missing shows as the
// count climbing with no frame.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <cstring>
#include <mutex>
#include <thread>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/kernel_state.h>
#include <rex/system/thread_state.h>
#include <rex/system/xevent.h>

REXCVAR_DEFINE_BOOL(di_jobs_wake_fence, true, "DeadIsland/Fixes",
                    "Full memory barrier before the game's job wake-up (sub_8269A510): fixes the lost wake-up "
                    "freeze (t43)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(di_jobs_wake_watchdog, true, "DeadIsland/Fixes",
                    "Wakes the game's job threads when none was woken for 200 ms (a lost wake-up froze the game "
                    "for good); a warning in the log each time")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

std::atomic<uint8_t*> g_base{nullptr};
std::atomic<uint32_t> g_jobs{0};  // the job system's object (sub_8269A510's r3); the game has one
std::atomic<rex::system::KernelState*> g_kernel{nullptr};
std::atomic<bool> g_watchdog_started{false};
std::thread *g_watchdog_thread = nullptr;
// 2026-12-31 (review): the watchdog reads guest memory and the kernel's object table, both freed when the game ends
// through ReXApp::OnDestroy. DiJobsWatchdogStop sets the flag and takes the mutex once, so no look is running after it.
std::atomic<bool> g_watchdog_stop{false};
std::mutex g_watchdog_look;

inline uint32_t Load32(const uint8_t* base, uint32_t address) {
  uint32_t value;
  std::memcpy(&value, base + address, sizeof(value));
  return __builtin_bswap32(value);
}

// 2026-12-31: the first version asked for the sleep flag of every enabled thread of the list and looked at the first
// job system it had seen. It stayed quiet through a freeze with main and the five workers asleep (its thread was alive).
// Now the sign is the wake call itself: the running game makes hundreds a second, so none for 200 ms with a thread
// asleep means stuck or idle, and an extra Set is harmless in both. The state goes to the log, to tell a lost wake-up
// (a job in a queue) from a lost job (queues empty, a group's counter above zero).
std::atomic<uint32_t> g_wake_calls{0};

// sub_8269A510's list: +44 (count at +48); enable word (index + 8257) * 4; flag byte 34000 + index; event handle
// (index + 8484) * 4. Six queues at 33152 + n * 128 (head, count, tail, count); group counters at (group + 1) * 256.
void LogState(const uint8_t* base, uint32_t jobs, uint32_t count, uint32_t list) {
  std::string text;
  char part[96];
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t index = Load32(base, list + i * 4);
    if (index > 127) {
      std::snprintf(part, sizeof(part), " [%u: index %u]", i, index);
    } else {
      std::snprintf(part, sizeof(part), " [%u: on %u flag %u event %x]", index, Load32(base, jobs + (index + 8257) * 4),
                    uint32_t(base[jobs + 34000 + index]), Load32(base, jobs + (index + 8484) * 4));
    }
    text += part;
  }
  text += "; queues";
  for (uint32_t n = 0; n < 6; ++n) {
    const uint32_t queue = jobs + 33152 + n * 128;
    const uint32_t head = Load32(base, queue), tail = Load32(base, queue + 8);
    std::snprintf(part, sizeof(part), " [%u: head %x tail %x next %x]", n, head, tail, head ? Load32(base, head) : 0);
    text += part;
  }
  text += "; groups";
  for (uint32_t group = 0; group < 128; ++group) {
    if (const uint32_t left = Load32(base, jobs + (group + 1) * 256)) {
      std::snprintf(part, sizeof(part), " [%u: %u]", group, left);
      text += part;
    }
  }
  REXLOG_WARN("[jobs] state of {:08x}:{}", jobs, text);
}

void Watchdog() {
  constexpr uint32_t kMaxThreads = 32;
  uint32_t last_calls = 0, quiet_looks = 0, wakes = 0, wakes_logged = 0, states = 0;
  auto last_log = std::chrono::steady_clock::now() - std::chrono::seconds(60);
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    std::lock_guard<std::mutex> look(g_watchdog_look);
    if (g_watchdog_stop.load(std::memory_order_acquire)) return;
    const uint32_t calls = g_wake_calls.load(std::memory_order_relaxed);
    if (calls != last_calls) {
      last_calls = calls;
      quiet_looks = 0;
      continue;
    }
    if (++quiet_looks < 4) continue;
    const uint8_t* base = g_base.load(std::memory_order_acquire);
    const uint32_t jobs = g_jobs.load(std::memory_order_acquire);
    rex::system::KernelState* kernel = g_kernel.load(std::memory_order_acquire);
    if (!base || !jobs || !kernel) continue;
    const uint32_t count = Load32(base, jobs + 48);
    const uint32_t list = Load32(base, jobs + 44);
    if (!count || count > kMaxThreads || !list) continue;
    const auto now = std::chrono::steady_clock::now();
    // The state as it was before the first Set of a quiet spell, and again when the spell goes on for a second.
    if ((quiet_looks == 4 || quiet_looks == 20) && (states < 6 || (quiet_looks == 20 && states < 40))) {
      ++states;
      LogState(base, jobs, count, list);
    }
    uint32_t set = 0;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t index = Load32(base, list + i * 4);
      if (index > 127 || !base[jobs + 34000 + index]) continue;
      if (auto event = kernel->object_table()->LookupObject<rex::system::XEvent>(
              Load32(base, jobs + (index + 8484) * 4))) {
        event->Set(0, false);
        ++set;
      }
    }
    if (!set) continue;
    ++wakes;
    if (now - last_log >= std::chrono::seconds(10)) {
      REXLOG_WARN("[jobs] no wake call for {} ms (a lost wake-up, one long job, or an idle game): {} of {} events set by "
                  "the watchdog ({} times so far, {} since the last line)",
                  quiet_looks * 50, set, count, wakes, wakes - wakes_logged);
      wakes_logged = wakes;
      last_log = now;
    }
  }
}

}  // namespace

// renut_app.h: OnClosingEarly and OnShutdown, before the runtime goes.
extern "C" void DiJobsWatchdogStop() {
  g_watchdog_stop.store(true, std::memory_order_release);
  std::lock_guard<std::mutex> look(g_watchdog_look);
}

REX_EXTERN(__imp__sub_8269A510);
REX_HOOK_RAW(sub_8269A510) {
  if (REXCVAR_GET(di_jobs_wake_fence)) {
#if defined(__aarch64__)
    __asm__ volatile("dmb ish" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
  }
  if (REXCVAR_GET(di_jobs_wake_watchdog)) {
    g_wake_calls.fetch_add(1, std::memory_order_relaxed);
    if (g_jobs.load(std::memory_order_relaxed) != ctx.r3.u32) [[unlikely]] {
      g_base.store(base, std::memory_order_release);
      g_kernel.store(REX_KERNEL_STATE(), std::memory_order_release);
      g_jobs.store(ctx.r3.u32, std::memory_order_release);
      // Kept and never joined: detach() is not implemented on the Switch (std::system_error, 2026-12-30), and neither
      // is relied on for call_once.
      if (!g_watchdog_started.exchange(true)) g_watchdog_thread = new std::thread(Watchdog);
    }
  }
  __imp__sub_8269A510(ctx, base);
}
