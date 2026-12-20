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
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(di_jobs_wake_fence, true, "DeadIsland/Fixes",
                    "Full memory barrier before the game's job wake-up (sub_8269A510): fixes the lost wake-up "
                    "freeze (t43)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_8269A510);
REX_HOOK_RAW(sub_8269A510) {
  if (REXCVAR_GET(di_jobs_wake_fence)) {
#if defined(__aarch64__)
    __asm__ volatile("dmb ish" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
  }
  __imp__sub_8269A510(ctx, base);
}
