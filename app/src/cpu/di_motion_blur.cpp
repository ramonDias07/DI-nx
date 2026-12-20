// di-nx (t47, 2026-12-17, the user: "the motion blur that was taken out, as a selectable option, easier to test its
// real cost too", then "MOTION BLUR between OFF, HALF and GAME"). The camera motion blur is the game's own pass
// (Data0.pak Data/Postprocess/scene3x.ppfx runs blur_camera_motion_mask.mat + blur_camera_motion.mat when
// f_pp_blur_camera_motion_factor > 0; the factor comes from Data/Scripts/frame_script.scr). Since test 16 the port's
// game_root/di/Data2.pak (the game probes data2..16.pak at boot; a file there replaces Data0.pak's) sets that factor to
// 0, with the lamps / SSAO / DOF changes of tests 17-19 (scripts/di_mb_pak.py off lamps ssao dof).
// di_motion_blur picks the pak opened for Data2.pak (t47b: the blur ones with camonly, not dof: f_pp_blur_on = 0 also
// skipped the camera blur, which is inside its block; t46 showed no blur), built by di_mb_pak.py with lamps ssao:
//   "Off"  -> Data2.pak (off): no blur passes.
//   "Half" -> Data2_mbhalf.pak (half): the game's factor x 0.5; the passes run, so the GPU cost is the game's.
//   "Game" -> Data2_mb.pak (no blur change): the game's own blur.
// The game reads the pak at boot: restart. A missing pak falls back to Data2.pak (NtCreateFile, io_hooks.h): blur off,
// the game's shadows.
#include <rex/cvar.h>
#include <rex/kernel/xboxkrnl/io_hooks.h>

#include <atomic>
#include <cctype>
#include <string>

#include "renut_engine/renut_logging.h"

double DiViewDistanceScale(double numeric);  // di_lod_distance.cpp (menu VIEW DISTANCE)

REXCVAR_DEFINE_STRING(di_motion_blur, "Off", "DeadIsland/Enhancements",
                      "The game's camera motion blur: Off (the port's default, no blur passes), Half (half strength, the "
                      "same GPU cost as Game) or Game. Applies at the next start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// t51 (2026-12-18, the user: "cheaper shadows ... off, reduced, game"): the menu's SHADOWS row, the sun's shadows. The
// same Data2 pak carries it (frame_script.scr, di_mb_pak.py shreduced / shoff), so each blur pak has two shadow
// variants: Data2{,_mb,_mbhalf}{,_sr,_so}.pak. Reduced = one shadow cascade fewer than the map sets (act1a 3 -> 2);
// Off = no sun shadows (the game's own i_shadows_sun_on 0).
REXCVAR_DEFINE_STRING(di_shadows, "Game", "DeadIsland/Enhancements",
                      "The sun's shadows: Game, Reduced (one shadow cascade fewer) or Off. Applies at the next start")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {

bool EndsWithNoCase(const std::string &s, const char *tail) {
  const size_t n = std::char_traits<char>::length(tail);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i)
    if (std::tolower(static_cast<unsigned char>(s[s.size() - n + i])) != std::tolower(static_cast<unsigned char>(tail[i])))
      return false;
  return true;
}

// Called by NtCreateFile (io_hooks.h) with the guest path; true = open the changed path. When that open fails (no
// Data2_mb.pak on the card) NtCreateFile opens the original path, so the game keeps Data2.pak (blur off).
bool RewriteOpenPath(std::string &path) {
  static const std::string mode = [] {
    std::string m = REXCVAR_GET(di_motion_blur);
    for (char &c : m) c = char(std::tolower(static_cast<unsigned char>(c)));
    return m;
  }();
  // t47: Data3.pak = the maps' small-object cull size / 1.5 (scripts/di_vis_pak.py), the menu's VIEW DISTANCE Far;
  // Medium and Original open Data3_medium.pak (/ 1.25) and Data3_original.pak (one unchanged file).
  if (EndsWithNoCase(path, "\\di\\data3.pak")) {
    const double vd = DiViewDistanceScale(1.0);
    const char *vtail = vd < 1.1 ? "_original.pak" : vd < 1.4 ? "_medium.pak" : nullptr;
    RNUT_INFO("[view_distance] scale {:.2f}: Data3{}", vd, vtail ? vtail : ".pak");
    if (!vtail) return false;
    path.replace(path.size() - 4, 4, vtail);
    return true;
  }
  static const std::string shadows = [] {
    std::string m = REXCVAR_GET(di_shadows);
    for (char &c : m) c = char(std::tolower(static_cast<unsigned char>(c)));
    return m;
  }();
  if (!EndsWithNoCase(path, "\\di\\data2.pak")) return false;
  const std::string tail = std::string(mode == "game" ? "_mb" : mode == "half" ? "_mbhalf" : "") +
                           (shadows == "reduced" ? "_sr" : shadows == "off" ? "_so" : "");
  if (tail.empty()) return false;
  path.replace(path.size() - 4, 4, tail + ".pak");  // data2.pak -> data2_mb.pak / data2_mbhalf_sr.pak / data2_so.pak
  static std::atomic<int> told{0};
  if (told.fetch_add(1, std::memory_order_relaxed) < 4)
    RNUT_INFO("[motion_blur] di_motion_blur {}, di_shadows {}: trying '{}' in place of Data2.pak", mode, shadows, path);
  return true;
}

struct Register {
  Register() { rex::kernel::xboxkrnl::SetOpenPathRewriteHook(&RewriteOpenPath); }
} g_register;

}  // namespace
