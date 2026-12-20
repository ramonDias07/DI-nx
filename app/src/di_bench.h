// di-nx (2026-12-13, from td-nx's td_bench.h; the user: the tests as in the other ports, a TESTS tab in the + and - menu with the battery the
// user runs; XMOW's xmow_bench, simplified): the tests come from di_bench.toml beside di.toml; the menu lists them in its
// TESTS tab (game_menu.cpp, rows "#test:<id>"); A starts one and the menu closes. Every test is a played one (the
// controller stays the game's): each step sets its keys and lasts window_s seconds; the corner shows the step, its
// keys and the time (di_overlay.h), and the log a "[di bench]" line at each step. At the end (or A on a test again,
// or the menu's STOP row) every key goes back to the value it had when the test started. Nothing is saved to di.toml.
// Header only (no new .cpp: a CMake change would run the code generation again); UI thread only (the menu's
// input and the overlay's draw both run there).
//
// di_bench.toml:
//   [[test]]
//   id = 1                      # unique, > 0
//   name = "GAMMA COPY"
//   help = "..."                # the menu's help line
//   window_s = 45               # seconds per step
//   repeat = 2                  # the steps list this many times, then the first step once more (end_with_control)
//   end_with_control = true
//   steps = [{ label = "ON", banjo_renut_gamma_upload_once = true }, { label = "OFF", banjo_renut_gamma_upload_once = false }]
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include <toml++/toml.hpp>

#include <rex/cvar.h>
#include <rex/logging.h>

namespace banjo::renut_gpu {
void RelatchTuning();  // banjo_renut_tuning.cpp (the latched switches read again)
}

namespace di::bench {

struct Step {
  std::string label;
  std::vector<std::pair<std::string, std::string>> keys;  // cvar, value as text
};

struct Test {
  int id = 0;
  std::string name, help, error;
  int window_s = 30;
  std::vector<Step> steps;  // already repeated
  int TotalS() const { return int(steps.size()) * window_s; }
};

using Clock = std::chrono::steady_clock;

struct Run {
  bool active = false;
  Test test;
  size_t step = 0;
  Clock::time_point start{}, step_start{};
  std::vector<std::pair<std::string, std::string>> saved;  // every key of the test, its value at the start
  std::string refused;                                     // keys the cvar system refused (shown in the corner)
  std::string end_text;                                    // "DONE" / "STOPPED", shown kEndShowS after the end
  Clock::time_point end_at{};
};

inline constexpr double kEndShowS = 20.0;
inline std::vector<Test> g_tests;
inline std::string g_load_error;  // the whole file's problem (shown as one row)
inline bool g_loaded = false;
inline Run g_run;

inline std::string ValueText(const toml::node& v, bool* ok) {
  *ok = true;
  if (auto b = v.value<bool>(); b && v.is_boolean()) return *b ? "true" : "false";
  if (v.is_integer()) return std::to_string(v.value_or(int64_t(0)));
  if (v.is_floating_point()) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v.value_or(0.0));
    return buf;
  }
  if (v.is_string()) return v.value_or(std::string());
  *ok = false;
  return {};
}

inline std::string Upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

// Reads di_bench.toml beside di.toml once (the menu's rows are built at the menu's start).
inline void Load(const std::filesystem::path& config_file) {
  if (g_loaded) return;
  g_loaded = true;
  const std::filesystem::path file = config_file.parent_path() / "di_bench.toml";
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) return;  // no file: no TESTS tab
  toml::table root;
  try {
    root = toml::parse_file(file.string());
  } catch (const toml::parse_error& e) {
    g_load_error = "DI_BENCH.TOML: " + Upper(std::string(e.description()));
    REXLOG_WARN("[di bench] {}: {}", file.string(), e.description());
    return;
  }
  const toml::array* list = root["test"].as_array();
  if (!list) {
    g_load_error = "DI_BENCH.TOML HAS NO [[test]]";
    return;
  }
  for (const toml::node& node : *list) {
    const toml::table* t = node.as_table();
    if (!t) continue;
    Test p;
    p.id = int((*t)["id"].value_or(int64_t(0)));
    p.name = Upper((*t)["name"].value_or(std::string("TEST")));
    p.help = Upper((*t)["help"].value_or(std::string()));
    p.window_s = std::clamp(int((*t)["window_s"].value_or(int64_t(30))), 5, 1800);
    const int repeat = std::clamp(int((*t)["repeat"].value_or(int64_t(1))), 1, 20);
    const bool end_with_control = (*t)["end_with_control"].value_or(true);
    std::vector<Step> base;
    if (const toml::array* steps = (*t)["steps"].as_array()) {
      for (const toml::node& sn : *steps) {
        const toml::table* st = sn.as_table();
        if (!st) {
          p.error = "A STEP IS NOT A TABLE";
          continue;
        }
        Step step;
        std::string keys_text;
        for (const auto& [k, v] : *st) {
          const std::string key(k.str());
          if (key == "label") {
            step.label = Upper(v.value_or(std::string()));
            continue;
          }
          bool ok = false;
          const std::string text = ValueText(v, &ok);
          if (!ok) {
            p.error = "BAD VALUE FOR " + Upper(key);
            continue;
          }
          if (!rex::cvar::GetFlagInfo(key)) {
            p.error = "UNKNOWN KEY " + Upper(key);
            continue;
          }
          step.keys.emplace_back(key, text);
          keys_text += (keys_text.empty() ? "" : ", ") + key + "=" + text;
        }
        if (step.label.empty()) step.label = keys_text.empty() ? "NO CHANGE" : Upper(keys_text);
        base.push_back(std::move(step));
      }
    }
    if (base.empty() && p.error.empty()) p.error = "NO STEPS";
    if (p.id <= 0 && p.error.empty()) p.error = "NO ID";
    for (int r = 0; r < repeat; ++r) p.steps.insert(p.steps.end(), base.begin(), base.end());
    if (repeat > 1 && end_with_control && !base.empty()) p.steps.push_back(base.front());
    for (const Test& q : g_tests)
      if (q.id == p.id && p.error.empty()) p.error = "DUPLICATE ID " + std::to_string(p.id);
    g_tests.push_back(std::move(p));
  }
  REXLOG_INFO("[di bench] {}: {} test(s)", file.string(), g_tests.size());
}

inline const Test* Find(int id) {
  for (const Test& t : g_tests)
    if (t.id == id) return &t;
  return nullptr;
}

inline bool Set(const std::string& key, const std::string& value) {
  if (rex::cvar::SetFlagByName(key, value)) return true;
  // An init-only key (read once at start) is refused after the start; a test of one would mean nothing.
  return false;
}

inline void ApplyStep() {
  const Step& st = g_run.test.steps[g_run.step];
  std::string refused;
  for (const auto& [k, v] : st.keys)
    if (!Set(k, v)) refused += (refused.empty() ? "" : ", ") + Upper(k);
  banjo::renut_gpu::RelatchTuning();
  g_run.step_start = Clock::now();
  if (!refused.empty()) g_run.refused = refused;
  std::string keys;
  for (const auto& [k, v] : st.keys) keys += " " + k + "=" + v;
  REXLOG_WARN("[di bench] test {} '{}' step {}/{} '{}' started ({} s):{}{}{}", g_run.test.id, g_run.test.name,
              g_run.step + 1, g_run.test.steps.size(), st.label, g_run.test.window_s, keys.empty() ? " no change" : keys,
              refused.empty() ? "" : " - REFUSED: ", refused);
}

inline void Finish(const char* why) {
  if (!g_run.active) return;
  for (const auto& [k, v] : g_run.saved) Set(k, v);
  banjo::renut_gpu::RelatchTuning();
  const int s = int(std::chrono::duration<double>(Clock::now() - g_run.start).count());
  REXLOG_WARN("[di bench] test {} '{}' {} after {}:{:02d}; {} key(s) back to their values", g_run.test.id,
              g_run.test.name, why, s / 60, s % 60, g_run.saved.size());
  g_run.active = false;
  g_run.end_text = why;
  g_run.end_at = Clock::now();
}

// A on a test's row: starts it (another one running stops first); A on the running one stops it.
inline void Toggle(int id) {
  const bool same = g_run.active && g_run.test.id == id;
  if (g_run.active) Finish("STOPPED");
  if (same) return;
  const Test* t = Find(id);
  if (!t || !t->error.empty() || t->steps.empty()) return;
  g_run = Run{};
  g_run.test = *t;
  for (const Step& st : t->steps)
    for (const auto& [k, v] : st.keys) {
      if (std::none_of(g_run.saved.begin(), g_run.saved.end(), [&](const auto& p) { return p.first == k; }))
        g_run.saved.emplace_back(k, rex::cvar::GetFlagByName(k));
    }
  std::string saved;
  for (const auto& [k, v] : g_run.saved) saved += " " + k + "=" + v;
  REXLOG_WARN("[di bench] test {} '{}' starts: {} steps of {} s; the values before it:{}", t->id, t->name,
              t->steps.size(), t->window_s, saved.empty() ? " none" : saved);
  g_run.active = true;
  g_run.start = Clock::now();
  g_run.step = 0;
  ApplyStep();
}

inline bool Running(int id) { return g_run.active && g_run.test.id == id; }

// The overlay's tick (UI thread, ~60 Hz while the overlay draws): the next step when the window is over.
inline void Tick() {
  if (!g_run.active) return;
  const double in_step = std::chrono::duration<double>(Clock::now() - g_run.step_start).count();
  if (in_step < g_run.test.window_s) return;
  if (g_run.step + 1 >= g_run.test.steps.size()) {
    Finish("DONE");
    return;
  }
  ++g_run.step;
  ApplyStep();
}

// True while the corner has a line to show (the test, or its end for kEndShowS).
inline bool Showing() {
  if (g_run.active) return true;
  return !g_run.end_text.empty() &&
         std::chrono::duration<double>(Clock::now() - g_run.end_at).count() < kEndShowS;
}

// "TEST 1 GAMMA COPY - STEP 2/5: OFF - 0:41 OF 0:45 - TOTAL 1:26 OF 3:45"
inline void Line(char* line, size_t size, char* line2, size_t size2) {
  line2[0] = 0;
  if (!g_run.active) {
    std::snprintf(line, size, "TEST %d %s: %s - SETTINGS BACK AS BEFORE", g_run.test.id, g_run.test.name.c_str(),
                  g_run.end_text.c_str());
    return;
  }
  const Clock::time_point now = Clock::now();
  const int in_step = int(std::chrono::duration<double>(now - g_run.step_start).count());
  const int total = int(std::chrono::duration<double>(now - g_run.start).count());
  const int all = g_run.test.TotalS();
  std::snprintf(line, size, "TEST %d %s - STEP %zu/%zu: %s", g_run.test.id, g_run.test.name.c_str(), g_run.step + 1,
                g_run.test.steps.size(), g_run.test.steps[g_run.step].label.c_str());
  std::snprintf(line2, size2, "%d:%02d OF %d:%02d - TOTAL %d:%02d OF %d:%02d%s%s", in_step / 60, in_step % 60,
                g_run.test.window_s / 60, g_run.test.window_s % 60, total / 60, total % 60, all / 60, all % 60,
                g_run.refused.empty() ? "" : " - REFUSED: ", g_run.refused.c_str());
}

}  // namespace di::bench
