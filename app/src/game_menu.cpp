// blur-nx (2026-11-18): the game menu (game_menu.h).
#include "game_menu.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <string_view>  // di-nx (2026-12-11): TrimPadrao (lp3-nx f661edba)
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <system_error>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/string.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "../../sdk/src/kernel/xam/netplay/lan_relay.h"  // di-nx (2026-12-30, from lp2-nx t93): the server screen
#include "../../sdk/src/kernel/xam/netplay/lan_relay_servers.h"
#include "game_menu_fonts.h"
#include "di_bench.h"  // di-nx (2026-12-13, from td-nx): the TESTS tab (di_bench.toml)
#include "di_clock.h"  // di-nx (2026-12-11, lp3-nx f9734143): the boost rows' (ACTIVE) / (PAUSED) state
#include "di_online_tip.h"  // di-nx (2026-12-31, from lp2-nx t103)
#include "renut_engine/gpu/banjo_renut_tuning.h"  // port 540: MsaaPerMode / SmaaPerMode
#include "game_menu_text.h"  // blur-nx (2026-11-18): the menu's text in the Xbox 360's twelve languages
#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();  // port 436 (Theft4-NX's U21): overlay/overlay_drawer.cpp, the presents that drew the menus
}  // namespace renut::gpu
#endif

#include <rex/system/flags.h>              // rex::system::EffectiveLanguage
#include <rex/system/util/xdbf_utils.h>    // the game's own languages (its XDBF)  // blur-nx (2026-11-18): Dear ImGui's misc/fonts, embedded by CMake (app/CMakeLists.txt)

#if REX_PLATFORM_SWITCH
#include <rex/input/switch/switch_input_driver.h>  // rex::input::nx::RebuildButtonMaps

// libnx's shared font service (switch.h is not included: its types clash with the SDK's). pl.h's PlFontData.
extern "C" {
struct BlurPlFontData {
  uint32_t type, offset, size;
  void* address;
};
uint32_t plInitialize(int service_type);
uint32_t plGetSharedFontByType(BlurPlFontData* font, int shared_font_type);
int RexSwitchApplyFourCoreMode(int on);  // threading_switch.cpp: the forwarder's NPDM written or removed
}
#endif

// di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the Switch's keyboard applet (sdk/src/kernel/xam/xam_ui_switch.cpp, XamShowKeyboardUI's), for the
// GAMERTAG row. Off the Switch it answers kUnavailable.
namespace rex::kernel::xam {
enum class SwitchKeyboardResult { kAccepted, kCancelled, kUnavailable };
SwitchKeyboardResult ShowSwitchKeyboard(const std::u16string& title, const std::u16string& description,
                                        const std::u16string& default_text, uint32_t flags, uint32_t max_chars,
                                        std::u16string& out_text);
}  // namespace rex::kernel::xam
namespace rex::kernel::xam::netplay {
void ApplyGamertag(const std::string& tag);  // di-nx (2026-12-30, from lp2-nx t93): at once
uint64_t OnlineXuid();  // xlive_api.cpp: this console's online XUID (0009...), made once, kept in the SD
}  // namespace rex::kernel::xam::netplay

// blur-nx (2026-11-18): the menu's colour and font, both at once (the font: the atlas made again between frames).
REXCVAR_DEFINE_STRING(menu_color, "Green", "UI",
                      "The game menu's colour: Green, Yellow, Red, Blue, Purple, Pink, Orange, White or Rainbow");
REXCVAR_DEFINE_STRING(menu_font, "System", "UI",
                      "The game menu's font: System (the console's own), Pixel (the debug overlay's ProggyTiny), "
                      "Roboto, Karla or Cousine. The menu changes it at once (the ImGui drawer's RequestFontRebuild)");
// Port 180 (the user, 2026-11-18: the black background's opacity as an option, in the toml and in the menu under the
// font and the colour): the window's black, read at every frame.
REXCVAR_DEFINE_INT32(menu_background_opacity, 80, "UI",
                     "The game menu's black background, in percent opaque: 0 (the game shows through) to 100; 80 by "
                     "default (the user's choice; the menu's first look was 97). The menu changes it at once");

// di-nx (2026-12-11, from lp3-nx 7e3e6bb5; the user there: an FPS counter turned on and off from the quick menu;
// di_overlay.h draws it).
REXCVAR_DEFINE_BOOL(di_show_fps, false, "DI/Overlay",
                    "A small counter in a corner while playing: the game's frames per second and the GPU's time per "
                    "frame, updated twice a second. The quick menu's Settings tab turns it on and off");
REXCVAR_DEFINE_INT32(di_overlay_corner, 0, "DI/Overlay",
                     "The corner of the FPS counter and of the shader notice: 0 top-left, 1 top-right, 2 bottom-left, "
                     "3 bottom-right")
    .range(0, 3);

// di-nx (2026-12-11, from lp3-nx fbdc2a23; the user there: a notice on screen while the game compiles shaders it did not
// know; di_overlay.h).
// di-nx (t52, from lp2-nx 2026-12-05 shader hold): render_thread.cpp ShaderHold.
REXCVAR_DEFINE_BOOL(di_shader_hold, true, "DI/Overlay",
                    "Pauses the game at area loads while the new shaders compile, instead of hitching during play; at "
                    "most 90 s per pause. The quick menu's Settings tab turns it on and off");
REXCVAR_DEFINE_BOOL(di_shader_notice, true, "DI/Overlay",
                    "A line in the overlay's corner while the game compiles shaders it did not have yet (each one can "
                    "hold the game 100-150 ms): how many are left, then DONE for 3 s. Apart from the FPS counter; the "
                    "quick menu's Settings tab turns it on and off");

// di-nx (2026-12-31, from lp2-nx t103): the online notice at the main menu (di_online_tip.h, di_overlay.h).
REXCVAR_DEFINE_BOOL(di_online_tip, true, "DI/Overlay",
                    "A notice at the main menu, once a session: how to choose the gamertag and the server for the "
                    "online co-op (in the console's or the menu's language)");

// blur_keys.cpp: the frame cap from the next frame, and the one in force.
void BlurSetFrameCapLive(int fps);
int BlurFrameCapNow();

namespace blur {

// banjo-nx (2026-11-19): a game's own Settings rows (game_menu.h, SetGameMenuRows).
static GameMenuRowsHook g_game_rows = nullptr;
void SetGameMenuRows(GameMenuRowsHook hook) { g_game_rows = hook; }

namespace {

// ---- Fonts ----------------------------------------------------------------------------------------------------------

ImFont* g_font_small = nullptr;       // for a 720-line display
ImFont* g_font_large = nullptr;       // for a 1080-line one
ImFont* g_font_small_text = nullptr;  // their smaller text (help, descriptions, the footer): baked at its own size, as
ImFont* g_font_large_text = nullptr;  // the Switch's drawer has a fixed atlas (another size would be scaled, blurred)

// Only a font of this context's atlas (the PC draws the app's dialogs with Renut's own ImGui context).
ImFont* InAtlas(const ImGuiIO& io, ImFont* font) {
  return font && io.Fonts && io.Fonts->Fonts.contains(font) ? font : nullptr;
}
ImFont* MenuFont(const ImGuiIO& io) { return InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large : g_font_small); }
// The sizes the fonts are drawn at (the bakes' own, but for Japanese and Chinese, baked at the 720-line sizes only).
float g_size_main[2] = {22.0f, 33.0f};
float g_size_text[2] = {18.0f, 27.0f};
bool g_cjk_sizes_once = false;
float MenuFontSize(const ImGuiIO& io) { return g_size_main[io.DisplaySize.y > 900.0f ? 1 : 0]; }

// The smaller text's font and size this frame (OnDraw sets them): its own font, else the current one at 0.8.
ImFont* g_text_font = nullptr;
float g_text_size = 0.0f;
void PickTextFont(const ImGuiIO& io) {
  ImFont* own = InAtlas(io, io.DisplaySize.y > 900.0f ? g_font_large_text : g_font_small_text);
  g_text_font = own ? own : ImGui::GetFont();
  g_text_size = own ? g_size_text[io.DisplaySize.y > 900.0f ? 1 : 0] : ImGui::GetFontSize() * 0.8f;
}
ImVec2 TextSize(const char* text, float wrap = 0.0f) {
  return g_text_font->CalcTextSizeA(g_text_size, FLT_MAX, wrap, text);
}

// ---- The menu's language ----

int g_lang = 0;  // kMenuTextTable's row in use

const char* Tr(int id) {
  const char* s = kMenuTextTable[g_lang][id];
  return s ? s : kMenuTextTable[0][id];
}
std::string TrS(int id, const char* a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrD(int id, int a) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a);
  return b;
}
std::string TrSD(int id, const char* a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}
std::string TrDD(int id, int a, int d) {
  char b[640];
  std::snprintf(b, sizeof(b), Tr(id), a, d);
  return b;
}

// XLanguage (1 English ... 12 Russian) to the table's row.
int RowOfXLanguage(uint32_t x) {
  static const int kRows[] = {0, 0, 8, 2, 1, 4, 3, 9, 11, 7, 10, 5, 6};
  return x < std::size(kRows) ? kRows[x] : 0;
}

// The Switch button names the file writes, as the menu shows them.
std::string ButtonName(const std::string& raw) {
  if (raw == "PLUS") return "+";
  if (raw == "MINUS") return "-";
  if (raw == "LSTICK") return Tr(C_LSTICK);
  if (raw == "RSTICK") return Tr(C_RSTICK);
  if (raw == "UP") return Tr(C_DPAD_UP);
  if (raw == "DOWN") return Tr(C_DPAD_DOWN);
  if (raw == "LEFT") return Tr(C_DPAD_LEFT);
  if (raw == "RIGHT") return Tr(C_DPAD_RIGHT);
  if (raw == "NONE") return Tr(C_NONE);
  return raw;
}

// ---- Colours: green and black ---------------------------------------------------------------------------------------

const ImVec4 kBlack(0.012f, 0.020f, 0.014f, 0.97f);
const ImVec4 kText(0.880f, 1.000f, 0.900f, 1.00f);
const ImVec4 kTextDim(0.500f, 0.660f, 0.540f, 1.00f);
const ImVec4 kWarn(1.000f, 0.720f, 0.180f, 1.00f);  // the four-core option's warning, and its Off

// blur-nx (2026-11-18, the user: "add a colour change option for the menu UI yellow, red, green, blue, purple, pink,
// orange, white, and rainbow ... the current green should be default"): menu_color. The accent and its shades, set at
// every frame (Rainbow turns through the hues every 12 s); Green is the first menu's colours exactly.
ImVec4 kAccent(0.200f, 0.930f, 0.420f, 1.00f);
ImVec4 kAccentDim(0.090f, 0.420f, 0.190f, 1.00f);
ImVec4 kAccentDark(0.050f, 0.230f, 0.105f, 1.00f);
ImVec4 kPanel(0.030f, 0.060f, 0.038f, 1.00f);
ImVec4 kPending(0.780f, 0.960f, 0.350f, 1.00f);  // a * setting's value for the next start
bool g_rainbow = false;
float g_rainbow_hue = 0.0f;

ImVec4 Hue(float h, float s = 0.72f, float v = 0.97f) {
  ImVec4 c(0, 0, 0, 1);
  ImGui::ColorConvertHSVtoRGB(h - std::floor(h), s, v, c.x, c.y, c.z);
  return c;
}

void SetTheme(const std::string& name, double time) {
  struct Named {
    const char* name;
    float r, g, b;
  };
  static const Named kNamed[] = {
      {"Yellow", 0.98f, 0.86f, 0.20f}, {"Red", 0.96f, 0.27f, 0.25f},    {"Blue", 0.27f, 0.56f, 1.00f},
      {"Purple", 0.67f, 0.42f, 1.00f}, {"Pink", 1.00f, 0.44f, 0.76f},   {"Orange", 1.00f, 0.58f, 0.17f},
      {"White", 0.93f, 0.93f, 0.93f},
  };
  g_rainbow = rex::string::compare_case(name.c_str(), "Rainbow") == 0;
  ImVec4 a(0.200f, 0.930f, 0.420f, 1.0f);
  bool green = !g_rainbow;
  if (g_rainbow) {
    g_rainbow_hue = float(std::fmod(time / 12.0, 1.0));
    a = Hue(g_rainbow_hue);
  } else {
    for (const Named& n : kNamed)
      if (rex::string::compare_case(name.c_str(), n.name) == 0) {
        a = ImVec4(n.r, n.g, n.b, 1.0f);
        green = false;
      }
  }
  if (green) {  // the default: the first menu's own colours
    kAccent = ImVec4(0.200f, 0.930f, 0.420f, 1.00f);
    kAccentDim = ImVec4(0.090f, 0.420f, 0.190f, 1.00f);
    kAccentDark = ImVec4(0.050f, 0.230f, 0.105f, 1.00f);
    kPanel = ImVec4(0.030f, 0.060f, 0.038f, 1.00f);
    kPending = ImVec4(0.780f, 0.960f, 0.350f, 1.00f);
    return;
  }
  auto scale = [&](float f, float base) { return ImVec4(a.x * f + base, a.y * f + base, a.z * f + base, 1.0f); };
  kAccent = a;
  kAccentDim = scale(0.45f, 0.0f);
  kAccentDark = scale(0.24f, 0.0f);
  kPanel = scale(0.06f, 0.015f);
  kPending = ImVec4(a.x * 0.5f + 0.5f, a.y * 0.5f + 0.5f, a.z * 0.5f + 0.38f, 1.0f);  // lighter
}

ImU32 U32(const ImVec4& c, float alpha = 1.0f) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

// Port 180: the window's black at menu_background_opacity (0-100 %; 80 by default, kBlack's own alpha was 0.97).
ImVec4 BackgroundBlack() {
  const int percent = std::clamp(int(REXCVAR_GET(menu_background_opacity)), 0, 100);
  return ImVec4(kBlack.x, kBlack.y, kBlack.z, float(percent) / 100.0f);
}

// ---- The player's file, key by key ----------------------------------------------------------------------------------

struct FileEdit {
  std::string key;
  bool remove = false;
  std::string toml;
};

std::string Trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t");
  size_t b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool LineIsKey(const std::string& line, const std::string& key) {
  const std::string t = Trim(line);
  if (t.size() <= key.size() || t.compare(0, key.size(), key) != 0)
    return false;
  size_t i = key.size();
  while (i < t.size() && (t[i] == ' ' || t[i] == '\t'))
    ++i;
  return i < t.size() && t[i] == '=';
}

bool IsTableLine(const std::string& line, std::string* name) {
  const std::string t = Trim(line);
  if (t.size() < 3 || t.front() != '[' || t.back() != ']')
    return false;
  if (name)
    *name = t.substr(1, t.size() - 2);
  return true;
}

// Each key set (its line replaced, or added at the end of its part) or removed; the rest of the file as it was. A map key
// (input_p1_a) goes in its table ([input_p1] a = ...) when the file has that table, as the shipped files did.
bool UpdateConfigFile(const std::filesystem::path& path, const std::vector<FileEdit>& edits) {
  std::string text;
  {
    // di-nx (2026-12-11, from lp3-nx b82523b8): a file that is there and cannot be read is left alone (it was written
    // again with the edited keys only, the rest of the user's settings lost).
    std::error_code exists_ec;
    bool exists = std::filesystem::exists(path, exists_ec);
    if (exists_ec) {  // the card did not answer: not "there is no file"
      REXLOG_ERROR("game menu: {} could not be looked at ({}): nothing is saved", path.string(), exists_ec.message());
      return false;
    }
    // A save whose two renames both failed left the user's file as .bak only: it comes back before anything else, and
    // nothing is written while it cannot (the write below would hold the edited keys alone and then drop the .bak).
    std::filesystem::path left_backup = path;
    left_backup += ".bak";
    if (!exists && std::filesystem::exists(left_backup, exists_ec)) {
      std::error_code back_ec;
      std::filesystem::rename(left_backup, path, back_ec);
      if (back_ec) {
        REXLOG_ERROR("game menu: {} could not be put back as {}: nothing is saved", left_backup.string(), path.string());
        return false;
      }
      exists = true;
    }
    std::ifstream in(path, std::ios::binary);
    if (in)
      text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    std::error_code size_ec;
    const auto size_on_card = exists ? std::filesystem::file_size(path, size_ec) : 0;
    if (exists && (!in || in.bad() || size_ec || size_on_card != text.size())) {
      REXLOG_ERROR("game menu: {} could not be read whole: nothing is saved", path.string());
      return false;
    }
  }
  const bool crlf = text.find("\r\n") != std::string::npos;
  std::vector<std::string> lines;
  {
    size_t start = 0;
    while (start < text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos)
        end = text.size();
      std::string line = text.substr(start, end - start);
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      lines.push_back(std::move(line));
      start = end + 1;
    }
  }
  for (const FileEdit& e : edits) {
    std::string table, sub = e.key;
    if (e.key.rfind("input_p", 0) == 0 && e.key.size() > 9 && e.key[8] == '_') {
      const std::string want = e.key.substr(0, 8);
      for (const std::string& l : lines) {
        std::string name;
        if (IsTableLine(l, &name) && name == want) {
          table = want;
          sub = e.key.substr(9);
          break;
        }
      }
    }
    // The part: the top (before the first table), or the table's lines.
    size_t begin = 0, end = lines.size();
    if (table.empty()) {
      for (size_t i = 0; i < lines.size(); ++i)
        if (IsTableLine(lines[i], nullptr)) {
          end = i;
          break;
        }
    } else {
      for (size_t i = 0; i < lines.size(); ++i) {
        std::string name;
        if (IsTableLine(lines[i], &name) && name == table) {
          begin = i + 1;
          end = lines.size();
          for (size_t j = begin; j < lines.size(); ++j)
            if (IsTableLine(lines[j], nullptr)) {
              end = j;
              break;
            }
          break;
        }
      }
    }
    bool found = false;
    for (size_t i = begin; i < end; ++i) {
      if (!LineIsKey(lines[i], sub))
        continue;
      found = true;
      if (e.remove)
        lines.erase(lines.begin() + long(i));
      else
        lines[i] = sub + " = " + e.toml;
      break;
    }
    if (!found && !e.remove) {
      size_t at = end;
      while (at > begin && Trim(lines[at - 1]).empty())
        --at;
      lines.insert(lines.begin() + long(at), sub + " = " + e.toml);
    }
  }
  std::string out;
  for (const std::string& l : lines) {
    out += l;
    out += crlf ? "\r\n" : "\n";
  }
  // di-nx (2026-12-11, from lp3-nx b82523b8): the file is never away without a whole copy of it on the card. The new
  // text is written, closed and its size read back before the old file moves to .bak; a full card or a failed write
  // leaves the old file as it was. The Switch's file system renames onto no existing file, so the old one steps aside
  // first; were the game closed between the two renames, the next save puts the .bak back (above).
  std::filesystem::path temporary = path, backup = path;
  temporary += ".tmp";
  backup += ".bak";
  std::error_code ec;
  {
    std::ofstream o(temporary, std::ios::binary | std::ios::trunc);
    if (!o)
      return false;
    o.write(out.data(), std::streamsize(out.size()));
    o.flush();
    const bool written = o.good();
    o.close();
    if (!written || o.fail() || std::filesystem::file_size(temporary, ec) != out.size() || ec) {
      ec.clear();
      std::filesystem::remove(temporary, ec);
      REXLOG_ERROR("game menu: {} could not be written (is the card full?): the settings file is unchanged",
                   temporary.string());
      return false;
    }
  }
  std::filesystem::remove(backup, ec);
  ec.clear();
  const bool had_file = std::filesystem::exists(path, ec);
  ec.clear();
  if (had_file) {
    std::filesystem::rename(path, backup, ec);
    if (ec) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      return false;
    }
  }
  std::filesystem::rename(temporary, path, ec);
  if (ec) {
    std::error_code back;
    if (had_file)
      std::filesystem::rename(backup, path, back);
    std::filesystem::remove(temporary, back);
    return false;
  }
  std::filesystem::remove(backup, ec);
  return true;
}

// ---- The settings ---------------------------------------------------------------------------------------------------

using Setting = GameMenuDialog::Setting;
using Choice = GameMenuDialog::Choice;

Choice C(std::string label, std::string raw, std::string toml) { return {std::move(label), std::move(raw), std::move(toml)}; }
Choice Q(std::string label, std::string raw) {  // a string key: quoted in the file
  std::string toml = "\"" + raw + "\"";
  return {std::move(label), std::move(raw), std::move(toml)};
}
// di-nx (2026-12-11, from lp3-nx f9734143 t50): ON / OFF in English in every menu language (the user there: the
// "Sim/Nao" of the Dragon Ball menu draft's Portuguese row is not wanted next to the English labels).
constexpr const char* kOn = "ON";
constexpr const char* kOff = "OFF";
std::vector<Choice> OnOff() { return {C(kOn, "true", "true"), C(kOff, "false", "false")}; }

// di-nx (2026-12-11, from lp3-nx 8c0acfd4 / f661edba / 66442fcb / c239e07a; the user there: "RESTORE DEFAULTS / FACTORY
// SETTINGS in the release", as XMOW's gow2_menu.cpp): two rows at the end of the Settings tab, each run by A twice.
// RESTORE DEFAULTS puts every row of the menu (and the controls) back to the user's own config: di_padrao.toml beside
// di.toml, else kUserDefaults, else the port's compiled default. FACTORY SETTINGS puts them back to the port's compiled
// defaults. The rows and the "#reset" of the controls tab are actions (IsAction): no value of the file.
constexpr const char* kRestoreKey = "#restore";
constexpr const char* kFactoryKey = "#factory";
struct UserDefault {
  const char* key;
  const char* raw;
};
// di-nx (2026-12-11): there is no Dead Island config of the user's yet; these are lp3-nx v0.3's (CPU BOOST up to 1428,
// docked 1080p, frame cap 30, the FPS counter on), the keys that exist here.
constexpr UserDefault kUserDefaults[] = {
    {"banjo_renut_render_height_handheld", "540"}, {"banjo_renut_dynamic_resolution_handheld", "true"},
    {"banjo_renut_render_height_docked", "720"}, {"banjo_renut_dynamic_resolution_docked", "true"}, {"banjo_renut_smaa", "false"},
    // di-nx (2026-12-14, t20): RESTORE gives the user's own resolutions (render 540 / 720, outputs 720 / 1080)
    {"di_display_height_handheld", "720"}, {"banjo_renut_display_height_docked", "1080"}, {"banjo_renut_upscale_filter", "0"},
    {"banjo_renut_upscale_sharpness", "0"},  // di-nx (2026-12-14, menu standard from XMOW): the new SHARPNESS row
    {"input_xbox_layout", "false"},
    {"frame_cap", "30"}, {"di_show_fps", "true"}, {"di_cpu_boost_mhz", "1428"}, {"di_gpu_boost_mhz", "614"},
    {"banjo_deko3d_compile_wait_boost", "true"},  // di-nx t52 (lp2-nx t69): ON, spans the shader hold
};
const char* UserDefaultOf(const std::string& key) {
  for (const UserDefault& u : kUserDefaults)
    if (key == u.key)
      return u.raw;
  return nullptr;
}
// di-nx (2026-12-11, from lp3-nx f661edba; the user there: "in X-Men and Dragon Ball this needed no build"), as XMOW
// 0.1.39's CargarPadrao: the RESTORE DEFAULTS values from di_padrao.toml beside di.toml, read at each restore: `key =
// value` lines before the first [table], strings quoted, "#" starts a comment. A key it lists wins over kUserDefaults; no
// file: kUserDefaults. A change of the file needs no rebuild and no restart.
std::string TrimPadrao(std::string_view v) {
  const size_t a = v.find_first_not_of(" \t\r\n");
  if (a == std::string_view::npos)
    return {};
  const size_t b = v.find_last_not_of(" \t\r\n");
  return std::string(v.substr(a, b - a + 1));
}
std::map<std::string, std::string> ReadPadrao(const std::filesystem::path& path) {
  std::map<std::string, std::string> out;
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    REXLOG_INFO("game menu: no {}: RESTORE DEFAULTS uses the compiled-in defaults", path.string());
    return out;
  }
  std::string line;
  while (std::getline(in, line)) {
    const std::string t = TrimPadrao(line);
    if (t.empty() || t[0] == '#')
      continue;
    if (t[0] == '[')
      break;
    const size_t eq = t.find('=');
    if (eq == std::string::npos)
      continue;
    const std::string key = TrimPadrao(std::string_view(t).substr(0, eq));
    std::string value = TrimPadrao(std::string_view(t).substr(eq + 1));
    if (!value.empty() && value[0] == '"') {
      std::string text;
      for (size_t i = 1; i < value.size() && value[i] != '"'; ++i) {
        if (value[i] == '\\' && i + 1 < value.size())
          ++i;
        text += value[i];
      }
      value = text;
    } else if (const size_t hash = value.find('#'); hash != std::string::npos) {
      value = TrimPadrao(std::string_view(value).substr(0, hash));
    }
    out[key] = value;
  }
  REXLOG_INFO("game menu: {}: {} key(s) for RESTORE DEFAULTS", path.string(), out.size());
  return out;
}
bool IsAction(const GameMenuDialog::Setting& s) { return !s.key.empty() && s.key[0] == '#'; }
// di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the gamertag row (user_gamertag, sdk user_profile.cpp): A opens the keyboard; its one choice is the
// tag. Xenia's rule (profile_manager.cc IsGamertagValid): 1-15 characters, a letter first, then letters and digits,
// single spaces between words.
constexpr const char* kGamertagKey = "user_gamertag";
constexpr const char* kXuidKey = "#xuid";  // the PROFILE tab's online XUID line (shown only)
// di-nx (2026-12-30, from lp2-nx; lp3-nx t84): online over the internet (sdk xlive_api.cpp / upnp.cpp): on/off, the server (typed on the keyboard, as
// the gamertag) and the router forwarding. Xenia Canary Netplay's public server is the default.
constexpr const char* kOnlineKey = "netplay_online";
constexpr const char* kServerKey = "netplay_api_address";
constexpr const char* kUpnpKey = "netplay_upnp";
constexpr const char* kRelayKey = "netplay_lan_relay";  // di-nx (2026-12-30, from lp2-nx t91)
// di-nx (2026-12-30, from lp2-nx t93): "BRAZIL  host", the port only when it is not the usual one
std::string ServerHost(const rex::kernel::xam::netplay::RelayServer& server) {
  std::string host = server.address;
  if (host.size() > 6 && host.compare(host.size() - 6, 6, ":11451") == 0)
    host.resize(host.size() - 6);
  return host;
}
std::string ServerLabel(const rex::kernel::xam::netplay::RelayServer& server) {
  return std::string(server.country) + "  " + ServerHost(server);
}
bool IsTextKey(const std::string& k) { return k == kGamertagKey || k == kServerKey; }  // A / touch: the keyboard
std::string g_gamertag_refused;  // the last name the keyboard gave that Xenia's rule refuses (shown on the row)
bool GamertagValid(const std::string& t) {
  if (t.empty() || t.size() > 15) return false;
  auto alpha = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); };
  auto alnum = [&](char c) { return alpha(c) || (c >= '0' && c <= '9'); };
  if (!alpha(t[0]) || t.back() == ' ') return false;
  for (size_t i = 1; i < t.size(); ++i) {
    if (t[i] == ' ') {
      if (t[i - 1] == ' ') return false;
    } else if (!alnum(t[i])) {
      return false;
    }
  }
  return true;
}
const GameMenuDialog::Setting* g_restore_confirm = nullptr;  // the restore row waiting for its second A
const GameMenuDialog::Setting* g_restore_done = nullptr;     // the restore row just run (its value says so)

// Port 540 (pgr3-nx's menu rows, 12 languages): the mode in a split row's label (di-nx 2026-12-11: the
// right-stick throttle row's text table went with the row).
struct ModeText {
  const char *handheld, *docked;
};
inline const ModeText kModeText[blur::kMenuLanguages] = {
    {"handheld", "TV"},          {"portable", "TV"},        {"Handheld", "TV"},        {"portatile", "TV"},
    {"portátil", "TV"},          {"przenośny", "TV"},       {"портативный", "ТВ"},     {"portátil", "TV"},
    {"携帯モード", "TVモード"}, {"휴대 모드", "TV 모드"}, {"掌机模式", "电视模式"}, {"掌機模式", "TV模式"},
};

// A row as two, one per console mode (the keys msaa_level_handheld / _docked, banjo_renut_smaa_handheld / _docked): each
// its own value, both with the single row's default (the per-mode keys' defaults are the single keys'). Only when the
// per-mode keys rule (banjo_renut_tuning.cpp: not for a config that sets only the single key, where the single row
// stays and its writes are the ones read) and both keys exist in this build.
[[maybe_unused]] void SplitRow(std::vector<Setting>& s, const std::string& key, bool per_mode, const ModeText& mode) {
  if (!per_mode || !rex::cvar::GetFlagInfo(key + "_handheld") || !rex::cvar::GetFlagInfo(key + "_docked"))
    return;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i].key != key)
      continue;
    Setting h = s[i], d = s[i];
    h.key = key + "_handheld";
    d.key = key + "_docked";
    h.label = s[i].label + " (" + mode.handheld + ")";
    d.label = s[i].label + " (" + mode.docked + ")";
    s[i] = std::move(h);
    s.insert(s.begin() + long(i) + 1, std::move(d));
    return;
  }
}

// di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the PROFILE tab, as Xenia's Create Profile (gamertag box; its Xbox Live: this console's online XUID).
std::vector<Setting> MakeProfile() {
  std::vector<Setting> s;
  if (rex::cvar::GetFlagInfo(kGamertagKey)) {
    Setting x;
    x.label = "GAMERTAG";
    x.key = kGamertagKey;  // di-nx (2026-12-30, from lp2-nx t93): at once
    x.choices = {Q("User", "User")};  // LoadValues puts the current tag here
    x.help = "YOUR NAME FOR THE OTHER PLAYERS: 1 TO 15 CHARACTERS, A LETTER FIRST, THEN "
             "LETTERS, DIGITS AND SINGLE SPACES. TOUCH THE NAME OR PRESS A: THE SWITCH KEYBOARD. A ROOM ALREADY OPEN KEEPS THE OLD NAME. "
             "LEFT AS User: User AND 4 DIGITS OF THIS CONSOLE. TWO PLAYERS WITH THE SAME NAME CANNOT JOIN EACH OTHER";
    s.push_back(std::move(x));
  }
  Setting id;
  id.label = "ONLINE ID (XUID)";
  id.key = kXuidKey;
  char hex[17];
  std::snprintf(hex, sizeof(hex), "%016llX", static_cast<unsigned long long>(rex::kernel::xam::netplay::OnlineXuid()));
  id.choices = {C(hex, hex, hex)};
  id.help = "THIS CONSOLE'S ONLINE ID: MADE ONCE AND KEPT ON THE SD CARD "
            "(netplay_xuid.txt). THE SAVES KEEP THEIR OWN";
  s.push_back(std::move(id));
  auto on_off_row = [&](const char* label, const char* key, int def, std::string help) {
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = label;
    x.key = key;
    x.restart = true;
    x.choices = OnOff();
    x.default_choice = def;  // di-nx (2026-12-30, from lp2-nx t52): the cvar's own default (ONLINE on since t89)
    x.help = std::move(help);
    s.push_back(std::move(x));
  };
  on_off_row("ONLINE", kOnlineKey, 0,
             "SYSTEM LINK WITH OTHER SWITCH CONSOLES RUNNING THIS PORT: ON YOUR OWN NETWORK, OR OVER THE INTERNET WITH THE ROW "
             "BELOW. XBOX LIVE IS NOT SUPPORTED. OFF: NO NETWORK USE AT ALL. TAKEN AT THE NEXT START");
  if (rex::cvar::GetFlagInfo(kRelayKey)) {  // di-nx (2026-12-30, from lp2-nx t91): public switch-lan-play relays that answered on 2026-12-26
    Setting x;
    x.label = "INTERNET SYSTEM LINK";
    x.key = kRelayKey;
    x.choices = {Q("OFF", "")};  // di-nx (2026-12-30, from lp2-nx t93): then every server of lan-play.com's list, in the list's order
    for (const auto& server : rex::kernel::xam::netplay::kRelayServers)
      x.choices.push_back(Q(ServerLabel(server), server.address));
    x.default_choice = 0;
    x.help = "SYSTEM LINK WITH PLAYERS IN OTHER HOUSES, NO PC NEEDED. A: THE LIST OF SERVERS. EVERYONE PICKS THE SAME "
             "SERVER, THEN USES SYSTEM LINK IN THE GAME. WHILE ON, PLAYERS ON YOUR OWN NETWORK ARE NOT REACHED. TAKEN AT "
             "ONCE: CHANGE IT BEFORE YOU MAKE OR SEARCH FOR A ROOM";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-30): lp2-nx's SERVER (netplay_api_address) and UPNP rows are left out: System Link only here, no
  // room server (the user: no Xbox Live for now). The keys stay in di.toml for who wants them.
  return s;
}

std::vector<Setting> MakeSettings(const std::string& file) {
  std::vector<Setting> s;
  auto add = [&](int label, std::string key, bool restart, std::vector<Choice> choices, int def, std::string help,
                 bool always_in_file = true) {
    // renut-ultimate (2026-11-19, port 189; sasrt-nx's): no row for a key this build does not define (Katamari's
    // frame_cap in a port that took app/src/katamari_keys.cpp out; four_core_mode and the Joy-Con keys off the Switch),
    // so a port needs no edit here. The file keeps any such line as it is.
    if (!rex::cvar::GetFlagInfo(key))
      return;
    Setting x;
    x.label = Tr(label);
    x.key = std::move(key);
    x.restart = restart;
    x.choices = std::move(choices);
    x.default_choice = def;
    x.help = std::move(help);
    x.always_in_file = always_in_file;
    s.push_back(std::move(x));
  };
  auto on_off = [] { return OnOff(); };  // di-nx (2026-12-11, lp3-nx f9734143): English ON / OFF (was Tr(C_ON) / Tr(C_OFF))
  // The languages by their own names (the file's value in English).
  // di-nx (2026-12-11, as lp3-nx 925afdd9 t89, the user: only the languages the disc has): Dead Island's game_root/di has
  // DataEn, DataFr, DataDe, DataIt, DataEs and DataPl .pak (text; speech in English only, SpeechEn): English, French,
  // German, Italian, Spanish and Polish. No Russian, Portuguese, Japanese, Korean nor Chinese.
  std::vector<Choice> languages = {Q(Tr(C_SYSTEM), "System")};
  for (int i = 0; i < kMenuLanguages; ++i) {
    const std::string key = kMenuLanguageKeys[i];
    if (key != "English" && key != "French" && key != "German" && key != "Italian" && key != "Spanish" &&
        key != "Polish")
      continue;
    languages.push_back(Q(kMenuLanguageNames[i], kMenuLanguageKeys[i]));
  }
  add(T_LANGUAGE, "language", true, languages, 0, Tr(H_LANGUAGE));
  // pgr3-nx (2026-12-01): "Game" first, the default: the game's own presentation interval (katamari_keys.cpp).
  // di-nx (2026-12-11, lp3-nx f9734143): OFF in English, as the ON / OFF rows.
  add(T_FRAMERATE, "frame_cap", false,
      {Q("Game", "Game"), Q("30 fps", "30"), Q("60 fps", "60"), Q(kOff, "Off")}, 0, Tr(H_FRAMERATE));
  // di-nx (2026-12-14, menu standard from XMOW): its list. 480 is 848x477 here: the internal height is rounded to a
  // multiple of 9 (surfaces.cpp, whole pixels at the game's 640x360 / 320x180 sizes), so 480 cannot be exact.
  add(T_HANDHELD, "banjo_renut_render_height_handheld", false,
      {C("1280x720", "720", "720"), C("1088x612", "612", "612"), C("960x540", "540", "540"),
       C("848x477", "480", "480"), C("640x360", "360", "360")},
      0, Tr(H_HANDHELD));
  // rr6-nx (2026-11-22, the user: "a separate toggle for handheld and docked dynamic resolution"): each mode's switch
  // under its fixed resolution; the help says its range (banjo_renut_dynamic_*_low / _high, as set).
  const auto lines = [](const char *key) { return std::atoi(rex::cvar::GetFlagByName(key).c_str()); };
  // di-nx (2026-12-13, the user via Melhorar Ports, as XMOW): each mode's output under its internal resolution.
  if (rex::cvar::GetFlagInfo("di_display_height_handheld")) {
    Setting x;
    x.label = "HANDHELD OUTPUT RESOLUTION";
    x.key = "di_display_height_handheld";
    x.restart = false;
    // di-nx (2026-12-14, menu standard from XMOW): its list; 1920x1080 is tried and falls back to 1280x720 if the
    // swapchain cannot be made (banjo_renut_tuning.cpp OutputHeightHandheld).
    x.choices = {C("1920x1080 (EXPERIMENTAL)", "1080", "1080"), C("1280x720", "720", "720"), C("1088x612", "612", "612"),
                 C("960x540", "540", "540"), C("854x480", "480", "480"), C("640x360", "360", "360")};
    x.default_choice = 1;  // 1280x720
    x.help = "THE SIZE OF THE IMAGE SENT TO THE SCREEN IN HANDHELD MODE. 1280x720 IS THE SCREEN'S OWN; LOWER SIZES ARE "
             "SCALED UP BY THE CONSOLE (SOFTER). 1920x1080 IS EXPERIMENTAL: IF THE SYSTEM REFUSES IT OR MEMORY IS SHORT, "
             "1280x720 IS USED UNTIL THE NEXT START. THE GAME STILL RENDERS AT THE RESOLUTION ABOVE. APPLIES AT THE NEXT "
             "FRAME.";
    s.push_back(std::move(x));
  }
  add(T_DYN_HANDHELD, "banjo_renut_dynamic_resolution_handheld", false, on_off(), 1,
      TrDD(H_DYN_HANDHELD, lines("banjo_renut_dynamic_handheld_low"), lines("banjo_renut_dynamic_handheld_high")));
  // di-nx (2026-12-14, menu standard from XMOW): its list (480 is 848x477, a multiple of 9, as handheld). Above 1080
  // the renderer has no internal height (banjo_renut_render_height_docked's range ends there).
  add(T_DOCKED, "banjo_renut_render_height_docked", false,
      {C("1920x1080", "1080", "1080"), C("1600x900", "900", "900"), C("1280x720", "720", "720"),
       C("1088x612", "612", "612"), C("960x540", "540", "540"), C("848x477", "480", "480"),
       C("640x360", "360", "360")},
      2, Tr(H_DOCKED));
  if (rex::cvar::GetFlagInfo("banjo_renut_display_height_docked")) {  // di-nx (2026-12-13): see the handheld row
    Setting x;
    x.label = "DOCKED OUTPUT RESOLUTION";
    x.key = "banjo_renut_display_height_docked";
    x.restart = false;
    // di-nx (2026-12-14, menu standard from XMOW): its list; 2560x1440 is tried and falls back to 1920x1080 if the
    // swapchain cannot be made (banjo_renut_tuning.cpp OutputHeightDocked). The HUD is drawn at 1080 from 900 up.
    x.choices = {C("2560x1440 (EXPERIMENTAL)", "1440", "1440"), C("1920x1080", "1080", "1080"),
                 C("1600x900", "900", "900"), C("1280x720", "720", "720"), C("1088x612", "612", "612"),
                 C("960x540", "540", "540"), C("854x480", "480", "480"), C("640x360", "360", "360")};
    x.default_choice = 3;  // 1280x720 (the key's default)
    x.help = "THE SIZE OF THE IMAGE SENT TO THE TV. FROM 1600x900 UP THE HUD, MENUS AND TEXT ARE DRAWN AT 1080 (SHARPER, "
             "MORE GPU MEMORY); LOWER SIZES ARE SCALED UP BY THE TV. 2560x1440 IS EXPERIMENTAL: IF THE SYSTEM REFUSES IT OR "
             "MEMORY IS SHORT, 1920x1080 IS USED UNTIL THE NEXT START. THE GAME STILL RENDERS AT THE RESOLUTION ABOVE. "
             "APPLIES AT THE NEXT FRAME.";
    s.push_back(std::move(x));
  }
  add(T_DYN_DOCKED, "banjo_renut_dynamic_resolution_docked", false, on_off(), 0,
      TrDD(H_DYN_DOCKED, lines("banjo_renut_dynamic_docked_low"), lines("banjo_renut_dynamic_docked_high")));
  // di-nx (2026-12-14, the menu standard's UPSCALER row): the scaling of the 3D image to the output when the internal
  // resolution is lower, both modes, live. di-nx (2026-12-14, menu standard from XMOW): OFF (4, nearest), LINEAR (0,
  // the old BILINEAR), BICUBIC (1, kept as LP2's), CAS (2) and FSR1 (3, EASU + RCAS) from lp3-nx / lp2-nx, and the
  // SHARPNESS row under it (CAS's, banjo_renut_upscale_sharpness).
  if (rex::cvar::GetFlagInfo("banjo_renut_upscale_filter")) {
    Setting x;
    x.label = "UPSCALER";
    x.key = "banjo_renut_upscale_filter";
    x.restart = false;
    x.choices = {C(kOff, "4", "4"), C("LINEAR", "0", "0"), C("BICUBIC", "1", "1"), C("CAS", "2", "2"),
                 C("FSR1", "3", "3")};
    x.default_choice = 1;  // LINEAR (the key's default, 0)
    x.help = "HOW THE 3D IMAGE IS SCALED TO THE OUTPUT RESOLUTION WHEN THE INTERNAL ONE DIFFERS. OFF: NO FILTERING (SHARP "
             "PIXELS). LINEAR: SOFTER, THE CHEAPEST. BICUBIC: SHARPER, A LITTLE MORE GPU. CAS: AMD CONTRAST ADAPTIVE "
             "SHARPENING (SEE SHARPNESS). FSR1: AMD FSR 1 (EASU + RCAS), THE SHARPEST, THE MOST GPU. APPLIES AT THE NEXT "
             "FRAME.";
    s.push_back(std::move(x));
  }
  if (rex::cvar::GetFlagInfo("banjo_renut_upscale_sharpness")) {  // di-nx (2026-12-14, menu standard from XMOW)
    Setting x;
    x.label = "SHARPNESS";
    x.key = "banjo_renut_upscale_sharpness";
    x.restart = false;
    x.choices = {C("0%", "0", "0"), C("25%", "25", "25"), C("50%", "50", "50"), C("75%", "75", "75"),
                 C("100%", "100", "100")};
    x.default_choice = 0;  // 0% (the key's default)
    x.help = "THE EXTRA SHARPENING OF THE CAS UPSCALER (UPSCALER = CAS). 0% IS CAS'S OWN; HIGHER IS SHARPER. APPLIES AT "
             "THE NEXT FRAME.";
    s.push_back(std::move(x));
  }
  // ssasr-nx (2026-11-28, the user: "could we also add an option in the games config in game menu to adjust the gamma
  // or something like that because it's so bright"): ssasr_brightness (present.cpp), -5 darker to +3 brighter, live.
  // Only where the key is defined (the add above skips it elsewhere).
  {
    std::vector<Choice> steps;
    for (int b = -5; b <= 3; ++b)
      steps.push_back(C(b > 0 ? "+" + std::to_string(b) : std::to_string(b), std::to_string(b), std::to_string(b)));
    add(T_BRIGHTNESS, "ssasr_brightness", false, std::move(steps), 5, Tr(H_BRIGHTNESS));  // 0
  }
  // di-nx (2026-12-11, from lp3-nx 95aef6de t88, the user there): ONE rumble row (OFF, 25 to 100 %) instead of on/off:
  // input_rumble_strength (sdk input_system.cpp). input_rumble = false reads as OFF (CurrentRaw); a choice here makes
  // input_rumble true again in memory (Apply) and drops the line from the file (Save). The help is the table's
  // "Controller vibration." in every language.
  add(T_RUMBLE, "input_rumble_strength", false,
      {C(kOff, "0", "0"), C("25%", "25", "25"), C("50%", "50", "50"), C("75%", "75", "75"), C("100%", "100", "100")}, 4,
      Tr(H_RUMBLE));
  // di-nx (2026-12-12, modelo-menu-port LEIA-ME 1.1: mute is a quick-menu row): audio_mute (sdk switch_audio_system.cpp,
  // read live for every buffer). English only, as the FPS counter row.
  if (rex::cvar::GetFlagInfo("audio_mute")) {
    Setting x;
    x.label = "Mute audio";
    x.key = "audio_mute";
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 1;  // Off
    x.help = "No game sound at all while on. Applies live.";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-23, GitHub issue #5): no SMAA and MSAA rows: neither does anything in Dead Island (smaa_after_ps is
  // empty, so SMAA never runs; the game has no multisampled target).
  // di-nx (t47, 2026-12-17, the user: the motion blur taken out, as a selectable option to test its cost):
  // di_motion_blur Off / Half / Game (src/cpu/di_motion_blur.cpp: the pak opened for Data2.pak). Off is the default.
  if (rex::cvar::GetFlagInfo("di_motion_blur")) {
    Setting x;
    x.label = "MOTION BLUR";
    x.key = "di_motion_blur";
    x.restart = true;
    x.choices = {Q(kOff, "Off"), Q("HALF", "Half"), Q("GAME", "Game")};
    x.default_choice = 0;  // Off
    x.help = "THE GAME'S CAMERA MOTION BLUR. OFF (THE PORT'S DEFAULT) SKIPS ITS PASSES AND SAVES GPU TIME; HALF IS HALF "
             "ITS STRENGTH (ON THE SWITCH IT COSTS ABOUT THE SAME AS GAME, ~0.4 MS); GAME IS THE ORIGINAL LOOK. APPLIES AT THE "
             "NEXT START.";
    s.push_back(std::move(x));
  }
  // di-nx (t47, 2026-12-17, the user: the pop-in distance as a menu option, "current, half of the current, original"):
  // di_view_distance Far / Medium / Original (src/cpu/di_lod_distance.cpp). Far (t46's 1.5x) is the default.
  if (rex::cvar::GetFlagInfo("di_view_distance")) {
    Setting x;
    x.label = "VIEW DISTANCE";
    x.key = "di_view_distance";
    x.restart = true;
    x.choices = {Q("ORIGINAL", "Original"), Q("MEDIUM", "Medium"), Q("FAR", "Far")};
    x.default_choice = 2;  // Far
    x.help = "HOW FAR MODELS KEEP THEIR DETAIL AND SMALL OBJECTS AND PLANTS ARE DRAWN. FAR (THE PORT'S DEFAULT) IS 1.5X THE GAME'S "
             "DISTANCES, LESS POP-IN, MORE CPU AND GPU WORK; MEDIUM IS 1.25X; ORIGINAL IS THE GAME'S. SOME POP-IN (E.G. DECK "
             "PLANKS) IS THE ORIGINAL GAME'S AND THIS OPTION DOES NOT CHANGE IT. APPLIES AT THE NEXT START.";
    s.push_back(std::move(x));
  }
  // di-nx (t51, 2026-12-18, the user: "cheaper shadows ... like other ports do, off, reduced, game", world and
  // characters apart as Gears 2 does): SHADOWS = the sun's shadows (di_shadows, di_motion_blur.cpp: one cascade fewer /
  // none); OBJECT SHADOWS = the shadow detail of the world's objects (di_object_shadows, di_lod_distance.cpp: shadow LOD
  // distances; characters keep theirs). Game is the default of both.
  if (rex::cvar::GetFlagInfo("di_shadows")) {
    Setting x;
    x.label = "SHADOWS";
    x.key = "di_shadows";
    x.restart = true;
    x.choices = {Q(kOff, "Off"), Q("REDUCED", "Reduced"), Q("GAME", "Game")};
    x.default_choice = 2;  // Game
    x.help = "THE SUN'S SHADOWS, OF EVERYTHING. GAME IS THE ORIGINAL; REDUCED DRAWS ONE SHADOW LAYER FEWER (FAR SHADOWS "
             "BLURRIER OR GONE, LESS GPU TIME); OFF HAS NO SUN SHADOWS (THE MOST GPU TIME SAVED). APPLIES AT THE NEXT START.";
    s.push_back(std::move(x));
  }
  if (rex::cvar::GetFlagInfo("di_object_shadows")) {
    Setting x;
    x.label = "OBJECT SHADOWS";
    x.key = "di_object_shadows";
    x.restart = true;
    x.choices = {Q(kOff, "Off"), Q("REDUCED", "Reduced"), Q("GAME", "Game")};
    x.default_choice = 2;  // Game
    x.help = "SHADOW DETAIL OF THE WORLD'S OBJECTS (BUILDINGS, PROPS, PLANTS); CHARACTERS KEEP THEIRS. GAME IS THE ORIGINAL; "
             "REDUCED SWITCHES THEM TO SIMPLER SHADOWS AT HALF THE DISTANCE; OFF DROPS THEM ALMOST AT ONCE. APPLIES AT THE "
             "NEXT START.";
    s.push_back(std::move(x));
  }
  // blur-nx (2026-11-18, the user: "make 4 core mode an option ... on by default and a warning that it is highly
  // reccomended to be left on").
  add(T_FOURCORE, "four_core_mode", true, on_off(), 0, Tr(H_FOURCORE));
  add(T_XBOXLAYOUT, "input_xbox_layout", false, on_off(), 0, Tr(H_XBOXLAYOUT));
  add(T_SIDEWAYS, "input_joycon_sideways", false, on_off(), 0, Tr(H_SIDEWAYS));
  add(T_SIDEWAYS_STICK, "input_joycon_sideways_stick", false, on_off(), 0, Tr(H_SIDEWAYS_STICK));
  // di-nx (2026-12-11): port 540's right-stick throttle row (pgr3-nx, a racing game's accelerator) is not in this menu:
  // Dead Island's right stick is the camera, and lp3-nx's menu model has no such row. The key (input_right_stick_throttle,
  // off) still works from di.toml.
  // blur-nx (2026-11-18, the user: "add an option to the config please exposed to the user to change the button config
  // combo to open the menu"): input_menu_combo; any other set in the file shows as it is written.
  add(T_MENUBUTTONS, "input_menu_combo", false,
      // di-nx (2026-12-11, from lp3-nx 44eca055): + and - together first, the default (switch_input_driver.cpp).
      {Q("(+)+(-)", "PLUS+MINUS"), Q("A+B+X+Y+L+R", "A+B+X+Y+L+R"), Q("L+R+(-)", "L+R+MINUS"), Q("L+R+(+)", "L+R+PLUS"),
       Q("ZL+ZR+(-)", "ZL+ZR+MINUS"), Q(Tr(C_STICKS), "LSTICK+RSTICK")},
      0, TrS(H_MENUBUTTONS, file.c_str()));
  // blur-nx (2026-11-18, the user's requests): the menu's colour and font, both at once.
  add(T_MENUCOLOR, "menu_color", false,
      {Q(Tr(C_GREEN), "Green"), Q(Tr(C_YELLOW), "Yellow"), Q(Tr(C_RED), "Red"), Q(Tr(C_BLUE), "Blue"),
       Q(Tr(C_PURPLE), "Purple"), Q(Tr(C_PINK), "Pink"), Q(Tr(C_ORANGE), "Orange"), Q(Tr(C_WHITE), "White"),
       Q(Tr(C_RAINBOW), "Rainbow")},
      0, Tr(H_MENUCOLOR));
  for (Setting& x : s)  // the render targets are made anew for these: once, when the menu closes
    if (x.key == "banjo_renut_render_height_handheld" || x.key == "banjo_renut_render_height_docked" ||
        x.key == "banjo_renut_dynamic_resolution_handheld" || x.key == "banjo_renut_dynamic_resolution_docked" ||
        x.key == "msaa_level" || x.key == "msaa_level_handheld" || x.key == "msaa_level_docked")
      x.apply_on_close = true;
  add(T_MENUFONT, "menu_font", false,
      {Q(Tr(C_SYSTEM), "System"), Q(Tr(C_PIXEL), "Pixel"), Q("Roboto", "Roboto"), Q("Karla", "Karla"),
       Q("Cousine", "Cousine")},
      0, Tr(H_MENUFONT));
  // Port 180 (the user, 2026-11-18): menu_background_opacity, under the colour and the font; Right: more solid.
  {
    std::vector<Choice> opacity;
    for (int p = 0; p <= 100; p += 10)
      opacity.push_back(C(std::to_string(p) + " %", std::to_string(p), std::to_string(p)));
    add(T_MENUOPACITY, "menu_background_opacity", false, std::move(opacity), 8, Tr(H_MENUOPACITY));  // 80 %
  }
  // di-nx (2026-12-11, from lp3-nx 7e3e6bb5): the FPS counter (di_overlay.h). English only (no id in game_menu_text.h).
  if (rex::cvar::GetFlagInfo("di_show_fps")) {
    Setting x;
    x.label = "FPS counter";
    x.key = "di_show_fps";
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 1;  // Off
    x.help = "Frames per second and the GPU's time per frame in a corner while playing (di_overlay_corner in the "
             "config file picks the corner)";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-11, from lp3-nx fbdc2a23): the shader compile notice (di_overlay.h). English only, as the FPS counter row.
  if (rex::cvar::GetFlagInfo("di_shader_notice")) {
    Setting x;
    x.label = "Shader compile notice";
    x.key = "di_shader_notice";
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 0;  // On
    x.help = "A line in the corner while the game compiles new shaders (short hitches): press START to pause and let "
             "them finish";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-31, from lp2-nx t103): the online notice at the main menu (di_online_tip.h). English only, as the
  // rows around.
  if (rex::cvar::GetFlagInfo("di_online_tip")) {
    Setting x;
    x.label = "Online tip at the main menu";
    x.key = "di_online_tip";
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 0;  // On
    x.help = "A short notice when the main menu appears, once each time the game is opened: how to choose the gamertag "
             "and the server for the online co-op";
    s.push_back(std::move(x));
  }
  // di-nx (t52, from lp2-nx 2026-12-05, shader hold): holds the game at the frame boundary while an area's new shaders compile.
  if (rex::cvar::GetFlagInfo("di_shader_hold")) {
    Setting x;
    x.label = "Shader loading pause";
    x.key = "di_shader_hold";
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 0;  // On
    x.help = "Holds the picture while an area's new shaders compile (a longer load, fewer hitches in play)";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-11, from lp3-nx 3d586d7b / f9734143 / 91873ab7, XMOW 0.1.35d's rows): OFFICIAL GPU BOOST (the apm
  // profile), BOOST WITH RAM 1600, CPU BOOST and GPU BOOST (the on-demand ceilings, di_clock_impl.h). English only, live,
  // saved like the other rows. GPU BOOST tops at 768 (the user's rule for every port).
  if (rex::cvar::GetFlagInfo("di_factory_boost")) {
    Setting x;
    x.label = "OFFICIAL GPU BOOST";
    x.key = "di_factory_boost";
    x.restart = false;
    x.choices = on_off();  // 0 ON, 1 OFF
    x.default_choice = 0;  // ON
    x.help = "HANDHELD ONLY. ASKS THE SYSTEM FOR ITS OFFICIAL 460 MHZ GPU MODE: MORE SPEED, MORE BATTERY AND HEAT. DOES NOTHING "
             "DOCKED. NO OVERCLOCK. ON BY DEFAULT. APPLIES LIVE.";
    s.push_back(std::move(x));
  }
  if (rex::cvar::GetFlagInfo("di_factory_ram1600")) {
    Setting x;
    x.label = "BOOST WITH RAM 1600";
    x.key = "di_factory_ram1600";
    x.restart = false;
    x.choices = on_off();  // 0 ON, 1 OFF
    x.default_choice = 0;  // ON
    x.help = "OFFICIAL HANDHELD MODE GPU 460 + RAM 1600 (USED BY COMMERCIAL GAMES). CLEAN AUDIO AT STOCK CPU. APPLIES LIVE.";
    s.push_back(std::move(x));
  }
  if (rex::cvar::GetFlagInfo("di_cpu_boost_mhz")) {
    Setting x;
    x.label = "CPU BOOST";
    x.key = "di_cpu_boost_mhz";
    x.restart = false;
    x.choices = {C(kOff, "0", "0"), C("UP TO 1224", "1224", "1224"), C("UP TO 1428", "1428", "1428"),
                 C("UP TO 1581", "1581", "1581"), C("UP TO 1785", "1785", "1785")};
    x.default_choice = 2;  // UP TO 1428
    x.help = "THE CPU GOES UP TO THIS CLOCK WHEN ITS BUSIEST CORE IS AT 99 % LOAD FOR 1 S; EVERY 3 S THE LOAD IS CHECKED AGAIN AND "
             "IT COMES BACK BY ITSELF AS SOON AS THE NORMAL CLOCK WOULD BE ENOUGH (MORE HEAT AND BATTERY ONLY WHILE IT IS NEEDED). OFF = THE PORT NEVER TOUCHES THE CPU CLOCK. IF SYS-CLK OR HORIZONOC "
             "ALREADY SETS A CLOCK FOR THIS GAME, LEAVE IT OFF. APPLIES LIVE.";
    s.push_back(std::move(x));
  }
  if (rex::cvar::GetFlagInfo("di_gpu_boost_mhz")) {
    Setting x;
    x.label = "GPU BOOST";
    x.key = "di_gpu_boost_mhz";
    x.restart = false;
    x.choices = {C(kOff, "0", "0"), C("UP TO 614", "614", "614"), C("UP TO 768", "768", "768")};
    x.default_choice = 1;  // UP TO 614
    x.help = "THE GPU GOES UP TO THIS CLOCK FROM THE ONE IT HAS (THE OFFICIAL GPU BOOST'S 460, STOCK OR A CLOCK TOOL'S) WHEN ITS "
             "LOAD IS 99 % FOR 1 S; EVERY 3 S THE LOAD IS CHECKED AGAIN AND IT COMES BACK BY ITSELF AS SOON AS THE NORMAL CLOCK "
             "WOULD BE ENOUGH. 614 BY DEFAULT IN HANDHELD; 768 IS "
             "THE DOCKED CLOCK. DOCKED IT ONLY ACTS ABOVE THE DOCKED CLOCK. OFF = THE PORT KEEPS THE GPU WHERE IT IS. APPLIES "
             "LIVE.";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-11, from lp3-nx 5ff17bc0 / ef5454e9): the shader-compile boost (banjo_deko3d_compile_wait_boost, read
  // live by deko3d) next to the clock rows. di-nx t52 (lp2-nx t69): ON by default: it spans the whole shader hold and
  // the CPU BOOST clock thread leaves the clocks alone while it is on (before: OFF, it pulled the CPU BOOST down in lp3-nx).
  if (rex::cvar::GetFlagInfo("banjo_deko3d_compile_wait_boost")) {
    Setting x;
    x.label = "LOAD BOOST";
    x.key = "banjo_deko3d_compile_wait_boost";
    x.restart = false;
    x.choices = on_off();  // 0 ON, 1 OFF
    x.default_choice = 0;  // ON (di-nx t52)
    x.help = "WHILE THE GAME STOPS FOR A NEW SHADER (SHORT HITCHES) THE SYSTEM'S FAST LOAD MODE PUTS THE CPU AT 1785 MHZ AND "
             "THE GPU AT 76.8 MHZ, ONLY UNTIL THE SHADER IS READY: SHORTER HITCHES. OFF = THE CLOCKS STAY AS THEY ARE. APPLIES "
             "LIVE.";
    s.push_back(std::move(x));
  }
  if (g_game_rows)  // banjo-nx (2026-11-19): the game's own rows (game_menu.h)
    g_game_rows(s, g_lang, file);
  // di-nx (2026-12-30, from lp2-nx t96): the log of a bug report without editing di.toml. The file is open at "warn" too.
  if (rex::cvar::GetFlagInfo("log_level")) {
    Setting x;
    x.label = "DIAGNOSTIC LOG";
    x.key = "log_level";
    x.choices = {Q(kOff, "warn"), Q(kOn, "info")};
    x.default_choice = 0;
    x.help = "FOR BUG REPORTS: TURN IT ON, REPEAT THE PROBLEM, CLOSE THE GAME AND SEND THE NEWEST FILE OF THE LOGS FOLDER "
             "(IT HAS YOUR GAMERTAG AND CONSOLE IDS: SEND IT IN PRIVATE). THEN SET IT BACK TO OFF. LIVE.";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-30, from lp2-nx): the update at the start. English only, as the rows around.
  if (rex::cvar::GetFlagInfo("di_update_check")) {
    Setting x;
    x.label = "AUTO UPDATE";
    x.key = "di_update_check";
    x.restart = true;
    x.choices = on_off();  // 0 On, 1 Off
    x.default_choice = 0;  // On
    x.help = "WITH INTERNET, THE GAME LOOKS FOR A NEWER VERSION OF THE PORT WHEN IT OPENS, INSTALLS IT AND OPENS IT. THE OLD ONE "
             "STAYS AS DI-NX.NRO.PREVIOUS.";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-11, from lp3-nx 8c0acfd4 / f661edba): the restore rows, last (English only, as the clock rows).
  for (int factory = 0; factory < 2; ++factory) {
    Setting x;
    x.label = factory ? "FACTORY SETTINGS" : "RESTORE DEFAULTS";
    x.key = factory ? kFactoryKey : kRestoreKey;
    x.choices = {C("PRESS A", "", "")};
    x.help = factory ? "PUTS EVERY SETTING OF THE MENU AND THE CONTROLS BACK TO THE PORT'S ORIGINAL VALUES (NOT YOUR DEFAULTS). "
                       "PRESS A TWICE. SAVED WHEN THE MENU CLOSES; * ROWS APPLY AFTER A RESTART."
                     : "PUTS EVERY SETTING OF THE MENU AND THE CONTROLS BACK TO THE DEFAULTS (DI_PADRAO.TOML BESIDE DI.TOML). "
                       "PRESS A TWICE. SAVED WHEN THE MENU CLOSES; * ROWS APPLY AFTER A RESTART.";
    s.push_back(std::move(x));
  }
  // di-nx (2026-12-12, modelo-menu-port LEIA-ME 1.1, XMOW 1.0.2's kCategories): each row's tab. Settings (the default)
  // keeps the quick rows (language, frame cap, resolutions, rumble, button layout, mute, FPS counter, shader notice, the
  // boosts, the restore rows); the finer rows go to the subject tabs after the controls tab. One tab per row.
  for (Setting& x : s) {
    const std::string& k = x.key;
    if (k == "ssasr_brightness" || k.rfind("banjo_renut_smaa", 0) == 0 || k.rfind("msaa_level", 0) == 0)
      x.tab = GameMenuDialog::kGraphics;
    else if (k == "four_core_mode")
      x.tab = GameMenuDialog::kPerformance;
    else if (k == "input_joycon_sideways" || k == "input_joycon_sideways_stick" || k == "input_menu_combo")
      x.tab = GameMenuDialog::kInput;
    else if (k == "menu_color" || k == "menu_font" || k == "menu_background_opacity")
      x.tab = GameMenuDialog::kMenu;
  }
  // di-nx (2026-12-13, from td-nx; the user: the tests in a TESTS tab of this menu, as the other ports): one row per
  // test of di_bench.toml beside di.toml (di_bench.h, loaded by LoadValues); A starts it and closes the menu, A on the
  // running one stops it.
  if (!di::bench::g_load_error.empty()) {
    Setting x;
    x.label = "TEST FILE";
    x.key = "#test:0";
    x.choices = {C("ERROR", "", "")};
    x.help = di::bench::g_load_error;
    x.tab = GameMenuDialog::kTests;
    s.push_back(std::move(x));
  }
  for (const di::bench::Test& t : di::bench::g_tests) {
    Setting x;
    x.label = std::to_string(t.id) + ". " + t.name;
    x.key = "#test:" + std::to_string(t.id);
    const int total = t.TotalS();
    char len[32];
    std::snprintf(len, sizeof(len), "PRESS A (%d:%02d)", total / 60, total % 60);
    x.choices = {C(t.error.empty() ? len : "ERROR", "", "")};
    x.help = t.error.empty() ? t.help + (t.help.empty() ? "" : " ") +
                                   "A STARTS IT AND CLOSES THE MENU; THE CORNER SHOWS THE STEP AND THE TIME. A ON IT AGAIN "
                                   "STOPS IT. AT THE END EVERY SETTING GOES BACK; NOTHING IS SAVED."
                             : "THIS TEST HAS AN ERROR IN DI_BENCH.TOML: " + t.error;
    x.tab = GameMenuDialog::kTests;
    s.push_back(std::move(x));
  }
  return s;
}

struct XboxButton {
  const char* label;      // as it is (A, LB, ...), or
  int label_id;           // the table's (-1: none)
  const char* suffix;     // input_pN_<suffix>
  const char* by_letter;  // the default Switch button (as the file names it), by letter / by position
  const char* by_position;
};
const XboxButton kXboxButtons[] = {
    {"A", -1, "a", "A", "B"},
    {"B", -1, "b", "B", "A"},
    {"X", -1, "x", "X", "Y"},
    {"Y", -1, "y", "Y", "X"},
    {"LB", -1, "lb", "L", "L"},
    {"RB", -1, "rb", "R", "R"},
    {"LT", -1, "lt", "ZL", "ZL"},
    {"RT", -1, "rt", "ZR", "ZR"},
    {nullptr, X_START, "start", "PLUS", "PLUS"},
    {nullptr, X_BACK, "back", "MINUS", "MINUS"},
    {nullptr, X_LS, "ls", "LSTICK", "LSTICK"},
    {nullptr, X_RS, "rs", "RSTICK", "RSTICK"},
    {nullptr, C_DPAD_UP, "up", "UP", "UP"},
    {nullptr, C_DPAD_DOWN, "down", "DOWN", "DOWN"},
    {nullptr, C_DPAD_LEFT, "left", "LEFT", "LEFT"},
    {nullptr, C_DPAD_RIGHT, "right", "RIGHT", "RIGHT"},
};
constexpr const char* kResetKey = "#reset";

const char* XboxButtonName(const XboxButton& b) { return b.label ? b.label : Tr(b.label_id); }

std::vector<Setting> MakeControls(int player) {
  std::vector<Choice> buttons = {Q(Tr(C_DEFAULT), "")};
  for (const char* raw : {"A", "B", "X", "Y", "L", "R", "ZL", "ZR", "PLUS", "MINUS", "LSTICK", "RSTICK", "UP", "DOWN",
                          "LEFT", "RIGHT", "SL", "SR", "NONE"})
    buttons.push_back(Q(ButtonName(raw), raw));
  std::vector<Setting> s;
  for (const XboxButton& b : kXboxButtons) {
    Setting x;
    x.label = std::string("Xbox ") + XboxButtonName(b);
    x.key = "input_p" + std::to_string(player + 1) + "_" + b.suffix;
    x.restart = false;
    x.always_in_file = false;
    x.choices = buttons;
    x.default_choice = 0;
    x.help = TrSD(H_CONTROL, XboxButtonName(b), player + 1);
    s.push_back(std::move(x));
  }
  Setting reset;
  reset.label = Tr(R_RESET);
  reset.key = kResetKey;
  reset.choices = {C(Tr(R_PRESS), "", "")};
  reset.help = TrD(H_RESET, player + 1);
  s.push_back(std::move(reset));
  return s;
}

int FindChoice(const Setting& s, const std::string& raw) {
  for (size_t i = 0; i < s.choices.size(); ++i)
    if (rex::string::compare_case(s.choices[i].raw.c_str(), raw.c_str()) == 0)
      return int(i);
  return -1;
}

std::string CurrentRaw(const Setting& s) {
  if (s.key == "frame_cap") {
    const int fps = BlurFrameCapNow();
    return fps <= 0 ? "Off" : std::to_string(fps);
  }
  // di-nx (2026-12-11, from lp3-nx 95aef6de): input_rumble = false (an old config) reads as OFF of the strength row.
  if (s.key == "input_rumble_strength" && rex::cvar::GetFlagByName("input_rumble") == "false")
    return "0";
  return rex::cvar::GetFlagByName(s.key);
}

const ImGuiKey kGamepadKeys[] = {
    ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadFaceLeft,
    ImGuiKey_GamepadDpadUp,   ImGuiKey_GamepadDpadDown,  ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
    ImGuiKey_GamepadL1,       ImGuiKey_GamepadR1,        ImGuiKey_GamepadL2,       ImGuiKey_GamepadR2,
    ImGuiKey_GamepadStart,    ImGuiKey_GamepadBack,      ImGuiKey_GamepadL3,       ImGuiKey_GamepadR3,
    ImGuiKey_Escape,          ImGuiKey_F8,               ImGuiKey_Enter,
};

bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, ImGuiKey c = ImGuiKey_None, bool repeat = true) {
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat)) ||
         (c != ImGuiKey_None && ImGui::IsKeyPressed(c, repeat));
}

// di-nx (2026-12-11, from lp3-nx 95aef6de): Dead Island on the Xbox 360 has no local co-op (online only), so only player
// 1's controls tab is shown. The enum keeps all four tabs (and controls_[4], the p2-p4 keys of the file): the tab indices
// 2..5 are kP1..kP4, those from 2 + kLocalPlayers are hidden (GameMenuDialog::TabHidden).
constexpr int kLocalPlayers = 1;
// di-nx (2026-12-12): the player tabs (their rows are controls_[tab - kP1]); the subject tabs come after them.
bool IsControlsTab(int i) { return i >= GameMenuDialog::kP1 && i <= GameMenuDialog::kP4; }

// The tabs' names in the menu's language (DrawTabs).
std::string TabName(int i) {
  switch (i) {
    case GameMenuDialog::kSettings: return Tr(T_TAB_SETTINGS);
    case GameMenuDialog::kAchievements: return Tr(T_TAB_ACHIEVEMENTS);
    case GameMenuDialog::kGraphics: return Tr(T_TAB_GRAPHICS);
    case GameMenuDialog::kPerformance: return Tr(T_TAB_PERFORMANCE);
    case GameMenuDialog::kInput: return Tr(T_TAB_INPUT);
    case GameMenuDialog::kMenu: return Tr(T_TAB_MENU);
    case GameMenuDialog::kTests: return "TESTS";  // di-nx (2026-12-13, from td-nx)
    case GameMenuDialog::kProfile: return "Profile";  // di-nx (2026-12-30, from lp2-nx t52): English only
    default: return TrD(T_TAB_CONTROLS, i - GameMenuDialog::kP1 + 1);
  }
}

}  // namespace

const char* GameMenuText(int id) { return Tr(id); }  // banjo-nx (2026-11-19): game_menu.h
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file) {
  const int saved = g_lang;
  g_lang = language_row >= 0 && language_row < kMenuLanguages ? language_row : 0;
  std::vector<GameMenuDialog::Setting> rows = MakeSettings(file);
  g_lang = saved;
  return rows;
}
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s) { return CurrentRaw(s); }

// ---- Fonts ----------------------------------------------------------------------------------------------------------

int g_tip_row = 0;  // di-nx (2026-12-31, from lp2-nx t103): di::tip::kTexts' row the fonts were made for (AddGameMenuFonts)

// di-nx (2026-12-31, from lp2-nx t103): a panel at the bottom right (lp2: top right), in the
// menu's colours and smaller font, three paragraphs. No window and no input: the foreground draw list. UI thread, inside
// a frame (di_overlay.h's OnDraw).
void DrawOnlineTip(ImGuiIO& io, float alpha) {
  PickTextFont(io);
  if (!g_text_font || alpha <= 0.0f)
    return;
  const di::tip::Text& t = di::tip::kTexts[g_tip_row];
  const float w = io.DisplaySize.x * 0.46f, pad = g_text_size * 0.75f, gap = g_text_size * 0.45f, wrap = w - 2.0f * pad;
  const ImVec2 s0 = TextSize(t.title, wrap), s1 = TextSize(t.line1, wrap), s2 = TextSize(t.line2, wrap);
  const float h = pad * 2.0f + s0.y + gap + s1.y + gap + s2.y;
  // di-nx (2026-12-31, the user's screenshot): Dead Island's main menu is in the middle at the top (CONTINUE, PLAY,
  // OPTIONS, EXTRAS) and the panel at lp2's place (y 17 %) covered it: here it sits at the bottom right, above the
  // game's version text.
  const ImVec2 a(io.DisplaySize.x * 0.97f - w, io.DisplaySize.y * 0.86f - h), b(a.x + w, a.y + h);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const float round = g_text_size * 0.35f;
  dl->AddRectFilled(a, b, U32(kBlack, 0.92f * alpha), round);
  dl->AddRect(a, b, U32(kAccent, alpha), round, 0, std::max(1.0f, io.DisplaySize.y / 720.0f * 1.5f));
  float y = a.y + pad;
  dl->AddText(g_text_font, g_text_size, ImVec2(a.x + pad, y), U32(kAccent, alpha), t.title, nullptr, wrap);
  y += s0.y + gap;
  dl->AddText(g_text_font, g_text_size, ImVec2(a.x + pad, y), U32(kText, alpha), t.line1, nullptr, wrap);
  y += s1.y + gap;
  dl->AddText(g_text_font, g_text_size, ImVec2(a.x + pad, y), U32(kText, alpha), t.line2, nullptr, wrap);
}

void AddGameMenuFonts(ImFontAtlas* atlas) {
  if (!atlas)
    return;
  // blur-nx (2026-11-18, the user: "add a couple font options as well for the UI including the debug pixelly font but
  // keep the current as default"): menu_font, baked at start (the Switch's drawer has a fixed atlas). The others are
  // Dear ImGui's own (misc/fonts: game_menu_fonts.h, made by CMake), kept in the NRO.
  // The glyphs: Latin (with Latin Extended-A), Cyrillic, punctuation and the CJK forms the texts use; every character
  // of the menu's texts in its language at start (the language key, "System" the console's) and the languages' own
  // names; Japanese and Chinese: their common characters too (the game's achievements in them).
  static ImVector<ImWchar> s_ranges;
  {
    static const ImWchar kBase[] = {0x0020, 0x017F, 0x0400, 0x045F, 0x2010, 0x2027, 0x2190, 0x2193, 0x25B2, 0x25C0,
                                    0x3000, 0x303F, 0xFF01, 0xFF5E, 0};
    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(kBase);
    const int lang = RowOfXLanguage(rex::system::EffectiveLanguage());
    for (int i = 0; i < kMenuTextCount; ++i)
      if (kMenuTextTable[lang][i])
        builder.AddText(kMenuTextTable[lang][i]);
    for (const char* n : kMenuLanguageNames)
      builder.AddText(n);
    {  // di-nx (2026-12-31, from lp2-nx t103): the online notice's characters, in this row (di_online_tip.h)
      g_tip_row = lang >= 0 && lang < di::tip::kRows ? lang : 0;
      const di::tip::Text& tip = di::tip::kTexts[g_tip_row];
      builder.AddText(tip.title);
      builder.AddText(tip.line1);
      builder.AddText(tip.line2);
    }
    if (lang == 8)
      builder.AddRanges(atlas->GetGlyphRangesJapanese());
    if (lang == 10 || lang == 11)
      builder.AddRanges(atlas->GetGlyphRangesChineseSimplifiedCommon());
    s_ranges.clear();
    builder.BuildRanges(&s_ranges);
    g_cjk_sizes_once = lang >= 8;
  }
  const ImWchar* kRanges = s_ranges.Data;
  const std::string& name = REXCVAR_GET(menu_font);
  auto is = [&](const char* n) { return rex::string::compare_case(name.c_str(), n) == 0; };
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;  // static data, or the system's shared memory
  config.OversampleH = 2;
  config.OversampleV = 1;
  const void* data = nullptr;
  int size = 0;
  float sizes[4] = {22.0f, 33.0f, 18.0f, 27.0f};  // the rows' and the smaller text's, for 720 and 1080 lines
  if (is("Pixel")) {
    // ProggyTiny (10 px) at 2x and 3x, whole pixels (the debug overlay's font).
    data = kMenuFontProggyTiny;
    size = int(sizeof(kMenuFontProggyTiny));
    config.OversampleH = 1;
    config.PixelSnapH = true;
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 20.0f, sizes[3] = 30.0f;
  } else if (is("Roboto")) {
    data = kMenuFontRoboto, size = int(sizeof(kMenuFontRoboto));
  } else if (is("Karla")) {
    data = kMenuFontKarla, size = int(sizeof(kMenuFontKarla));
  } else if (is("Cousine")) {
    data = kMenuFontCousine, size = int(sizeof(kMenuFontCousine));
    sizes[0] = 20.0f, sizes[1] = 30.0f, sizes[2] = 17.0f, sizes[3] = 25.0f;
  }
#if REX_PLATFORM_SWITCH
  plInitialize(0 /* PlServiceType_User */);  // for the shared fonts (System, and the merged ones)
  if (!data) {  // System (the default): the console's shared font
    BlurPlFontData font{};
    if (plGetSharedFontByType(&font, 0 /* PlSharedFontType_Standard */) == 0 && font.address && font.size) {
      data = font.address;
      size = int(font.size);
    }
  }
#endif
  if (!data) {  // no system font (the PC): Roboto
    data = kMenuFontRoboto;
    size = int(sizeof(kMenuFontRoboto));
  }
  void* bytes = const_cast<void*>(data);
  g_size_main[0] = sizes[0], g_size_main[1] = sizes[1], g_size_text[0] = sizes[2], g_size_text[1] = sizes[3];
  // The console's fonts merged in for the glyphs the chosen one lacks (Cyrillic, CJK, the languages' own names): the
  // standard (Latin, Cyrillic, Japanese), Korean, and the two Chinese ones.
  auto add = [&](float px) {
    ImFont* f = atlas->AddFontFromMemoryTTF(bytes, size, px, &config, kRanges);
#if REX_PLATFORM_SWITCH
    for (int type : {0 /* Standard */, 4 /* KO */, 1 /* ChineseSimplified */, 3 /* ChineseTraditional */}) {
      BlurPlFontData shared{};
      if (plGetSharedFontByType(&shared, type) != 0 || !shared.address || !shared.size || shared.address == data)
        continue;
      ImFontConfig merge = config;
      merge.MergeMode = true;
      merge.FontDataOwnedByAtlas = false;
      merge.PixelSnapH = false;
      merge.OversampleH = 2;
      atlas->AddFontFromMemoryTTF(shared.address, int(shared.size), px, &merge, kRanges);
    }
#endif
    return f;
  };
  // Japanese and Chinese (thousands of characters) at the 720-line sizes only; a 1080-line display scales them.
  g_font_small = add(sizes[0]);
  g_font_small_text = add(sizes[2]);
  g_font_large = g_cjk_sizes_once ? g_font_small : add(sizes[1]);
  g_font_large_text = g_cjk_sizes_once ? g_font_small_text : add(sizes[3]);
}

// ---- The dialog -----------------------------------------------------------------------------------------------------

GameMenuDialog::GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                               std::function<rex::Runtime*()> runtime,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer)
    : rex::ui::ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      runtime_(std::move(runtime)),
      immediate_drawer_(std::move(immediate_drawer)) {
  rex::ui::RegisterBind("bind_game_menu", "F8", "Open or close the game menu (+ and - together on the Switch)",
                        [this] { Toggle(); });
}

GameMenuDialog::~GameMenuDialog() {
  rex::ui::UnregisterBind("bind_game_menu");
  if (state_ != State::kClosed)
    rex::ui::SetGameInputBlocked(false);
}

void GameMenuDialog::Toggle() {
  if (state_ == State::kClosed)
    Open();
  else if (state_ == State::kOpening || state_ == State::kOpen)
    BeginClose();
}

void GameMenuDialog::Open() {
  // The menu's language: the game's (the language key's choice, "System" the console's), as the game shows it: its own
  // data's language for that one (English when the game lacks it). The rows take it at their first open, and again
  // when it differs (the game's data may load after a first open).
  const int lang = UiLanguage();
  if (!loaded_ || lang != g_lang) {
    g_lang = lang;
    if (loaded_)
      Relabel();
  }
  LoadValues();
  ach_card_ = false;  // di-nx (2026-12-11, from lp3-nx 95aef6de): opens on the list
  server_list_ = false;
  tab_ = kSettings;   // di-nx (2026-12-12, modelo-menu-port LEIA-ME 1.1): the menu always opens on SETTINGS
  g_restore_confirm = g_restore_done = nullptr;  // di-nx (2026-12-11, from lp3-nx 8c0acfd4): a pending restore is cancelled
  rex::ui::SetGameInputBlocked(true);
  state_ = State::kOpening;
  scroll_to_row_ = true;
  draws_since_open_ = 0;  // port 436
  REXLOG_INFO("game menu: open");
}

void GameMenuDialog::BeginClose() {
  // The heavy live settings (the resolutions, MSAA) take their last choice now, once.
  for (Setting& s : settings_)
    if (s.apply_on_close && s.dirty)
      Apply(s);
  Save();
  state_ = State::kClosing;
  REXLOG_INFO("game menu: closed");
}

int GameMenuDialog::UiLanguage() const {
  uint32_t lang = rex::system::EffectiveLanguage();
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  if (runtime && runtime->kernel_state()) {
    const auto db = runtime->kernel_state()->title_xdbf();
    if (db.is_valid())
      lang = uint32_t(db.GetExistingLanguage(static_cast<rex::system::XLanguage>(lang)));
  }
  return RowOfXLanguage(lang);
}

void GameMenuDialog::Relabel() {
  auto copy = [](std::vector<Setting>& to, const std::vector<Setting>& from) {
    for (size_t i = 0; i < to.size() && i < from.size(); ++i) {
      to[i].label = from[i].label;
      to[i].help = from[i].help;
      for (size_t j = 0; j < to[i].choices.size() && j < from[i].choices.size(); ++j)
        to[i].choices[j].label = from[i].choices[j].label;
    }
  };
  copy(settings_, MakeSettings(config_path_.filename().string()));
  for (int p = 0; p < 4; ++p)
    copy(controls_[p], MakeControls(p));
}

void GameMenuDialog::LoadValues() {
  if (!loaded_) {
    di::bench::Load(config_path_);  // di-nx (2026-12-13, from td-nx): di_bench.toml beside di.toml
    settings_ = MakeSettings(config_path_.filename().string());
    profile_ = MakeProfile();
    for (int p = 0; p < 4; ++p)
      controls_[p] = MakeControls(p);
  }
  auto load = [&](Setting& s) {
    if (IsAction(s))  // di-nx (2026-12-11, lp3-nx 8c0acfd4): #reset, #restore, #factory
      return;
    // A * setting keeps what was chosen for the next start; the others show what the game runs with now.
    if (loaded_ && (s.restart || s.dirty))
      return;
    const std::string raw = CurrentRaw(s);
    if (IsTextKey(s.key))
      s.choices = {Q(raw, raw)};  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the row's one choice is the tag (t84: or the server)
    s.value = FindChoice(s, raw);
    if (s.value < 0)
      s.custom = raw;
    if (!loaded_)
      s.running = s.value;
  };
  for (Setting& s : settings_)
    load(s);
  for (Setting& s : profile_)
    load(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      load(s);
  loaded_ = true;
}

void GameMenuDialog::Change(Setting& s, int step) {
  if (s.key.rfind("#test:", 0) == 0) {  // di-nx (2026-12-13, from td-nx): the TESTS tab (di_bench.h)
    if (step == 0)
      return;
    const int id = std::atoi(s.key.c_str() + 6);
    const bool was = di::bench::Running(id);
    di::bench::Toggle(id);
    if (!was && di::bench::Running(id))
      BeginClose();  // the test is played: the menu out of the way
    return;
  }
  // di-nx (2026-12-11, from lp3-nx 8c0acfd4 / f661edba / 66442fcb): RESTORE DEFAULTS / FACTORY SETTINGS, A twice.
  if (s.key == kRestoreKey || s.key == kFactoryKey) {
    if (g_restore_confirm != &s) {  // the first A: the second one runs it
      g_restore_confirm = &s;
      g_restore_done = nullptr;
      return;
    }
    g_restore_confirm = nullptr;
    const bool factory = s.key == kFactoryKey;
    const std::map<std::string, std::string> padrao =
        factory ? std::map<std::string, std::string>{} : ReadPadrao(config_path_.parent_path() / "di_padrao.toml");
    int changed = 0;
    auto restore = [&](Setting& b) {
      if (IsAction(b))
        return;
      int target = b.default_choice;  // the controls: their Default row
      if (b.key.rfind("input_p", 0) != 0) {
        const auto from_file = padrao.find(b.key);
        const char* user = factory ? nullptr : UserDefaultOf(b.key);
        const rex::cvar::FlagEntry* info = rex::cvar::GetFlagInfo(b.key);
        const std::string raw = from_file != padrao.end() ? from_file->second
                                : user                    ? std::string(user)
                                : info                    ? info->default_value
                                                          : std::string();
        target = FindChoice(b, raw);
        if (target < 0) {
          REXLOG_WARN("game menu: restore {}: \"{}\" is none of the row's values, left as it is", b.key, raw);
          return;
        }
      }
      if (b.value == target)
        return;
      b.value = target;
      b.dirty = true;
      ++changed;
      if (!b.apply_on_close)
        Apply(b);
    };
    for (Setting& b : settings_)
      restore(b);
    for (auto& player : controls_)
      for (Setting& b : player)
        restore(b);
    g_restore_done = &s;
    REXLOG_INFO("game menu: {}: {} setting(s) changed", factory ? "factory settings" : "restore defaults", changed);
    return;
  }
  g_restore_confirm = g_restore_done = nullptr;
  if (s.key == kRelayKey) {  // di-nx (2026-12-30, from lp2-nx t93): the server screen
    server_sel_ = s.value - 1;  // OFF, or an address of the file's own that is not in the list: the first row
    if (server_sel_ < 0)
      server_sel_ = -1;
    server_list_ = true;
    scroll_to_row_ = true;
    rex::kernel::xam::netplay::RelayScan();
    return;
  }
  if (s.key == kXuidKey)
    return;  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): shown only
  if (s.key == kGamertagKey) {  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the keyboard (blocks this frame until it closes)
    if (step == 0)  // A, or a touch anywhere on the row's value (its arrows too): the keyboard
      return;
    const std::string old = s.choices.empty() ? std::string("User") : s.choices[0].raw;
    std::u16string out;
    const auto r = rex::kernel::xam::ShowSwitchKeyboard(
        u"Gamertag", u"1-15 characters: a letter first, then letters, digits and single spaces",
        std::u16string(old.begin(), old.end()), 0, 15, out);
    if (r != rex::kernel::xam::SwitchKeyboardResult::kAccepted)
      return;
    std::string tag;
    for (char16_t c : out)
      tag.push_back(c < 0x80 ? char(c) : '?');
    if (!GamertagValid(tag)) {
      g_gamertag_refused = tag.empty() ? std::string("(EMPTY)") : tag;
      REXLOG_WARN("game menu: gamertag \"{}\" refused (Xenia's rule)", tag);
      return;
    }
    g_gamertag_refused.clear();
    if (tag == old)
      return;
    s.choices = {Q(tag, tag)};
    s.value = 0;
    s.dirty = true;
    rex::cvar::SetFlagByName(s.key, tag);
    rex::kernel::xam::netplay::ApplyGamertag(tag);
    REXLOG_INFO("game menu: gamertag changed");
    return;
  }
  if (s.key == kServerKey) {  // di-nx (2026-12-30, from lp2-nx; lp3-nx t84): the server address on the keyboard, as the gamertag
    if (step == 0)
      return;
    const std::string old = s.choices.empty() ? std::string() : s.choices[0].raw;
    std::u16string out;
    const auto r = rex::kernel::xam::ShowSwitchKeyboard(
        u"Server", u"Room server address, e.g. https://xenia-netplay-2a0298c0e3f4.herokuapp.com/",
        std::u16string(old.begin(), old.end()), 0, 120, out);
    if (r != rex::kernel::xam::SwitchKeyboardResult::kAccepted)
      return;
    std::string addr;
    for (char16_t c : out)
      if (c > 0x20 && c < 0x7F && c != '"' && c != '\\')
        addr.push_back(char(c));  // no spaces, quotes or backslashes: the toml line stays valid
    if (addr.empty() || addr == old)
      return;
    s.choices = {Q(addr, addr)};
    s.value = 0;
    s.running = -1;
    s.dirty = true;
    REXLOG_INFO("game menu: online server \"{}\" (from the next start)", addr);
    return;
  }
  if (s.key == kResetKey) {
    for (auto& player : controls_)
      if (&player.back() == &s)
        for (Setting& b : player)
          if (b.key != kResetKey && b.value != b.default_choice) {
            b.value = b.default_choice;
            b.dirty = true;
            Apply(b);
          }
    return;
  }
  const int n = int(s.choices.size());
  if (n == 0)
    return;
  s.value = s.value < 0 ? (step > 0 ? 0 : n - 1) : (s.value + step % n + n) % n;
  s.dirty = true;
  if (!s.apply_on_close)
    Apply(s);
}

void GameMenuDialog::Apply(Setting& s) {
  if (s.restart || s.value < 0)
    return;  // read at start: written for the next one
  const Choice& c = s.choices[size_t(s.value)];
  if (s.key == "frame_cap") {
    BlurSetFrameCapLive(c.raw == "Off" ? 0 : c.raw == "Game" ? -2 : std::atoi(c.raw.c_str()));  // pgr3-nx: -2 "Game"
    return;
  }
  if (s.key == "menu_font") {  // the atlas made again before the next frame, with this font
    rex::cvar::SetFlagByName(s.key, c.raw);
    imgui_drawer()->RequestFontRebuild();
    return;
  }
  if (s.key == "input_menu_combo") {  // the driver's own copy (the key's string is read at start only), and the key
    rex::cvar::SetFlagByName(s.key, c.raw);  // (the row reads it back at the next opening: the first test showed the old)
#if REX_PLATFORM_SWITCH
    rex::input::nx::SetGameMenuCombo(c.raw);
#endif
    return;
  }
  if (s.key == "input_rumble_strength")  // di-nx (2026-12-11, lp3-nx 95aef6de): the strength carries the state (0 = off)
    rex::cvar::SetFlagByName("input_rumble", "true");
  if (!rex::cvar::SetFlagByName(s.key, c.raw))
    REXLOG_WARN("game menu: {} = {} not taken", s.key, c.raw);
#if REX_PLATFORM_SWITCH
  if (s.key.rfind("input_p", 0) == 0)
    rex::input::nx::RebuildButtonMaps();
#endif
}

void GameMenuDialog::Save() {
  std::vector<FileEdit> edits;
  auto collect = [&](Setting& s) {
    if (!s.dirty || IsAction(s) || s.value < 0)
      return;
    s.dirty = false;
    FileEdit e;
    e.key = s.key;
    if (!s.always_in_file && s.value == s.default_choice)
      e.remove = true;
    else
      e.toml = s.choices[size_t(s.value)].toml;
    edits.push_back(std::move(e));
    if (s.key == "input_rumble_strength") {
      // di-nx (2026-12-11, from lp3-nx 95aef6de): the strength row owns the state now: drop an old `input_rumble = false`
      // line (Apply made it true in memory), else the file would say off next start.
      FileEdit r;
      r.key = "input_rumble";
      r.remove = true;
      edits.push_back(std::move(r));
    }
  };
  for (Setting& s : settings_)
    collect(s);
  for (Setting& s : profile_)
    collect(s);
  for (auto& player : controls_)
    for (Setting& s : player)
      collect(s);
  if (edits.empty())
    return;
  const bool ok = UpdateConfigFile(config_path_, edits);
  REXLOG_INFO("game menu: {} setting(s) written to {}{}", edits.size(), config_path_.string(), ok ? "" : ": FAILED");
#if REX_PLATFORM_SWITCH
  // The four-core option's file at once (the forwarder's NPDM), so the next start has the cores it says.
  for (const FileEdit& e : edits)
    if (e.key == "four_core_mode")
      REXLOG_INFO("game menu: four-core mode {}: {}", e.toml, RexSwitchApplyFourCoreMode(e.toml == "true" ? 1 : 0));
#endif
}

rex::system::AchievementManager* GameMenuDialog::Achievements() const {
  rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
  return runtime && runtime->kernel_state() ? &runtime->kernel_state()->achievements() : nullptr;
}

bool GameMenuDialog::AnyButtonDown() const {
  for (ImGuiKey k : kGamepadKeys)
    if (ImGui::IsKeyDown(k))
      return true;
  return false;
}

int GameMenuDialog::RowCount() const {
  if (tab_ == kAchievements) {
    rex::system::AchievementManager* manager = Achievements();
    return manager ? int(manager->ListAchievements().size()) : 0;
  }
  return int(RowsOf(tab_).size());
}

// di-nx (2026-12-12, modelo-menu-port LEIA-ME 1.1): a tab's rows, in the order MakeSettings / MakeControls made them.
std::vector<GameMenuDialog::Setting*> GameMenuDialog::RowsOf(int tab) const {
  std::vector<Setting*> rows;
  if (tab == kAchievements || tab < 0 || tab >= kTabCount)
    return rows;
  auto& self = const_cast<GameMenuDialog&>(*this);  // the rows are changed through these (Input, DrawSettingsRows)
  if (IsControlsTab(tab)) {
    for (Setting& s : self.controls_[tab - kP1])
      rows.push_back(&s);
    return rows;
  }
  if (tab == kProfile) {  // di-nx (2026-12-30, from lp2-nx): its rows are profile_, not settings_
    for (Setting& s : self.profile_)
      rows.push_back(&s);
    return rows;
  }
  for (Setting& s : self.settings_)
    if (s.tab == tab)
      rows.push_back(&s);
  return rows;
}

// Hidden: a player tab past kLocalPlayers, and a subject tab with no row in this build.
bool GameMenuDialog::TabHidden(int tab) const {
  if (IsControlsTab(tab))
    return tab >= kP1 + kLocalPlayers;
  if (tab == kSettings || tab == kAchievements || tab == kProfile)
    return false;
  for (const Setting& s : settings_)
    if (s.tab == tab)
      return false;
  return true;
}

void GameMenuDialog::OnDraw(ImGuiIO& io) {
  if (state_ == State::kClosed)
    return;
  rex::ui::NoteGameInputBlockDrawn();  // port 524 (lp3-nx): the input block holds while the menu is drawn
  // Port 436 (2026-11-30; Theft4-NX's U21): proof in the log that the menu is drawn and presented, not only open (its
  // first frame and its 120th), with the overlay's counts.
  if (++draws_since_open_ == 1 || draws_since_open_ == 120) {
#if BANJO_RENUT_RENDERER
    const std::string overlay = renut::gpu::OverlayDiag();
#else
    const std::string overlay = "not Renut's renderer";
#endif
    REXLOG_INFO("game menu: frame {} drawn ({:.0f}x{:.0f}); the overlay so far: {}", draws_since_open_, io.DisplaySize.x,
                io.DisplaySize.y, overlay);
  }
  if (state_ == State::kClosing) {
    // Nothing drawn; the game gets its controllers back once every button is up (the + that closed the menu too).
    if (!AnyButtonDown()) {
      rex::ui::SetGameInputBlocked(false);
      state_ = State::kClosed;
    }
    return;
  }
  if (state_ == State::kOpening && !AnyButtonDown())
    state_ = State::kOpen;  // the six buttons that opened it are up: from now on the presses are the menu's

  ImFont* font = MenuFont(io);
  if (font)
    ImGui::PushFont(font, MenuFontSize(io));
  const float scale = font ? 1.0f : std::max(1.0f, io.DisplaySize.y / 720.0f) * 1.55f;

  // ---- Input (the menu's own: the window takes no ImGui navigation) ----
  const int before_tab = tab_;
  if (state_ == State::kOpen) {
    if (Pressed(ImGuiKey_GamepadStart, ImGuiKey_Escape, ImGuiKey_None, false)) {
      if (font)
        ImGui::PopFont();
      BeginClose();
      return;
    }
    // di-nx (2026-12-11, from lp3-nx 95aef6de): L/R skip the hidden player tabs (kLocalPlayers).
    if (Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, ImGuiKey_None, false)) {
      do tab_ = (tab_ + kTabCount - 1) % kTabCount; while (TabHidden(tab_));
    }
    if (Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, ImGuiKey_None, false)) {
      do tab_ = (tab_ + 1) % kTabCount; while (TabHidden(tab_));
    }
    const int rows = RowCount();
    int& row = row_[tab_];
    if (tab_ != before_tab)
      ach_card_ = server_list_ = false;  // di-nx (2026-12-11, lp3-nx 95aef6de): leaving the tab closes the card
    const bool card = tab_ == kAchievements && ach_card_;  // the card takes Left/Right and B
    if (server_list_) {  // di-nx (2026-12-30, from lp2-nx t93)
      const std::vector<int> order = ServerOrder();
      const int n = int(order.size());
      int at = int(std::find(order.begin(), order.end(), server_sel_) - order.begin()) % n;
      const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
      const ImGuiKey back = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
      const int step = Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow)         ? n - 1
                       : Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow) ? 1
                                                                                                           : 0;
      if (step) {
        server_sel_ = order[size_t((at + step) % n)];
        scroll_to_row_ = true;
      }
      if (Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false)) {
        PickServer(server_sel_);
      } else if (Pressed(back, ImGuiKey_Backspace, ImGuiKey_None, false)) {
        server_list_ = false;
        scroll_to_row_ = true;
      } else if (Pressed(ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadFaceLeft, ImGuiKey_None, false)) {
        rex::kernel::xam::netplay::RelayScan();
      }
    } else if (rows > 0) {
      if (!card && Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp, ImGuiKey_UpArrow)) {
        row = (row + rows - 1) % rows;
        scroll_to_row_ = true;
      }
      if (!card && Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown, ImGuiKey_DownArrow)) {
        row = (row + 1) % rows;
        scroll_to_row_ = true;
      }
      row = std::clamp(row, 0, rows - 1);
      // Confirm by the layout, as ImGui's own (ApplyEntry): the bottom button with the Xbox layout, else A.
      const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
      if (tab_ != kAchievements) {
        Setting& s = *RowsOf(tab_)[size_t(row)];
        // di-nx (2026-12-11, from lp3-nx 66442fcb): an action row (RESTORE DEFAULTS, FACTORY SETTINGS, the controls'
        // reset) answers A only; Left and Right repeat while held (0.3 s on FACTORY SETTINGS was its two presses).
        // di-nx (2026-12-30, from lp2-nx): the GAMERTAG / SERVER rows too (Left/Right held would open the keyboard again as it
        // closes) and INTERNET SYSTEM LINK (A opens its list).
        const bool action = IsAction(s) || IsTextKey(s.key) || s.key == kRelayKey;
        if (!action && Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow))
          Change(s, -1);
        if ((!action && Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow)) ||
            Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
          Change(s, +1);
      } else {
        // di-nx (2026-12-11, from lp3-nx 95aef6de, modelo-menu-port LEIA-ME detail card): A on the selected achievement
        // opens its card; there Left/Right = the previous/next one, B = back to the list (same selection).
        const ImGuiKey back = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
        if (!card) {
          if (Pressed(confirm, ImGuiKey_Enter, ImGuiKey_None, false))
            ach_card_ = true;
        } else if (Pressed(back, ImGuiKey_Backspace, ImGuiKey_None, false)) {
          ach_card_ = false;
          scroll_to_row_ = true;
        } else if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadLStickLeft, ImGuiKey_LeftArrow)) {
          row = (row + rows - 1) % rows;
        } else if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickRight, ImGuiKey_RightArrow)) {
          row = (row + 1) % rows;
        }
      }
    }
  }
  if (tab_ != before_tab)
    scroll_to_row_ = true;

  // ---- The window ----
  // Sized to its contents (the user: "get rid of some white space at the bottom"): the tabs, the list in whole rows, the
  // footer; centred. The same height on every tab.
  SetTheme(REXCVAR_GET(menu_color), ImGui::GetTime());
  const float font_px = font ? MenuFontSize(io) : ImGui::GetFontSize() * scale;
  row_height_ = font_px * 1.75f;
  PickTextFont(io);
  const ImVec2 pad(22.0f, 12.0f);
  const float win_w = std::floor(io.DisplaySize.x * 0.88f);
  const float tabs_h = font_px * 2.4f + 6.0f;  // DrawTabs: the bar, the line under it, a gap
  const float footer = FooterHeight(win_w - 2.0f * pad.x);
  const float room = io.DisplaySize.y * 0.92f - 2.0f * pad.y - tabs_h - footer;
  const float list = std::max(row_height_, std::floor(room / row_height_) * row_height_);
  const float win_h = 2.0f * pad.y + tabs_h + list + footer + 2.0f;
  ImGui::SetNextWindowPos(ImVec2(std::floor((io.DisplaySize.x - win_w) * 0.5f), std::floor((io.DisplaySize.y - win_h) * 0.5f)),
                          ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(win_w, win_h), ImGuiCond_Always);
  ImGui::SetNextWindowFocus();
  ImGui::PushStyleColor(ImGuiCol_WindowBg, BackgroundBlack());  // port 180: menu_background_opacity
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
  ImGui::PushStyleColor(ImGuiCol_Text, kText);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, kPanel);
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, kAccentDim);
  ImGui::PushStyleColor(ImGuiCol_PlotHistogram, kAccent);
  ImGui::PushStyleColor(ImGuiCol_FrameBg, kAccentDark);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar |
                                 ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##blur_game_menu", nullptr, flags)) {
    if (!font)
      ImGui::SetWindowFontScale(scale);
    const float width = ImGui::GetContentRegionAvail().x;
    DrawTabs(width);
    // The Achievements tab has no help: its list takes the footer's help space (the window's height stays).
    const float footer_here = tab_ == kAchievements ? FooterKeysHeight() : footer;
    ImGui::BeginChild("##list", ImVec2(0.0f, list + footer - footer_here), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
    if (!font)
      ImGui::SetWindowFontScale(scale);
    if (tab_ == kAchievements)
      DrawAchievements();
    else if (tab_ == kProfile && server_list_)  // di-nx (2026-12-30, from lp2-nx t93)
      DrawServers();
    else if (IsControlsTab(tab_))
      DrawSettingsRows(RowsOf(tab_), true, tab_ - kP1);
    else
      DrawSettingsRows(RowsOf(tab_), false, 0);
    ImGui::EndChild();
    DrawFooter(footer_here);
  }
  ImGui::End();
  ImGui::PopStyleVar(4);
  ImGui::PopStyleColor(8);
  if (font)
    ImGui::PopFont();
}

void GameMenuDialog::DrawTabs(float width) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float font = ImGui::GetFontSize();
  const float height = font * 1.9f;
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  // L and R at the ends, the tabs between them, as the mockup: names split by bars. The names in the rows' font when
  // they fit between L and R, else in the smaller text's (the console's first test: P3 and P4 ran off the right).
  const float hint_w = font * 1.6f;
  auto hint = [&](float x, const char* t) {
    const ImVec2 a(x, origin.y + height * 0.14f), b(x + hint_w, origin.y + height * 0.86f);
    dl->AddRect(a, b, U32(kAccentDim), 5.0f, 0, 2.0f);
    const ImVec2 ts = ImGui::CalcTextSize(t);
    dl->AddText(ImVec2(a.x + (hint_w - ts.x) * 0.5f, origin.y + (height - ts.y) * 0.5f), U32(kTextDim), t);
  };
  hint(origin.x, "L");
  hint(origin.x + width - hint_w, "R");
  const float room = width - 2.0f * (hint_w + font * 0.6f);
  ImFont* tab_font = ImGui::GetFont();
  float tab_size = font;
  float sep = font * 1.1f, pad = font * 0.45f;
  auto total_of = [&](ImFont* f, float size, float s) {
    float total = 0.0f;
    bool first = true;  // di-nx (2026-12-11, lp3-nx 95aef6de): the hidden player tabs take no room
    for (int i = 0; i < kTabCount; ++i) {
      if (TabHidden(i))
        continue;
      total += f->CalcTextSizeA(size, FLT_MAX, 0.0f, TabName(i).c_str()).x + (first ? 0.0f : s);
      first = false;
    }
    return total;
  };
  if (total_of(tab_font, tab_size, sep) > room) {
    tab_font = g_text_font;
    tab_size = g_text_size;
    sep = tab_size * 1.1f;
    pad = tab_size * 0.45f;
  }
  const float total = total_of(tab_font, tab_size, sep);
  float x = origin.x + hint_w + font * 0.6f + std::max(0.0f, (room - total) * 0.5f);
  bool first_tab = true;
  for (int i = 0; i < kTabCount; ++i) {
    if (TabHidden(i))  // di-nx (2026-12-11, lp3-nx 95aef6de): no drawing and no touch target for a hidden player tab
      continue;
    if (!first_tab) {
      const ImVec2 bar(x + sep * 0.5f, origin.y + height * 0.22f);
      dl->AddLine(bar, ImVec2(bar.x, origin.y + height * 0.78f), U32(kAccentDim), 2.0f);
      x += sep;
    }
    first_tab = false;
    const std::string name = TabName(i);
    const ImVec2 ts = tab_font->CalcTextSizeA(tab_size, FLT_MAX, 0.0f, name.c_str());
    const ImVec2 a(x - pad, origin.y + height * 0.1f), b(x + ts.x + pad, origin.y + height * 0.9f);
    ImGui::SetCursorScreenPos(a);
    ImGui::PushID(i);
    ImGui::InvisibleButton("##tab", ImVec2(b.x - a.x, b.y - a.y));
    if (ImGui::IsItemClicked() && state_ == State::kOpen && tab_ != i) {
      tab_ = i;
      ach_card_ = server_list_ = false;  // di-nx (2026-12-11, lp3-nx 95aef6de)
      scroll_to_row_ = true;
    }
    ImGui::PopID();
    if (i == tab_)
      dl->AddRectFilled(a, b, U32(kAccent), 6.0f);
    dl->AddText(tab_font, tab_size, ImVec2(x, origin.y + (height - ts.y) * 0.5f),
                i == tab_ ? U32(kBlack, 1.0f / kBlack.w) : U32(kText), name.c_str());
    x += ts.x;
  }
  // The thick line under the tabs (with Rainbow, the hues along it, turning).
  if (g_rainbow) {
    constexpr int kParts = 12;
    const float x0 = origin.x - 4.0f, w = width + 8.0f;
    for (int i = 0; i < kParts; ++i) {
      const ImU32 c0 = U32(Hue(g_rainbow_hue + float(i) / kParts)), c1 = U32(Hue(g_rainbow_hue + float(i + 1) / kParts));
      dl->AddRectFilledMultiColor(ImVec2(x0 + w * i / kParts, origin.y + height + 2.0f),
                                  ImVec2(x0 + w * (i + 1) / kParts, origin.y + height + 6.0f), c0, c1, c1, c0);
    }
  } else {
    dl->AddRectFilled(ImVec2(origin.x - 4.0f, origin.y + height + 2.0f),
                      ImVec2(origin.x + width + 4.0f, origin.y + height + 6.0f), U32(kAccent));
  }
  ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + height + 6.0f + font * 0.5f));
  ImGui::Dummy(ImVec2(width, 0.0f));
}

void GameMenuDialog::DrawSettingsRows(const std::vector<Setting*>& rows, bool controls, int player) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  const float value_x = width * 0.52f;
  const float value_w = width - value_x - pad;
  const float arrow_w = font * 1.6f;
  const bool by_position = rex::cvar::GetFlagByName("input_xbox_layout") == "true";
  int& selected = row_[tab_];
  for (size_t i = 0; i < rows.size(); ++i) {
    Setting& s = *rows[i];
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##row", ImVec2(width, row_height_));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      const float mx = ImGui::GetIO().MousePos.x - p.x;
      if (!IsAction(s) && mx >= value_x && mx < value_x + arrow_w)  // di-nx (2026-12-11, lp3-nx 8c0acfd4)
        Change(s, -1);
      else if (mx >= value_x + value_w - arrow_w || (sel && mx >= value_x) || IsAction(s) ||
               IsTextKey(s.key))  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): a touch anywhere on the name box opens the keyboard
        Change(s, +1);
      selected = int(i);
    }
    if (sel && scroll_to_row_) {
      // Whole rows: the chosen one in the middle where the list allows.
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_height_ + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(rows.size()) - visible));
      ImGui::SetScrollY(float(first) * row_height_);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    // The row: a band and a bar for the chosen one, a thin line under the others.
    const ImVec2 a(p.x, p.y + 2.0f), b(p.x + width, p.y + row_height_ - 2.0f);
    if (sel) {
      dl->AddRectFilled(a, b, U32(kAccentDark), 6.0f);
      dl->AddRectFilled(a, ImVec2(a.x + 5.0f, b.y), U32(kAccent), 2.0f);
    } else {
      dl->AddLine(ImVec2(a.x + pad, b.y + 1.0f), ImVec2(b.x - pad, b.y + 1.0f), U32(kAccentDim, 0.35f), 1.0f);
    }
    const float ty = p.y + (row_height_ - font) * 0.5f;
    std::string label = s.label;
    dl->AddText(ImVec2(p.x + pad * 1.6f, ty), U32(sel ? kText : kTextDim), label.c_str());
    if (s.restart) {
      const float lw = ImGui::CalcTextSize(label.c_str()).x;
      dl->AddText(ImVec2(p.x + pad * 1.6f + lw + font * 0.15f, ty), U32(kAccent), "*");
    }
    // The value, between its arrows.
    std::string value;
    if (s.key == kGamertagKey && !sel)
      g_gamertag_refused.clear();  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): moved away
    if (&s == g_restore_confirm && !sel)
      g_restore_confirm = nullptr;  // di-nx (2026-12-11, lp3-nx 8c0acfd4): moved away, the restore is cancelled
    if (&s == g_restore_confirm) {
      value = "PRESS A AGAIN TO CONFIRM";
    } else if (&s == g_restore_done) {
      value = "DONE (SAVED ON CLOSE)";
    } else if (s.key == kGamertagKey && !g_gamertag_refused.empty()) {
      value = "NOT VALID: " + g_gamertag_refused;  // di-nx (2026-12-30, from lp2-nx; lp3-nx t73): the old name stays
    } else if (IsAction(s)) {
      value = s.choices[0].label;
    } else if (s.value < 0) {
      value = s.custom;
    } else if (controls && s.value == 0) {
      // "Default (B)": the Switch button the layout gives this Xbox button.
      const XboxButton& xb = kXboxButtons[i < std::size(kXboxButtons) ? i : 0];
      value = TrS(C_DEFAULT_OF, ButtonName(by_position ? xb.by_position : xb.by_letter).c_str());
    } else {
      value = s.choices[size_t(s.value)].label;
      // di-nx (2026-12-11, from lp3-nx f9734143, like XMOW 0.1.35d): a boost row shows its state.
      if (!controls && s.value > 0 && (s.key == "di_cpu_boost_mhz" || s.key == "di_gpu_boost_mhz")) {
        const bool cpu = s.key == "di_cpu_boost_mhz";
        if (cpu ? di::clock::CpuPaused() : di::clock::GpuPaused())
          value += " (PAUSED: ANOTHER TOOL)";
        else if (cpu ? di::clock::CpuActive() : di::clock::GpuActive())
          value += " (ACTIVE)";
      }
    }
    const bool pending = s.restart && s.value != s.running;
    const bool warn = s.key == "four_core_mode" && s.value != s.default_choice;  // Off: the warning's colour
    const ImVec2 vs = ImGui::CalcTextSize(value.c_str());
    const float vx = p.x + value_x + (value_w - vs.x) * 0.5f;
    dl->AddText(ImVec2(vx, ty), U32(warn ? kWarn : pending ? kPending : (sel ? kAccent : kText)), value.c_str());
    if (sel && !IsAction(s)) {
      const float cy = p.y + row_height_ * 0.5f, h = font * 0.32f;
      const float lx = p.x + value_x + arrow_w * 0.35f, rx = p.x + value_x + value_w - arrow_w * 0.35f;
      dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + h * 1.3f, cy - h), ImVec2(lx + h * 1.3f, cy + h), U32(kAccent));
      dl->AddTriangleFilled(ImVec2(rx, cy), ImVec2(rx - h * 1.3f, cy - h), ImVec2(rx - h * 1.3f, cy + h), U32(kAccent));
    }
    if (pending) {
      const char* tag = Tr(F_NEXT);
      const ImVec2 tsz = TextSize(tag);
      const float tx = std::min(vx + vs.x + font * 0.6f, p.x + width - tsz.x - pad);
      dl->AddText(g_text_font, g_text_size, ImVec2(tx, ty + (font - g_text_size) * 0.7f), U32(kPending, 0.85f), tag);
    }
  }
  (void)player;
}

std::vector<int> GameMenuDialog::ServerOrder() const {
  namespace net = rex::kernel::xam::netplay;
  std::vector<std::pair<int, int>> rank;  // what to sort by, the server
  for (int i = 0; i < net::kRelayServerCount; ++i) {
    const int ping = net::RelayStatusOf(i).ping;
    rank.emplace_back(ping >= 0 ? ping : ping == net::RelayStatus::kNotAsked ? 100000 : 200000, i);
  }
  std::sort(rank.begin(), rank.end());
  std::vector<int> order{-1};
  for (const auto& r : rank)
    order.push_back(r.second);
  return order;
}

void GameMenuDialog::PickServer(int server) {
  for (Setting& s : profile_) {  // the screen stays: it shows CONNECTED
    if (s.key != kRelayKey || s.value == server + 1)
      continue;
    s.value = server + 1;
    s.dirty = true;
    const std::string& address = s.choices[size_t(s.value)].raw;
    rex::cvar::SetFlagByName(s.key, address);
    rex::kernel::xam::netplay::ApplyRelay(address);
    REXLOG_INFO("game menu: internet System Link server \"{}\"", address);
  }
}

// di-nx (2026-12-30, from lp2-nx t93; the user: "the whole list as on the site, with the ping beside it, and the person chooses").
void GameMenuDialog::DrawServers() {
  namespace net = rex::kernel::xam::netplay;
  ImDrawList* head = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float x_country = width * 0.47f, x_ping = width * 0.70f, x_online = width * 0.84f, x_di = width * 0.95f;
  auto centred = [&](ImDrawList* dl, float x, float y, ImU32 color, const std::string& t) {
    dl->AddText(g_text_font, g_text_size, ImVec2(x - TextSize(t.c_str()).x * 0.5f, y + (row_height_ - g_text_size) * 0.5f),
                color, t.c_str());
  };
  const ImVec2 h = ImGui::GetCursorScreenPos();
  const float hy = h.y + (row_height_ - g_text_size) * 0.5f;
  const bool scanning = net::RelayScanning();
  head->AddText(g_text_font, g_text_size, ImVec2(h.x + font, hy), U32(kAccent), scanning ? "SERVER (CHECKING...)" : "SERVER");
  head->AddText(g_text_font, g_text_size, ImVec2(h.x + x_country, hy), U32(kAccent), "COUNTRY");
  centred(head, h.x + x_ping, h.y, U32(kAccent), "PING");
  centred(head, h.x + x_online, h.y, U32(kAccent), "ALL GAMES");
  centred(head, h.x + x_di, h.y, U32(kAccent), "DI");
  ImGui::Dummy(ImVec2(width, row_height_));

  int chosen = -1;
  for (const Setting& s : profile_)
    if (s.key == kRelayKey)
      chosen = s.value - 1;  // -2: an address that is not in the list
  ImGui::BeginChild("##servers", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                    ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const std::vector<int> order = ServerOrder();
  int touched = -2;
  for (size_t i = 0; i < order.size(); ++i) {
    const int server = order[i];
    const bool sel = server == server_sel_;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(server + 1);
    ImGui::InvisibleButton("##server", ImVec2(width, row_height_));
    if (ImGui::IsItemClicked() && state_ == State::kOpen)
      touched = server;
    ImGui::PopID();
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_height_ + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(order.size()) - visible));
      ImGui::SetScrollY(float(first) * row_height_);
      scroll_to_row_ = false;
    }
    if (!ImGui::IsRectVisible(p, ImVec2(p.x + width, p.y + row_height_)))
      continue;
    const ImVec2 a(p.x, p.y + 2.0f), b(p.x + width, p.y + row_height_ - 2.0f);
    if (sel) {
      dl->AddRectFilled(a, b, U32(kAccentDark), 6.0f);
      dl->AddRectFilled(a, ImVec2(a.x + 5.0f, b.y), U32(kAccent), 2.0f);
    }
    const net::RelayStatus st = net::RelayStatusOf(server);
    const bool dead = server >= 0 && st.ping == net::RelayStatus::kNoAnswer;
    const ImU32 color = server == chosen ? U32(kPending) : U32(dead ? kTextDim : kText, dead ? 0.6f : 1.0f);
    const float ty = p.y + (row_height_ - g_text_size) * 0.5f;
    std::string name = server < 0 ? std::string("OFF (LOCAL NETWORK)") : ServerHost(net::kRelayServers[server]);
    if (server == chosen)
      name += server < 0 ? "  < CHOSEN" : net::RelayConnected() ? "  < CONNECTED" : "  < CONNECTING...";
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font, ty), color, name.c_str());
    if (server < 0)
      continue;
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + x_country, ty), color, net::kRelayServers[server].country);
    centred(dl, p.x + x_ping, p.y, st.ping > 200 ? U32(kWarn) : color,
            st.ping >= 0 ? std::to_string(st.ping) + " ms" : dead ? "NO ANSWER" : "...");
    if (st.ping < 0)
      continue;
    centred(dl, p.x + x_online, p.y, color, st.online < 0 ? std::string("-") : std::to_string(st.online));
    centred(dl, p.x + x_di, p.y, st.same_game ? U32(kAccent) : color, std::to_string(st.same_game));
  }
  ImGui::EndChild();
  if (touched != -2) {  // the first touch selects, the second one picks
    if (touched == server_sel_)
      PickServer(touched);
    else
      server_sel_ = touched;
  }
}

void GameMenuDialog::DrawAchievements() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float pad = font * 0.7f;
  rex::system::AchievementManager* manager = Achievements();
  if (!manager) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NOT_LOADED));
    return;
  }
  if (!icons_) {
    rex::ui::ImmediateDrawer* immediate = immediate_drawer_ ? immediate_drawer_() : nullptr;
    rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
    if (immediate && runtime)
      icons_ = std::make_unique<rex::ui::AchievementIconCache>(immediate, runtime);
  }
  const auto list = manager->ListAchievements();
  int unlocked = 0, earned = 0, total = 0;
  for (const auto& a : list) {
    total += int(a.gamerscore);
    if (manager->IsUnlocked(a.id)) {
      ++unlocked;
      earned += int(a.gamerscore);
    }
  }
  if (list.empty()) {
    ImGui::TextColored(kTextDim, "%s", Tr(A_NONE));
    return;
  }
  // di-nx (2026-12-11, from lp3-nx 95aef6de; modelo-menu-port LEIA-ME "Cartao de detalhe", the Dragon Ball B3 card): the
  // selected achievement's detail card in place of the list: the icon large (about 96 px at the 720-line font, scaled with
  // it), the name, the gamerscore, the state, the description (the game's "locked" one while locked) and "ACHIEVEMENT n OF
  // m". A opens it, Left/Right = previous/next, B = the list again (OnDraw); touch: the left / right fifth = previous /
  // next, elsewhere = back.
  if (ach_card_) {
    int& sel_row = row_[tab_];
    sel_row = std::clamp(sel_row, 0, int(list.size()) - 1);
    const auto& a = list[size_t(sel_row)];
    const bool got = manager->IsUnlocked(a.id);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##card", ImVec2(avail.x, std::max(1.0f, avail.y)));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      const float mx = ImGui::GetIO().MousePos.x - p.x;
      if (mx < avail.x * 0.2f)
        sel_row = (sel_row + int(list.size()) - 1) % int(list.size());
      else if (mx > avail.x * 0.8f)
        sel_row = (sel_row + 1) % int(list.size());
      else {
        ach_card_ = false;
        scroll_to_row_ = true;
      }
    }
    const float left = p.x + pad * 2.6f, right = p.x + avail.x - pad * 2.6f;
    float y = p.y + font * 0.3f;
    char head[64];
    std::snprintf(head, sizeof(head), "ACHIEVEMENT %d OF %d", sel_row + 1, int(list.size()));
    dl->AddText(ImVec2(left, y), U32(kAccent), head);
    y += font * 1.7f;
    const float icon = std::clamp(std::floor(font * (96.0f / 22.0f)), font * 2.0f, std::max(font * 2.0f, avail.y * 0.42f));
    const ImVec2 ia(left, y), ib(left + icon, y + icon);
    rex::ui::ImmediateTexture* tex = icons_ ? icons_->GetIcon(a) : nullptr;
    if (tex)
      dl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   got ? IM_COL32_WHITE : IM_COL32(90, 110, 95, 255));
    dl->AddRect(ia, ib, U32(got ? kAccent : kAccentDim), 4.0f, 0, got ? 2.0f : 1.0f);
    const float tx = ib.x + pad * 1.4f;
    const float name_w = right - tx;
    const ImVec2 ns = ImGui::GetFont()->CalcTextSizeA(font, FLT_MAX, name_w, a.label.c_str());
    dl->AddText(ImGui::GetFont(), font, ImVec2(tx, y), U32(got ? kText : kTextDim), a.label.c_str(), nullptr, name_w);
    char score[24];
    std::snprintf(score, sizeof(score), "%uG", a.gamerscore);
    const float line = font * 1.45f;
    dl->AddText(ImVec2(tx, y + ns.y + font * 0.25f), U32(got ? kAccent : kTextDim), score);
    dl->AddText(ImVec2(tx, y + ns.y + font * 0.25f + line), U32(got ? kAccent : kTextDim),
                got ? Tr(A_UNLOCKED) : "LOCKED");
    y += std::max(icon, ns.y + font * 0.25f + 2.0f * line) + font * 0.9f;
    const std::string& desc = got ? a.description : a.unachieved_description;
    dl->AddText(g_text_font, g_text_size, ImVec2(left, y), U32(kText, got ? 1.0f : 0.8f), desc.c_str(), nullptr, right - left);
    // The arrows at the sides: the previous and the next one.
    const float cy = p.y + avail.y * 0.5f, h = font * 0.32f;
    const float lx = p.x + pad * 0.9f, rx = p.x + avail.x - pad * 0.9f;
    dl->AddTriangleFilled(ImVec2(lx, cy), ImVec2(lx + h * 1.3f, cy - h), ImVec2(lx + h * 1.3f, cy + h), U32(kAccent));
    dl->AddTriangleFilled(ImVec2(rx, cy), ImVec2(rx - h * 1.3f, cy - h), ImVec2(rx - h * 1.3f, cy + h), U32(kAccent));
    return;
  }
  // The summary and its bar.
  {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    char line[96];
    std::snprintf(line, sizeof(line), "%s", TrDD(A_UNLOCKED_OF, unlocked, int(list.size())).c_str());
    dl->AddText(ImVec2(p.x + pad, p.y), U32(kText), line);
    std::snprintf(line, sizeof(line), "%dG / %dG", earned, total);
    const float gw = ImGui::CalcTextSize(line).x;
    dl->AddText(ImVec2(p.x + width - pad - gw, p.y), U32(kAccent), line);
    const float by = p.y + font * 1.35f, bh = font * 0.32f;
    dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + width - pad, by + bh), U32(kAccentDark), bh * 0.5f);
    const float frac = float(unlocked) / float(list.size());
    if (frac > 0.0f)
      dl->AddRectFilled(ImVec2(p.x + pad, by), ImVec2(p.x + pad + (width - 2.0f * pad) * frac, by + bh), U32(kAccent),
                        bh * 0.5f);
    ImGui::Dummy(ImVec2(width, font * 2.1f));
  }
  const float row_h = font * 2.9f;
  const float icon = row_h - font * 0.6f;
  int& selected = row_[tab_];
  ImGui::BeginChild("##ach", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar);
  ImDrawList* cl = ImGui::GetWindowDrawList();
  const float cw = ImGui::GetContentRegionAvail().x;
  for (size_t i = 0; i < list.size(); ++i) {
    const auto& a = list[i];
    const bool got = manager->IsUnlocked(a.id);
    const bool sel = int(i) == selected;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(int(i));
    ImGui::InvisibleButton("##a", ImVec2(cw, row_h));
    if (ImGui::IsItemClicked() && state_ == State::kOpen) {
      if (selected == int(i))
        ach_card_ = true;  // di-nx (2026-12-11, lp3-nx 95aef6de): a touch on the selected one opens its card
      selected = int(i);
    }
    if (sel && scroll_to_row_) {
      const int visible = std::max(1, int(ImGui::GetWindowHeight() / row_h + 0.01f));
      const int first = std::clamp(int(i) - visible / 2, 0, std::max(0, int(list.size()) - visible));
      ImGui::SetScrollY(float(first) * row_h);
      scroll_to_row_ = false;
    }
    ImGui::PopID();
    const ImVec2 ra(p.x, p.y + 2.0f), rb(p.x + cw, p.y + row_h - 2.0f);
    if (sel) {
      cl->AddRectFilled(ra, rb, U32(kAccentDark), 6.0f);
      cl->AddRectFilled(ra, ImVec2(ra.x + 5.0f, rb.y), U32(kAccent), 2.0f);
    } else if (got) {
      cl->AddRectFilled(ra, rb, U32(kPanel), 6.0f);
    }
    // The game's own image (its default.xex's), dimmed while locked.
    const ImVec2 ia(p.x + pad * 1.4f, p.y + (row_h - icon) * 0.5f), ib(ia.x + icon, ia.y + icon);
    rex::ui::ImmediateTexture* tex = icons_ ? icons_->GetIcon(a) : nullptr;
    if (tex)
      cl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                   got ? IM_COL32_WHITE : IM_COL32(90, 110, 95, 255));
    else
      cl->AddRect(ia, ib, U32(kAccentDim), 4.0f, 0, 2.0f);
    cl->AddRect(ia, ib, U32(got ? kAccent : kAccentDim), 4.0f, 0, got ? 2.0f : 1.0f);
    const float tx = ib.x + pad;
    const float text_w = p.x + cw - pad - tx;
    char score[16];
    std::snprintf(score, sizeof(score), "%uG", a.gamerscore);
    const float sw = ImGui::CalcTextSize(score).x;
    cl->AddText(ImVec2(p.x + cw - pad - sw, p.y + font * 0.35f), U32(got ? kAccent : kTextDim), score);
    cl->AddText(ImVec2(tx, p.y + font * 0.35f), U32(got ? kText : kTextDim), a.label.c_str());
    const std::string& desc = got ? a.description : a.unachieved_description;
    const char* tag = got ? Tr(A_UNLOCKED) : nullptr;
    const float tw = tag ? TextSize(tag).x + pad : 0.0f;
    cl->AddText(g_text_font, g_text_size, ImVec2(tx, p.y + font * 1.55f), U32(kTextDim, got ? 1.0f : 0.8f), desc.c_str(),
                nullptr, text_w - tw);
    if (tag)
      cl->AddText(g_text_font, g_text_size, ImVec2(p.x + cw - pad - TextSize(tag).x, p.y + font * 1.55f), U32(kAccent), tag);
  }
  ImGui::EndChild();
}

namespace {
// The footer's texts, in the menu's language.
#define kNote Tr(F_NOTE)
#define kKeysList Tr(F_KEYS)
#define kKeysScroll Tr(F_KEYS_SCROLL)
}  // namespace

// The chosen row's help (and whether it is the four-core warning). di-nx (2026-12-12): any settings or controls tab,
// through RowsOf (the rows of every tab but Achievements).
static const std::string* HelpOf(const std::vector<GameMenuDialog::Setting*>& tab_rows, int row, bool* warning) {
  if (warning)
    *warning = false;
  if (row < 0 || row >= int(tab_rows.size()))
    return nullptr;
  if (warning)
    *warning = tab_rows[size_t(row)]->key == "four_core_mode";
  return &tab_rows[size_t(row)]->help;
}

// The footer: the chosen row's help, then the * note (the Settings tab) and the buttons, on one line when they fit
// side by side, else on two. Its height is the same on every tab (the window's too): the tallest help of any row, and
// the note's line whether shown or not. Little padding (the user: "get rid of some white space at the bottom").
float GameMenuDialog::FooterHeight(float width) const {
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  // di-nx (2026-12-11, from lp3-nx 66442fcb): measured once per layout, not per frame. It word-wrapped every row's help
  // on each frame the menu was open, on the UI thread. The key: the width, the sizes, and the helps' count and total
  // length (a language change rebuilds the rows with other texts).
  size_t helps = 0, letters = 1469598103934665603ull;  // `letters`: FNV-1a of every help's text
  for (const std::vector<Setting>* rows : {&settings_, &controls_[0], &profile_})
    for (const Setting& s : *rows)
      if (!s.help.empty()) {
        ++helps;
        for (const char c : s.help)
          letters = (letters ^ uint8_t(c)) * 1099511628211ull;
      }
  static float cached_width = -1.0f, cached_font = 0.0f, cached_text = 0.0f, cached_height = 0.0f;
  static size_t cached_helps = 0, cached_letters = 0;
  if (width == cached_width && font == cached_font && g_text_size == cached_text && helps == cached_helps &&
      letters == cached_letters)
    return cached_height;
  float help_h = line;
  auto taller = [&](const std::vector<Setting>& rows) {
    for (const Setting& s : rows)
      if (!s.help.empty())
        help_h = std::max(help_h, TextSize(s.help.c_str(), width - font * 0.6f).y + g_text_size * 0.3f);
  };
  taller(settings_);
  taller(controls_[0]);
  taller(profile_);  // di-nx (2026-12-30, from lp2-nx)
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  cached_width = width;
  cached_font = font;
  cached_text = g_text_size;
  cached_helps = helps;
  cached_letters = letters;
  cached_height = font * 0.55f + help_h + line * (one_line ? 1.0f : 2.0f);
  return cached_height;
}

float GameMenuDialog::FooterKeysHeight() const {
  return ImGui::GetFontSize() * 0.55f + g_text_size * 1.3f;
}

void GameMenuDialog::DrawFooter(float height) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float width = ImGui::GetContentRegionAvail().x;
  const float font = ImGui::GetFontSize();
  const float line = g_text_size * 1.3f;
  const ImVec2 p = ImGui::GetCursorScreenPos();
  dl->AddLine(ImVec2(p.x - 4.0f, p.y + font * 0.2f), ImVec2(p.x + width + 4.0f, p.y + font * 0.2f), U32(kAccentDim), 2.0f);
  bool warning = false;
  const std::vector<Setting*> tab_rows = RowsOf(tab_);  // none on the Achievements tab
  const std::string* help = HelpOf(tab_rows, row_[tab_], &warning);
  // di-nx (2026-12-30, from lp2-nx t93): the server screen's own help
  static const std::string kServersHelp =
      "PICK THE SAME SERVER AS YOUR FRIENDS; A LOWER PING IS BETTER. ALL GAMES: EVERYONE ON THE SERVER. DI: CONSOLES WITH "
      "THIS PORT (THIS VERSION OR NEWER) CONNECTED THERE NOW, YOURS TOO. TAKEN AT ONCE: CHANGE IT OUTSIDE A ROOM";
  if (server_list_)
    help = &kServersHelp;
  if (help && !help->empty())
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, p.y + font * 0.45f),
                U32(warning ? kWarn : kTextDim), help->c_str(), nullptr, width - font * 0.6f);
  // The * note and the buttons, at the bottom.
  // di-nx (2026-12-11, from lp3-nx 95aef6de): the Achievements tab's hints say A opens the card; in the card Left/Right
  // and B (English only, as the card's own texts).
  const std::string keys_text = server_list_           ? std::string("A: choose   B: back   X/Y: check again   +: close")
                                : tab_ != kAchievements ? std::string(kKeysList)
                                : ach_card_           ? std::string("Left/Right: previous/next   B: back   L/R: tabs   +: close")
                                                      : std::string(kKeysScroll) + "   A: details";
  const char* keys = keys_text.c_str();
  // di-nx (2026-12-11, from lp3-nx f9734143, like XMOW 0.1.35d: only * rows need a restart, the others apply live): the
  // * note only while the selected row is a * one.
  const bool note = !IsControlsTab(tab_) && row_[tab_] >= 0 && row_[tab_] < int(tab_rows.size()) &&
                    tab_rows[size_t(row_[tab_])]->restart;
  const bool one_line = TextSize(kNote).x + TextSize(kKeysList).x + font * 1.5f <= width;
  const float keys_y = p.y + height - line + (line - g_text_size) * 0.5f;
  dl->AddText(g_text_font, g_text_size, ImVec2(p.x + width - TextSize(keys).x - font * 0.3f, keys_y), U32(kTextDim),
              keys);
  if (note)
    dl->AddText(g_text_font, g_text_size, ImVec2(p.x + font * 0.3f, one_line ? keys_y : keys_y - line), U32(kAccent),
                kNote);
  ImGui::Dummy(ImVec2(width, height));
}

}  // namespace blur
