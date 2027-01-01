// di-nx (2026-12-11): the corner overlay of lp3-nx (app/src/lp3_overlay.h, commits 7e3e6bb5 and fbdc2a23): an FPS
// counter from the game menu (di_show_fps) and a notice while the game compiles shaders it did not know
// (di_shader_notice), in a corner (di_overlay_corner) while the game menu is closed, with no background (text with a black
// outline). lp3-nx's bench progress lines are left out (its A/B bench is not in di-nx). Header only, included once by
// renut_app.h (no new .cpp: a CMake change would run the code generation again). Drawn by the SDK's ImGuiDrawer on the UI
// thread; it takes no input (NoInputs, NoNav), so it never holds the game's buttons. Its numbers are sampled twice a
// second from atomics the renderer keeps (banjo::renut_gpu::DiFrameTotals, banjo_renut_tuning.cpp); the notice's count
// (plume's g_deko3dCompilesInFlight, via deko3d::CompilesInFlight) four times a second.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <utility>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>

#include "imgui.h"
#include "di_update.h"  // di-nx (2026-12-30, from lp2-nx): Confirm
#include "di_bench.h"  // di-nx (2026-12-13, from td-nx): the TESTS tab's runner (its tick and its line in the corner)
#include <rex/system/xam/signin_seen.h>  // di-nx (2026-12-31, from lp2-nx t103): the online notice's moment
#include "di_online_tip.h"             // di-nx (2026-12-31, from lp2-nx t103)
#include "renut_engine/gpu/banjo_renut_deko3d.h"  // CompilesInFlight (lp3-nx fbdc2a23, the shader notice)
#include "renut_engine/overlays/app_imgui.h"       // AppImGuiReady (port 66)
#include "renut_engine/gpu/backend/render_thread.h"  // ShaderHoldLeft (di-nx t52, shader hold from lp2-nx)

REXCVAR_DECLARE(bool, di_show_fps);           // game_menu.cpp
REXCVAR_DECLARE(int32_t, di_overlay_corner);  // game_menu.cpp
REXCVAR_DECLARE(bool, di_shader_notice);      // game_menu.cpp
REXCVAR_DECLARE(bool, di_online_tip);         // game_menu.cpp

namespace banjo::renut_gpu {
// di-nx (2026-12-11): renut_engine/gpu/banjo_renut_tuning.cpp; monotonic counters since the start (Swaps, GPU time in
// ns, GPU frames).
void DiFrameTotals(uint64_t* swaps, uint64_t* gpu_ns, uint64_t* gpu_frames);
}  // namespace banjo::renut_gpu

namespace di::overlay {

class OverlayDialog final : public rex::ui::ImGuiDialog {
 public:
  static constexpr double kNoticeDoneS = 3.0;     // "NEW SHADERS: DONE" stays this long
  static constexpr double kNoticeRefreshS = 0.25; // the count shown, refreshed 4x a second

  OverlayDialog(rex::ui::ImGuiDrawer* drawer, std::function<bool()> menu_open)
      : rex::ui::ImGuiDialog(drawer), menu_open_(std::move(menu_open)) {}

  // Cheap: called by the drawer at every pump tick (not always: the drawer stops at the first dialog that wants one, so
  // OnDraw updates the notice too). While false the drawer builds no ImGui frame at all.
  bool WantsFrame() const override {
    di::bench::Tick();  // di-nx (2026-12-13, from td-nx): the test's steps go on while the overlay draws nothing else
    // di-nx (2026-12-30, from lp2-nx): a version just installed counts as good once the pump has run 20 s (di_update.cpp).
    static const auto first = std::chrono::steady_clock::now();
    static bool confirmed = false;
    if (!confirmed && std::chrono::steady_clock::now() - first > std::chrono::seconds(20)) {
      confirmed = true;
      di::update::Confirm();
    }
    return REXCVAR_GET(di_show_fps) || UpdateNotice() || di::bench::Showing() || Holding() || TipAlpha() > 0.0f;
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const bool fps_on = REXCVAR_GET(di_show_fps);
    const bool notice = UpdateNotice();
    di::bench::Tick();
    const bool bench = di::bench::Showing();
    const bool hold = Holding();
    const float tip = TipAlpha();  // di-nx (2026-12-31, from lp2-nx t103): the online notice at the main menu
    if (!fps_on && !notice && !bench && !hold && tip <= 0.0f) {
      have_ = false;  // a new baseline next time
      return;
    }
    if (!AppImGuiReady()) return;
    if (menu_open_ && menu_open_()) {  // the game menu is up (or closing): nothing in the corner
      // di-nx (2026-12-31, from lp2-nx t103): the player opened the menu the notice points at: it does not come back
      if (tip_state_ == 1) {
        tip_state_ = 2;
        REXLOG_INFO("[DI overlay] online tip: closed by the game menu");
      }
      return;
    }
    // di-nx t52 (lp2-nx t31): while the game thread waits in the shader hold, the last presented frame (often a half-drawn
    // transition) stays up; black in its place, under the notice. The hold is a loading pause.
    if (hold)
      ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, IM_COL32(0, 0, 0, 255));
    if (tip > 0.0f && !hold) blur::DrawOnlineTip(io, tip);  // di-nx (2026-12-31, from lp2-nx t103)
    if (!fps_on && !notice && !bench) return;
    Sample();
    if (!logged_) {
      logged_ = true;
      REXLOG_INFO("[DI overlay] first drawn: fps counter {}, shader notice {}, corner {}", fps_on ? "on" : "off",
                  REXCVAR_GET(di_shader_notice) ? "on" : "off", int(REXCVAR_GET(di_overlay_corner)));
    }

    const float scale = std::max(1.0f, io.DisplaySize.y / 720.0f);
    // di-nx t52 (lp2-nx t71, the user: the hold's notice in the middle of the screen with a countdown): larger, with the
    // shaders left and an estimate of the seconds left (HoldEta). The corner keeps the FPS line, the test line and the
    // in-game notice.
    const bool centred = notice && notice_ == Notice::kHolding;
    if (centred) DrawHoldNotice(io, scale);
    if (!fps_on && !bench && (!notice || centred)) return;
    const float margin = 8.0f * scale;
    const int corner = std::clamp(int(REXCVAR_GET(di_overlay_corner)), 0, 3);
    const bool right = (corner & 1) != 0, bottom = (corner & 2) != 0;
    ImGui::SetNextWindowPos(ImVec2(right ? io.DisplaySize.x - margin : margin,
                                   bottom ? io.DisplaySize.y - margin : margin),
                            ImGuiCond_Always, ImVec2(right ? 1.0f : 0.0f, bottom ? 1.0f : 0.0f));
    ImGui::PushFont(nullptr, 17.0f * scale);  // ImGui 1.92.5: nullptr keeps the current font, changes the size
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f * scale, 4.0f * scale));  // room for the outline
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 2.0f * scale));
    // lp3-nx (2026-11-28, the user: no background, as X-Men's): NoBackground; the outline keeps the text readable.
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground;
    const float o = std::max(1.0f, std::floor(scale + 0.5f));  // the outline's offset in pixels
    char line[128];
    if (ImGui::Begin("##di_overlay", nullptr, flags)) {
      if (fps_on) {
        if (!valid_) {
          OutlinedText(ImVec4(0.85f, 0.85f, 0.85f, 1.0f), "-- FPS", o);
        } else {
          const ImVec4 col = fps_ >= 29.0   ? ImVec4(0.3f, 1.0f, 0.3f, 1.0f)
                             : fps_ >= 20.0 ? ImVec4(1.0f, 0.9f, 0.2f, 1.0f)
                                            : ImVec4(1.0f, 0.3f, 0.3f, 1.0f);
          if (gpu_ms_ >= 0.0)
            std::snprintf(line, sizeof(line), "%.0f FPS  GPU %.1f ms", fps_, gpu_ms_);
          else
            std::snprintf(line, sizeof(line), "%.0f FPS", fps_);
          OutlinedText(col, line, o);
        }
      }
      if (bench) {  // di-nx (2026-12-13, from td-nx): the TESTS tab's test, its step and time (di_bench.h)
        char line2[128];
        di::bench::Line(line, sizeof(line), line2, sizeof(line2));
        OutlinedText(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), line, o);
        if (line2[0]) OutlinedText(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), line2, o);
      }
      if (notice && !centred) {  // under the FPS line when both are on; alone, in the same corner
        if (notice_ == Notice::kCompiling) {
          std::snprintf(line, sizeof(line), "NEW SHADERS: COMPILING %d - PRESS START (PAUSE) TO LET THEM FINISH",
                        notice_n_);
          OutlinedText(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), line, o);
        } else {
          OutlinedText(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "NEW SHADERS: DONE", o);
        }
      }
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopFont();
  }

 private:
  using Clock = std::chrono::steady_clock;
  // di-nx (2026-12-31, from lp2-nx t103): the online notice when the player reaches the main menu: once a session,
  // kTipDelayS after the game first asks for the sign-in info (PRESS START: signin_seen.h), for kTipShowS, the last
  // second fading. 0 = not shown now. UI thread only (mutable: WantsFrame is const).
  static constexpr double kTipDelayS = 2.5, kTipShowS = 20.0;
  float TipAlpha() const {
    if (tip_state_ == 2) return 0.0f;
    if (tip_state_ == 0) {
      if (!REXCVAR_GET(di_online_tip) ||
          rex::system::xam::g_signin_info_asked.load(std::memory_order_relaxed) == 0)
        return 0.0f;
      tip_state_ = 1;
      tip_at_ = Clock::now();
      REXLOG_INFO("[DI overlay] online tip: the game asked for the sign-in info, shown in {:.1f} s for {:.0f} s",
                  kTipDelayS, kTipShowS);
    }
    const double s = std::chrono::duration<double>(Clock::now() - tip_at_).count() - kTipDelayS;
    if (s >= kTipShowS || !REXCVAR_GET(di_online_tip)) {
      tip_state_ = 2;
      return 0.0f;
    }
    if (s < 0.0) return 0.0f;
    return float(std::clamp(std::min(s / 0.4, kTipShowS - s), 0.0, 1.0));
  }
  mutable int tip_state_ = 0;  // 0 waiting for the main menu, 1 timing or shown, 2 done for this session
  mutable Clock::time_point tip_at_{};

  enum class Notice { kOff, kCompiling, kDone, kHolding };
  mutable bool hold_compiling_ = false;  // di-nx t54: this hold compiled new shaders (else cache only)  // kHolding: di-nx t52 (shader hold)

  static double Seconds(Clock::duration d) { return std::chrono::duration<double>(d).count(); }
  // di-nx t52 (lp2-nx t31): the game thread is held (render_thread.cpp ShaderHold), compiles or not.
  static bool Holding() { return renut::gpu::render_thread::ShaderHoldLeft() >= 0; }

  // lp3-nx (2026-11-28, the user: no background): the text in black at four offsets, then in its colour, at the
  // cursor; the cursor then moves on as after ImGui::Text. Uses the window's current font and size (PushFont above).
  static void OutlinedText(const ImVec4& colour, const char* text, float o) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 shadow = IM_COL32(0, 0, 0, 220);
    dl->AddText(ImVec2(p.x - o, p.y), shadow, text);
    dl->AddText(ImVec2(p.x + o, p.y), shadow, text);
    dl->AddText(ImVec2(p.x, p.y - o), shadow, text);
    dl->AddText(ImVec2(p.x, p.y + o), shadow, text);
    dl->AddText(p, ImGui::ColorConvertFloat4ToU32(colour), text);
    ImGui::Dummy(ImGui::CalcTextSize(text));
  }

  // di-nx t52 (lp2-nx t71): the hold's notice, centred, two lines (title; left and time). UI thread only.
  void DrawHoldNotice(ImGuiIO& io, float scale) {
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::PushFont(nullptr, 30.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * scale, 6.0f * scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 8.0f * scale));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground;
    const float o = std::max(1.0f, std::floor(scale * 1.5f + 0.5f));
    char line[96];
    if (ImGui::Begin("##di_hold_notice", nullptr, flags)) {
      CentredLine(ImVec4(1.0f, 0.7f, 0.2f, 1.0f), hold_compiling_ ? "COMPILING NEW SHADERS" : "LOADING SHADERS", o);
      if (eta_shown_ >= 0)
        std::snprintf(line, sizeof(line), "%d left  -  about %d s", notice_n_, eta_shown_);
      else
        std::snprintf(line, sizeof(line), "%d left  -  estimating time...", notice_n_);
      CentredLine(ImVec4(0.95f, 0.95f, 0.95f, 1.0f), line, o);
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopFont();
  }

  // One line centred in the window's width (the title is the widest, so the window takes its size).
  static void CentredLine(const ImVec4& colour, const char* text, float o) {
    const float avail = ImGui::GetContentRegionAvail().x, w = ImGui::CalcTextSize(text).x;
    if (avail > w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);
    OutlinedText(colour, text, o);
  }

  // di-nx t52 (lp2-nx t71): the hold's time left. Every drop of the count is work done (a rise is new work, not counted); the rate
  // is the work done since the hold began over its time; the estimate shows after 1 s with work done, and the number
  // shown only goes down (one step a second) unless the new estimate is 50% higher (a burst of new shaders).
  void HoldEta(int held, Clock::time_point now) const {
    if (hold_prev_n_ >= 0 && held < hold_prev_n_) hold_done_ += hold_prev_n_ - held;
    hold_prev_n_ = held;
    const double el = Seconds(now - notice_since_);
    if (el < 1.0 || hold_done_ <= 0) return;
    const double eta = double(held) / (double(hold_done_) / el);
    const int want = std::max(1, int(std::ceil(eta)));
    if (eta_shown_ < 0 || want * 2 > eta_shown_ * 3) {
      eta_shown_ = want;
      eta_at_ = now;
      if (eta_first_ < 0) eta_first_ = want, eta_first_el_ = el;
    } else if (want < eta_shown_ && Seconds(now - eta_at_) >= 1.0) {
      eta_shown_ = std::max(want, eta_shown_ - std::max(1, int(Seconds(now - eta_at_))));
      eta_at_ = now;
    } else if (Seconds(now - eta_at_) >= 1.0 && eta_shown_ > 1 && want <= eta_shown_) {
      eta_shown_ -= 1;  // the clock keeps running while the estimate holds
      eta_at_ = now;
    }
  }

  // lp3-nx (2026-11-28, the shader notice): UI thread only (WantsFrame and OnDraw). True while the notice has something
  // to show: compiles in flight, or DONE for kNoticeDoneS after the last one. Off: one cvar read and one relaxed load.
  // di-nx (2026-12-11): lp3-nx's t38 render-thread build count (bb70a15c, RenderBuildsInFlight) is not here: di-nx's
  // pipeline builds run on the prebuild thread (render/pipeline.cpp), whose variants the uam count already covers.
  bool UpdateNotice() const {
    if (!REXCVAR_GET(di_shader_notice)) {
      notice_ = Notice::kOff;
      return false;
    }
    // di-nx t52 (lp2-nx 2026-12-05 / t31, shader hold): the game thread is held at its frame boundary; the notice shows the
    // hold's count (pipelines queued plus compiles) instead of the compiling text. di-nx t54 (the user 18/12: a black
    // screen with no notice in the loading): a hold of cached shaders only shows too, titled LOADING SHADERS.
    if (const int held = renut::gpu::render_thread::ShaderHoldLeft(); held >= 0) {
      const Clock::time_point now = Clock::now();
      if (notice_ != Notice::kHolding) hold_compiling_ = false;
      if (renut::gpu::render_thread::ShaderHoldCompiling()) hold_compiling_ = true;
      if (notice_ != Notice::kHolding) {
        notice_ = Notice::kHolding;
        notice_since_ = notice_n_at_ = now;
        notice_n_ = notice_peak_ = held;
        hold_prev_n_ = held;  // a new estimate per hold
        hold_done_ = 0;
        eta_shown_ = eta_first_ = -1;
        eta_first_el_ = 0.0;
      } else {
        HoldEta(held, now);
        notice_peak_ = std::max(notice_peak_, held);
        if (Seconds(now - notice_n_at_) >= kNoticeRefreshS) {
          notice_n_ = held;
          notice_n_at_ = now;
        }
      }
      return true;
    }
    const int n = banjo::renut_gpu::deko3d::CompilesInFlight();
    if (n > 0) {
      const Clock::time_point now = Clock::now();
      if (notice_ != Notice::kCompiling) {
        notice_ = Notice::kCompiling;
        notice_since_ = notice_n_at_ = now;
        notice_n_ = notice_peak_ = n;
        if (notice_logs_ < 200) {
          ++notice_logs_;
          REXLOG_INFO("[DI overlay] shader notice: compiling ({} in flight)", n);
        }
      } else {
        notice_peak_ = std::max(notice_peak_, n);
        if (Seconds(now - notice_n_at_) >= kNoticeRefreshS) {
          notice_n_ = n;
          notice_n_at_ = now;
        }
      }
      return true;
    }
    if (notice_ == Notice::kCompiling || notice_ == Notice::kHolding) {
      const Clock::time_point now = Clock::now();
      if (notice_ == Notice::kHolding && notice_logs_ < 200) {  // di-nx t52 (lp2-nx t71): how good the countdown was
        ++notice_logs_;
        REXLOG_INFO("[DI overlay] hold countdown: first estimate {} s at {:.1f} s (real left then {:.1f} s); hold {:.1f} "
                    "s, {} done, at most {} waiting", eta_first_, eta_first_el_,
                    Seconds(now - notice_since_) - eta_first_el_, Seconds(now - notice_since_), hold_done_, notice_peak_);
      }
      notice_ = Notice::kDone;
      notice_done_at_ = now;
      if (notice_logs_ < 200) {
        ++notice_logs_;
        REXLOG_INFO("[DI overlay] shader notice: done after {:.1f} s (at most {} in flight)",
                    Seconds(now - notice_since_), notice_peak_);
      }
      return true;
    }
    if (notice_ == Notice::kDone) {
      if (Seconds(Clock::now() - notice_done_at_) < kNoticeDoneS) return true;
      notice_ = Notice::kOff;
    }
    return false;
  }

  // The figures twice a second.
  void Sample() {
    const Clock::time_point now = Clock::now();
    const double since = have_ ? Seconds(now - last_) : 1e9;
    if (have_ && since < 0.5) return;
    uint64_t swaps = 0, gpu_ns = 0, gpu_frames = 0;
    banjo::renut_gpu::DiFrameTotals(&swaps, &gpu_ns, &gpu_frames);
    if (have_ && since < 1.5) {
      fps_ = double(swaps - swaps0_) / since;
      const uint64_t frames = gpu_frames - gpu_frames0_;
      gpu_ms_ = frames ? double(gpu_ns - gpu_ns0_) / 1e6 / double(frames) : -1.0;
      valid_ = true;
    } else {
      valid_ = false;  // the first sample, or not drawn for a while (menu open, HOME): a new baseline
    }
    have_ = true;
    last_ = now;
    swaps0_ = swaps;
    gpu_ns0_ = gpu_ns;
    gpu_frames0_ = gpu_frames;
  }

  std::function<bool()> menu_open_;
  bool have_ = false, valid_ = false, logged_ = false;
  Clock::time_point last_{};
  uint64_t swaps0_ = 0, gpu_ns0_ = 0, gpu_frames0_ = 0;
  double fps_ = 0.0, gpu_ms_ = -1.0;
  // The notice (mutable: WantsFrame is const; UI thread only).
  mutable Notice notice_ = Notice::kOff;
  mutable Clock::time_point notice_since_{}, notice_n_at_{}, notice_done_at_{};
  mutable int notice_n_ = 0, notice_peak_ = 0, notice_logs_ = 0;
  // di-nx t52 (lp2-nx t71): the hold's countdown (HoldEta).
  mutable int hold_prev_n_ = -1, hold_done_ = 0, eta_shown_ = -1, eta_first_ = -1;
  mutable double eta_first_el_ = 0.0;
  mutable Clock::time_point eta_at_{};
};

}  // namespace di::overlay
