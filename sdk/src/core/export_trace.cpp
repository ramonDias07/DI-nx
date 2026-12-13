/**
 * @file        export_trace.cpp
 * @brief       export_trace_seconds: which kernel exports and hooks the game calls, and when (PC and Switch)
 *
 * di-nx (2026-12-12): Dead Island on the Switch stops after START on the title screen (the PC goes on to the gamma
 * screen and the device selector). The log only shows the exports that log on their own; this one shows them all:
 * the first call of every REX_HOOK / REX_STUB / REX_EXPORT (one line, at the time it happens) and, every
 * export_trace_seconds, the calls of each in that window (what a stuck game keeps polling).
 *
 * @license     BSD 3-Clause License (the ReXGlue SDK's)
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fmt/format.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/sys_counters.h>

REXCVAR_DEFINE_INT32(export_trace_seconds, 0, "Kernel",
                     "Diagnostic: 0 off. N: every kernel export, stub and hook logs its first call, and every N "
                     "seconds a line lists the calls of each in that window");

namespace rex::syscount {
namespace {
struct TraceEntry {
  const char* name;
  std::atomic<uint64_t> count{0};
  uint64_t last = 0;
};
std::mutex g_trace_mutex;
std::deque<TraceEntry>& TraceEntries() {
  static std::deque<TraceEntry> entries;  // a deque: the counters never move
  return entries;
}

void Reporter(int seconds) {
  std::vector<std::pair<uint64_t, const char*>> window;
  while (true) {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    window.clear();
    {
      std::lock_guard<std::mutex> lock(g_trace_mutex);
      for (TraceEntry& entry : TraceEntries()) {
        const uint64_t now = entry.count.load(std::memory_order_relaxed);
        if (now != entry.last) window.emplace_back(now - entry.last, entry.name);
        entry.last = now;
      }
    }
    std::sort(window.begin(), window.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string list;
    const size_t n = std::min<size_t>(window.size(), 96);
    for (size_t i = 0; i < n; ++i) {
      const char* name = window[i].second;
      if (std::strncmp(name, "__imp__", 7) == 0) name += 7;
      list += fmt::format(" {}:{}", name, window[i].first);
    }
    REXLOG_INFO("[exports] last {} s, {} called:{}{}", seconds, window.size(), list,
                window.size() > n ? " ..." : "");
  }
}
}  // namespace

std::atomic<uint64_t>* ExportTraceCounter(const char* name) {
  const int seconds = REXCVAR_GET(export_trace_seconds);
  if (seconds <= 0) return nullptr;
  static std::once_flag started;
  std::call_once(started, [seconds] {
    REXLOG_INFO("[exports] trace on: first calls, and the calls of each every {} s", seconds);
    // Never joined nor detached: std::thread::detach throws ENOSYS on the Switch (libnx), the first test 6 crash.
    new std::thread([seconds] { Reporter(seconds); });
  });
  std::lock_guard<std::mutex> lock(g_trace_mutex);
  TraceEntry& entry = TraceEntries().emplace_back();
  entry.name = name;
  return &entry.count;
}

void ExportFirstCall(const char* name) {
  if (std::strncmp(name, "__imp__", 7) == 0) name += 7;
  REXLOG_INFO("[exports] first call: {}", name);
}
}  // namespace rex::syscount
