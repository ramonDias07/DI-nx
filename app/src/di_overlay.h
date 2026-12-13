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
#include "renut_engine/gpu/banjo_renut_deko3d.h"  // CompilesInFlight (lp3-nx fbdc2a23, the shader notice)
#include "renut_engine/overlays/app_imgui.h"       // AppImGuiReady (port 66)

REXCVAR_DECLARE(bool, di_show_fps);           // game_menu.cpp
REXCVAR_DECLARE(int32_t, di_overlay_corner);  // game_menu.cpp
REXCVAR_DECLARE(bool, di_shader_notice);      // game_menu.cpp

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
  bool WantsFrame() const override { return REXCVAR_GET(di_show_fps) || UpdateNotice(); }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const bool fps_on = REXCVAR_GET(di_show_fps);
    const bool notice = UpdateNotice();
    if (!fps_on && !notice) {
      have_ = false;  // a new baseline next time
      return;
    }
    if (!AppImGuiReady()) return;
    if (menu_open_ && menu_open_()) return;  // the game menu is up (or closing): nothing in the corner
    Sample();
    if (!logged_) {
      logged_ = true;
      REXLOG_INFO("[DI overlay] first drawn: fps counter {}, shader notice {}, corner {}", fps_on ? "on" : "off",
                  REXCVAR_GET(di_shader_notice) ? "on" : "off", int(REXCVAR_GET(di_overlay_corner)));
    }

    const float scale = std::max(1.0f, io.DisplaySize.y / 720.0f);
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
      if (notice) {  // under the FPS line when both are on; alone, in the same corner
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
  enum class Notice { kOff, kCompiling, kDone };

  static double Seconds(Clock::duration d) { return std::chrono::duration<double>(d).count(); }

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

  // lp3-nx (2026-11-28, the shader notice): UI thread only (WantsFrame and OnDraw). True while the notice has something
  // to show: compiles in flight, or DONE for kNoticeDoneS after the last one. Off: one cvar read and one relaxed load.
  // di-nx (2026-12-11): lp3-nx's t38 render-thread build count (bb70a15c, RenderBuildsInFlight) is not here: di-nx's
  // pipeline builds run on the prebuild thread (render/pipeline.cpp), whose variants the uam count already covers.
  bool UpdateNotice() const {
    if (!REXCVAR_GET(di_shader_notice)) {
      notice_ = Notice::kOff;
      return false;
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
    if (notice_ == Notice::kCompiling) {
      const Clock::time_point now = Clock::now();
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
};

}  // namespace di::overlay
