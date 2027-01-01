// di-nx (2026-12-30): from lp2-nx v1.2.2 (commit 30b17132), names changed; the comments below are its history.
// lp2-nx (2026-12-24, the user: "quando a pessoa entra, se estiver no wifi, ja atualiza", as alexyt's Budokai-NX does
// in its launcher): the first thing the program does, before the log, the settings, the window and any thread of ours,
// so the NRO can be replaced and the homebrew loader asked for the new one safely (a thread left running while the
// loader unmaps the NRO crashes it: windowed_app_main_switch.cpp).
//
// With the console connected and di_update_check not false in di.toml, it asks GitHub for the repository's latest
// release and looks for the asset "di-nx.nro". It is NEW when it was uploaded after this build was made
// (DI_BUILD_UNIX, set by CMake at each configure: a test build made after the release is never replaced by it) and
// DIFFERENT: another size or, the sizes being equal (they go by 4 KiB), another module id (the NRO header's 0x40).
// The screen always shows (the user, 2026-12-24): it says it is looking, then "internet is off", "no new updates" or no
// answer for two seconds and the game starts; with a new version, its name and what changed (the release's text): A
// updates, B plays the version in use. The download shows its progress (B still leaves it). The file goes to <nro>.new, is checked (size, the
// release's sha256, the NRO magic) and only then the names change: <nro> -> <nro>.previous, .new -> <nro>. Then A
// opens the new version. A failure at any point keeps the NRO in use and the game starts. No personal data is sent.
//
// Recovery: <nro>.pending is written with the new version and removed by the game's first frames (Confirm). A new version
// that was started twice without getting there gives its place back to <nro>.previous at the third start, and its
// release is not installed again (<nro>.refused holds its sha256).
#include "di_update.h"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>

REXCVAR_DEFINE_BOOL(di_update_check, true, "DI/Update",
                    "At the start, with internet, downloads and installs the newest di-nx.nro of the port's GitHub releases");
REXCVAR_DEFINE_STRING(di_update_url, "", "DI/Update",
                      "For tests: the address asked instead of GitHub's latest release (the same JSON); empty: GitHub");

namespace rex::cvar {
std::string ConfigFileError(const std::string& path);  // cvar.cpp
}

namespace di::update {
namespace {
std::string g_notes;    // what happened, one line each, for LogStart
std::string g_pending;  // <nro>.pending while it exists: Confirm removes it
}

void LogStart() {
  size_t at = 0;
  while (at < g_notes.size()) {
    const size_t end = g_notes.find('\n', at);
    REXLOG_INFO("[update] {}", g_notes.substr(at, end - at));
    if (end == std::string::npos) break;
    at = end + 1;
  }
  g_notes.clear();
}

void Confirm() {
  if (g_pending.empty()) return;
  std::remove(g_pending.c_str());
  g_pending.clear();
  REXLOG_INFO("[update] the new version runs: confirmed");
}

}  // namespace di::update

#if REX_PLATFORM_SWITCH

#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <switch.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../sdk/thirdparty/imgui/imstb_truetype.h"
#pragma GCC diagnostic pop

extern "C" void RexSwitchPerfPresentQuiesce(NWindow* nw);  // sdk/src/ui/switch_perf.cpp

#ifndef DI_BUILD_UNIX
#define DI_BUILD_UNIX 0
#endif

extern "C" u32 __nx_applet_exit_mode;
extern "C" NX_NORETURN void __libnx_exit(int rc);

namespace di::update {
namespace {

constexpr const char* kApi = "https://api.github.com/repos/ramonDias07/DI-nx/releases/latest";
constexpr const char* kAsset = "di-nx.nro";
constexpr const char* kAgent = "di-nx-updater";

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

template <typename... Args>
void Note(const char* format, Args... args) {
  char line[512];
  std::snprintf(line, sizeof(line), format, args...);
  if (!g_notes.empty()) g_notes += '\n';
  g_notes += line;
}

// ---- The screen: a plain 1280x720 framebuffer and the console's own font.

class Screen {
 public:
  ~Screen() { Close(); }

  bool Open() {
    if (open_) return true;
    NWindow* window = nwindowGetDefault();
    if (R_FAILED(framebufferCreate(&fb_, window, kWidth, kHeight, PIXEL_FORMAT_RGBA_8888, 2))) return false;
    framebufferMakeLinear(&fb_);
    open_ = true;
    if (R_SUCCEEDED(plInitialize(PlServiceType_User))) {
      PlFontData font{};
      has_font_ = R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) &&
                  stbtt_InitFont(&font_, static_cast<const unsigned char*>(font.address), 0);
    }
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad_);
    padUpdate(&pad_);
    return true;
  }

  void Close() {
    if (!open_) return;
    // t98 (2026-12-29): the present helper (switch_perf.cpp, banjo_async_present) may still be queueing the last picture
    // and dequeueing the next one. Closed under it (no internet: nothing runs between the last picture and here), its
    // dequeue fails, and the game's first picture gets that failure: 2359-0001 at the start (teste111).
    RexSwitchPerfPresentQuiesce(nwindowGetDefault());
    framebufferClose(&fb_);
    plExit();
    NWindow* window = nwindowGetDefault();  // the game sets its own size (1080p docked): none kept from here
    window->width = 0;
    window->height = 0;
    open_ = false;
  }

  uint64_t Pressed() {
    padUpdate(&pad_);
    return padGetButtonsDown(&pad_);
  }

  // The release's text as lines that fit the screen, at most `most` of them.
  std::vector<std::string> Wrap(const std::string& text, size_t most) {
    std::vector<std::string> out;
    size_t at = 0;
    while (at < text.size() && has_font_) {
      size_t end = text.find('\n', at);
      if (end == std::string::npos) end = text.size();
      std::string line, word;
      for (size_t i = at; i <= end; ++i) {
        if (i < end && text[i] != ' ') {
          word += text[i];
          continue;
        }
        if (!line.empty() && Width(line + ' ' + word, kNotes) > kNotesWidth) {
          out.push_back(line);
          line = "   " + word;
        } else {
          line += (line.empty() ? "" : " ") + word;
        }
        word.clear();
      }
      if (!line.empty()) out.push_back(line);
      if (out.size() > most) {
        out.resize(most);
        out.back() += " ...";
        break;
      }
      at = end + 1;
    }
    return out;
  }

  // percent < 0: no bar. notes: what changed, in place of the bar.
  void Draw(const std::string& title, const std::string& detail, int percent, const std::string& keys,
            const std::vector<std::string>* notes = nullptr) {
    if (!open_) return;
    u32 stride;
    auto* pixels = static_cast<uint8_t*>(framebufferBegin(&fb_, &stride));
    if (!pixels) return;
    for (int y = 0; y < kHeight; ++y) Fill(pixels + size_t(y) * stride, kWidth, 0xFF1A1410);
    const bool list = notes && !notes->empty();
    Text(pixels, stride, "DEAD ISLAND - SWITCH PORT", list ? 70 : 200, 26, 0xB0);
    Text(pixels, stride, title, list ? 130 : 290, 40, 0xFF);
    if (list) {
      int y = 236;
      for (const std::string& line : *notes) {
        Text(pixels, stride, line, y, kNotes, 0xE0, (kWidth - kNotesWidth) / 2);
        y += 34;
      }
    }
    if (percent >= 0) {
      const int w = kBar * (percent > 100 ? 100 : percent) / 100, x = (kWidth - kBar) / 2;
      for (int y = 372; y < 388; ++y) {
        Fill(pixels + size_t(y) * stride + x * 4, kBar, 0xFF403830);
        Fill(pixels + size_t(y) * stride + x * 4, w, 0xFFE0A030);
      }
    }
    Text(pixels, stride, detail, list ? 180 : 440, 28, 0xD0);
    Text(pixels, stride, keys, 620, 28, 0xFF);
    Text(pixels, stride, "Ported by Houndbr", 692, 22, 0x90);
    framebufferEnd(&fb_);
  }

 private:
  static constexpr int kWidth = 1280, kHeight = 720, kBar = 800, kNotesWidth = 1060;
  static constexpr float kNotes = 24;

  static void Fill(uint8_t* row, int count, uint32_t color) {
    auto* p = reinterpret_cast<uint32_t*>(row);
    for (int i = 0; i < count; ++i) p[i] = color;
  }

  // The next character of a UTF-8 text (a byte out of place counts as itself).
  static int Next(const std::string& text, size_t* at) {
    const uint8_t c = uint8_t(text[(*at)++]);
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (!more || *at + more > text.size()) return c;
    int code = c & (0x3F >> more);
    for (int i = 0; i < more; ++i) code = code << 6 | (uint8_t(text[(*at)++]) & 0x3F);
    return code;
  }

  float Width(const std::string& text, float size) {
    const float scale = stbtt_ScaleForPixelHeight(&font_, size);
    float width = 0;
    for (size_t i = 0; i < text.size();) {
      int advance, bearing;
      stbtt_GetCodepointHMetrics(&font_, Next(text, &i), &advance, &bearing);
      width += advance * scale;
    }
    return width;
  }

  // One line, its baseline at y; centered, or from `left`.
  void Text(uint8_t* pixels, u32 stride, const std::string& text, int y, float size, int level, int left = -1) {
    if (!has_font_ || text.empty()) return;
    const float scale = stbtt_ScaleForPixelHeight(&font_, size);
    float x = left >= 0 ? float(left) : (kWidth - Width(text, size)) / 2;
    for (size_t i = 0; i < text.size();) {
      const int code = Next(text, &i);
      int advance, bearing, w, h, ox, oy;
      stbtt_GetCodepointHMetrics(&font_, code, &advance, &bearing);
      if (unsigned char* glyph = stbtt_GetCodepointBitmap(&font_, scale, scale, code, &w, &h, &ox, &oy)) {
        for (int gy = 0; gy < h; ++gy) {
          const int py = y + oy + gy;
          if (py < 0 || py >= kHeight) continue;
          for (int gx = 0; gx < w; ++gx) {
            const int px = int(x) + ox + gx, a = glyph[gy * w + gx];
            if (px < 0 || px >= kWidth || !a) continue;
            uint8_t* p = pixels + size_t(py) * stride + size_t(px) * 4;
            for (int k = 0; k < 3; ++k) p[k] = uint8_t(p[k] + (level - p[k]) * a / 255);
          }
        }
        stbtt_FreeBitmap(glyph, nullptr);
      }
      x += advance * scale;
    }
  }

  Framebuffer fb_{};
  stbtt_fontinfo font_{};
  PadState pad_{};
  bool open_ = false;
  bool has_font_ = false;
};

// ---- The release.

struct Release {
  std::string tag, url, sha256, notes;
  uint64_t size = 0;
};

size_t ToString(char* data, size_t size, size_t count, void* user) {
  auto* out = static_cast<std::string*>(user);
  if (out->size() + size * count > (4u << 20)) return 0;  // a release's JSON is a few KiB
  out->append(data, size * count);
  return size * count;
}

void CommonOptions(CURL* curl, const std::string& url, char* errbuf) {
  curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, kAgent);
}

// GET into a string; range: "0-127" or null. The HTTP status, 0 on a transfer error. A few seconds at most: the player
// is waiting for the game.
std::string g_api = kApi;
Screen* g_looking = nullptr;  // drawn while the answer is waited for; B leaves
bool g_left = false;

bool Looking() {
  if (!g_looking) return true;
  g_looking->Draw("Looking for updates...", "", -1, "B: play now");
  if (!appletMainLoop() || (g_looking->Pressed() & HidNpadButton_B)) g_left = true;
  return !g_left;
}

int LookingWhile(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { return Looking() ? 0 : 1; }

long Get(const std::string& url, const char* range, std::string* body) {
  CURL* curl = curl_easy_init();
  if (!curl) return 0;
  char errbuf[CURL_ERROR_SIZE] = {};
  curl_slist* headers = curl_slist_append(nullptr, "Accept: application/vnd.github+json");
  CommonOptions(curl, url, errbuf);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 4000L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 7000L);
  curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, LookingWhile);
  if (range) curl_easy_setopt(curl, CURLOPT_RANGE, range);
  else curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ToString);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, body);
  const CURLcode rc = curl_easy_perform(curl);
  long status = 0;
  if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
  else Note("no answer: curl %d %s", int(rc), errbuf[0] ? errbuf : curl_easy_strerror(rc));
  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  return status;
}

// "2026-12-23T21:10:05Z" -> seconds since 1970 (0: not a date).
int64_t UnixOf(const std::string& iso) {
  int y, mo, d, h, mi, s;
  if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
  y -= mo <= 2;  // days from civil (H. Hinnant)
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = unsigned(y - era * 400);
  const unsigned doy = (153u * unsigned(mo + (mo > 2 ? -3 : 9)) + 2u) / 5u + unsigned(d) - 1u;
  const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  return (era * 146097 + int64_t(doe) - 719468) * 86400 + h * 3600 + mi * 60 + s;
}

// The 32 bytes of a NRO's module id (header 0x40), from its first 0x60 bytes; false: not a NRO.
bool ModuleId(const void* head, size_t size, uint8_t (&id)[32]) {
  const auto* p = static_cast<const uint8_t*>(head);
  if (size < 0x60 || std::memcmp(p + 0x10, "NRO0", 4) != 0) return false;
  std::memcpy(id, p + 0x40, 32);
  return true;
}

bool FileModuleId(const std::string& path, uint8_t (&id)[32]) {
  uint8_t head[0x60];
  FILE* f = std::fopen(path.c_str(), "rb");
  const size_t n = f ? std::fread(head, 1, sizeof(head), f) : 0;
  if (f) std::fclose(f);
  return ModuleId(head, n, id);
}

std::string ReadSmall(const std::string& path) {
  char text[128] = {};
  if (FILE* f = std::fopen(path.c_str(), "rb")) {
    const size_t n = std::fread(text, 1, sizeof(text) - 1, f);
    std::fclose(f);
    return std::string(text, n);
  }
  return {};
}

bool WriteSmall(const std::string& path, const std::string& text) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return false;
  const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  return std::fclose(f) == 0 && ok;
}

// The release's text (GitHub markdown) as plain lines. A heading or line that says "what's new", "changelog" or
// "update" starts the part shown; without one, the text from its start.
std::string Plain(const std::string& body) {
  std::vector<std::string> lines;
  size_t from = 0;
  bool marked = false, comment = false;
  for (size_t at = 0; at < body.size();) {
    size_t end = body.find('\n', at);
    if (end == std::string::npos) end = body.size();
    std::string raw = body.substr(at, end - at), line, low;
    at = end + 1;
    if (raw.find("<!--") != std::string::npos) comment = true;
    if (comment) {
      if (raw.find("-->") != std::string::npos) comment = false;
      continue;
    }
    if (raw.rfind("![", 0) == 0 || raw.rfind("|", 0) == 0) continue;  // pictures and tables
    const bool heading = !raw.empty() && (raw[0] == '#' || raw[0] == '*');
    for (size_t i = 0; i < raw.size(); ++i) {
      const char c = raw[i];
      if (c == '\r' || c == '*' || c == '`' || c == '#' || c == '[') continue;
      if (c == ']' && i + 1 < raw.size() && raw[i + 1] == '(') {
        i = raw.find(')', i);
        if (i == std::string::npos) break;
        continue;
      }
      if (c == ']') continue;
      if (c == '<') {
        i = raw.find('>', i);
        if (i == std::string::npos) break;
        continue;
      }
      line += c;
    }
    const size_t first = line.find_first_not_of(' ');
    if (first == std::string::npos) continue;
    line = line.substr(first);
    for (const char c : line) low += char(std::tolower(uint8_t(c)));
    if (heading && !marked && (low.find("what's new") != std::string::npos || low.find("changelog") != std::string::npos ||
                               low.find("update") != std::string::npos)) {
      marked = true;
      from = lines.size();
    }
    lines.push_back(line);
  }
  std::string out;
  for (size_t i = from; i < lines.size(); ++i) out += lines[i] + '\n';
  return out;
}

enum class Found { kNew, kNothing, kNoAnswer };

Found FindNewer(const std::string& nro, uint64_t own_size, Release* release) {
  std::string body;
  const long status = Get(g_api, nullptr, &body);
  if (status != 200) {
    if (status) Note("the releases page answered HTTP %ld", status);
    return Found::kNoAnswer;
  }
  std::string when;
  const nlohmann::json j = nlohmann::json::parse(body, nullptr, false);
  if (j.is_object() && j.contains("assets") && j["assets"].is_array()) {
    if (j.contains("tag_name") && j["tag_name"].is_string()) release->tag = j["tag_name"].get<std::string>();
    if (j.contains("body") && j["body"].is_string()) release->notes = Plain(j["body"].get<std::string>());
    for (const auto& a : j["assets"]) {
      const auto text = [&a](const char* key) {
        return a.contains(key) && a[key].is_string() ? a[key].get<std::string>() : std::string();
      };
      if (!a.is_object() || text("name") != kAsset) continue;
      release->url = text("browser_download_url");
      when = text("updated_at");
      if (a.contains("size") && a["size"].is_number_unsigned()) release->size = a["size"].get<uint64_t>();
      const std::string digest = text("digest");
      if (digest.rfind("sha256:", 0) == 0) release->sha256 = digest.substr(7);
    }
  }
  if (release->url.empty() || !release->size) {
    Note("release %s: no %s in it", release->tag.c_str(), kAsset);
    return Found::kNothing;
  }
  if (!release->sha256.empty() && ReadSmall(nro + ".refused") == release->sha256) {
    Note("release %s: it did not start here before: not installed again", release->tag.c_str());
    return Found::kNothing;
  }
  const bool newer = UnixOf(when) > int64_t(DI_BUILD_UNIX) + 600;
  bool different = own_size != release->size;
  if (newer && !different) {  // the same size: the module ids decide
    std::string head;
    uint8_t theirs[32], ours[32];
    const long s = Get(release->url, "0-127", &head);
    different = (s == 206 || s == 200) && ModuleId(head.data(), head.size(), theirs) && FileModuleId(nro, ours) &&
                std::memcmp(theirs, ours, 32) != 0;
  }
  Note("release %s (%s): %llu bytes; this NRO %llu bytes, built %lld: %s", release->tag.c_str(), when.c_str(),
       (unsigned long long)release->size, (unsigned long long)own_size, (long long)DI_BUILD_UNIX,
       newer && different ? "NEW VERSION" : newer ? "the same file" : "not newer than this build");
  return newer && different ? Found::kNew : Found::kNothing;
}

struct Transfer {
  Screen* screen;
  const Release* release;
  FILE* file = nullptr;
  uint64_t written = 0;
  int64_t drawn_ms = 0;
  bool skipped = false;
};

size_t ToFile(char* data, size_t size, size_t count, void* user) {
  auto* t = static_cast<Transfer*>(user);
  const size_t n = size * count;
  if (t->written + n > t->release->size || std::fwrite(data, 1, n, t->file) != n) return 0;
  t->written += n;
  return n;
}

// Called by curl while it transfers and while it waits: the screen and the B button, ten times a second.
int Progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  auto* t = static_cast<Transfer*>(user);
  const int64_t now = NowMs();
  if (now - t->drawn_ms < 100) return 0;
  t->drawn_ms = now;
  if (!appletMainLoop() || (t->screen->Pressed() & HidNpadButton_B)) {
    t->skipped = true;
    return 1;
  }
  char detail[64];
  std::snprintf(detail, sizeof(detail), "%.1f of %.1f MB", t->written / 1048576.0, t->release->size / 1048576.0);
  t->screen->Draw("Downloading the new version " + t->release->tag, detail, int(t->written * 100 / t->release->size),
                  "B: play now without updating");
  return 0;
}

// Empty: installed. Otherwise why not (the NRO in use stays); "skipped": the player's B.
std::string Install(const std::string& nro, const Release& release, Screen* screen) {
  const std::string fresh = nro + ".new", old = nro + ".previous";
  struct statvfs vfs {};
  if (statvfs(nro.substr(0, nro.rfind('/') + 1).c_str(), &vfs) == 0 &&
      uint64_t(vfs.f_bavail) * vfs.f_frsize < release.size + (32u << 20))
    return "Not enough space on the card";
  Transfer t{screen, &release};
  t.file = std::fopen(fresh.c_str(), "wb");
  if (!t.file) return "Cannot write to the card";
  std::vector<char> buffer(1u << 20);
  std::setvbuf(t.file, buffer.data(), _IOFBF, buffer.size());
  char errbuf[CURL_ERROR_SIZE] = {};
  long status = 0;
  CURLcode rc = CURLE_FAILED_INIT;
  if (CURL* curl = curl_easy_init()) {
    CommonOptions(curl, release.url, errbuf);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1000L);  // under 1 KB/s for 20 s: gives up
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 131072L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ToFile);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &t);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Progress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &t);
    rc = curl_easy_perform(curl);
    if (rc == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
  }
  const bool closed = std::fclose(t.file) == 0;
  uint8_t hash[SHA256_HASH_SIZE], id[32];
  Sha256Context sha;
  sha256ContextCreate(&sha);
  if (rc == CURLE_OK && closed) {  // the file as the card gives it back, not as it came
    screen->Draw("Checking the new version " + release.tag, "", 100, "");
    if (FILE* f = std::fopen(fresh.c_str(), "rb")) {
      while (const size_t n = std::fread(buffer.data(), 1, buffer.size(), f)) sha256ContextUpdate(&sha, buffer.data(), n);
      std::fclose(f);
    }
  }
  sha256ContextGetHash(&sha, hash);
  char hex[SHA256_HASH_SIZE * 2 + 1];
  for (int i = 0; i < SHA256_HASH_SIZE; ++i) std::snprintf(hex + i * 2, 3, "%02x", hash[i]);
  Note("download: curl %d %s, HTTP %ld, %llu of %llu bytes, sha256 %s", int(rc), errbuf, status,
       (unsigned long long)t.written, (unsigned long long)release.size, hex);
  std::string why;
  if (t.skipped) why = "skipped";
  else if (rc != CURLE_OK || status != 200 || !closed || t.written != release.size) why = "The download did not finish";
  else if (!release.sha256.empty() && release.sha256 != hex) why = "The file does not match the release";
  else if (!FileModuleId(fresh, id)) why = "The file is not a program";
  if (!why.empty()) {
    std::remove(fresh.c_str());
    return why;
  }
  screen->Draw("Installing the new version " + release.tag, "Do not turn off the console", 100, "");
  std::remove(old.c_str());
  if (std::rename(nro.c_str(), old.c_str()) != 0) {
    Note("cannot rename the NRO in use: errno %d", errno);
    std::remove(fresh.c_str());
    return "Cannot replace the file";
  }
  if (std::rename(fresh.c_str(), nro.c_str()) != 0) {
    Note("cannot put the new NRO in place: errno %d; the old one goes back", errno);
    std::rename(old.c_str(), nro.c_str());
    std::remove(fresh.c_str());
    return "Cannot replace the file";
  }
  WriteSmall(nro + ".pending", std::string("0 ") + hex);
  return {};
}

// Opening the new version. Not through the loader (envSetNextLoad): it unmaps this NRO in the same process, and that
// cannot work here: exit() is a crash for our hook (teste96), and hbloader's unmap of our code fails (teste98, 2347-0024)
// since switch_code_blocks.c maps it again on 2 MB blocks and the profiler and present threads already run. The system
// starts the whole application again instead: a new process, the forwarder opens the NRO as at any start. Under a game
// (hbmenu held with R: the program id is that game's, 01...) that would open the game: the player opens the port again.
bool CanRestart() {
  u64 program = 0;
  svcGetInfo(&program, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
  const AppletType type = appletGetAppletType();
  return (type == AppletType_Application || type == AppletType_SystemApplication) && (program >> 56) != 0x01;
}

[[noreturn]] void Leave(bool restart) {
  if (restart) appletRestartProgram(nullptr, 0);  // does not return when the system accepts it
  __nx_applet_exit_mode = 1;                      // else the program closes, as at any exit of the port
  __libnx_exit(0);
}

// At every start, before the check. True: the version before is back and the program has to be opened again.
bool Recover(const std::string& nro, Screen* screen) {
  const std::string pending = nro + ".pending", old = nro + ".previous";
  const std::string text = ReadSmall(pending);
  if (text.empty()) return false;
  uint8_t id[32];
  const int starts = text[0] - '0';
  if (starts < 2 || !FileModuleId(old, id)) {  // counted; the game's first frames remove it
    std::string next = text;
    if (starts < 2) next[0] = char(text[0] + 1);
    WriteSmall(pending, next);
    g_pending = pending;
    Note("the new version's start %d", starts + 1);
    return false;
  }
  if (text.size() > 2) WriteSmall(nro + ".refused", text.substr(2));
  const std::string bad = nro + ".new";
  std::remove(bad.c_str());
  if (std::rename(nro.c_str(), bad.c_str()) != 0) return false;
  if (std::rename(old.c_str(), nro.c_str()) != 0) {
    std::rename(bad.c_str(), nro.c_str());
    return false;
  }
  std::remove(bad.c_str());
  std::remove(pending.c_str());
  const bool reopens = CanRestart();
  if (screen->Open()) {
    while (appletMainLoop() && !(screen->Pressed() & HidNpadButton_A))
      screen->Draw("The new version did not start: the previous one is back", reopens ? "" : "Open the game again", -1,
                   reopens ? "A: play" : "A: close");
  }
  return true;
}

// di_update_check = false in di.toml beside the NRO (the settings are not read yet); di_update_url too.
bool TurnedOff(const std::string& folder) {
  FILE* f = std::fopen((folder + "di.toml").c_str(), "r");
  if (!f) return false;
  char line[512];
  bool off = false;
  while (std::fgets(line, sizeof(line), f)) {
    char value[16] = {}, url[256] = {};
    if (std::sscanf(line, " di_update_url = \"%255[^\"]\"", url) == 1) g_api = url;
    if (std::sscanf(line, " di_update_check = %15[a-z]", value) == 1) off = std::strcmp(value, "false") == 0;
  }
  std::fclose(f);
  return off;
}

// teste95 (2026-12-24): "not connected" at every start, the network down for the whole game, and no word of why. Now the
// console is asked for a connection (a submitted nifm request, as the system's own programs do; kept until the program
// ends), and up to 5 s are given to one that is coming up. Wi-Fi off or plane mode: no wait.
bool Connected() {
  if (const Result rc = nifmInitialize(NifmServiceType_User); R_FAILED(rc)) {
    Note("nifm does not open: 0x%x", rc);
    return false;
  }
  bool wireless = false, ethernet = false;
  nifmIsWirelessCommunicationEnabled(&wireless);
  nifmIsEthernetCommunicationEnabled(&ethernet);
  static NifmRequest request;
  Result asked = nifmCreateRequest(&request, true);
  if (R_SUCCEEDED(asked)) asked = nifmRequestSubmit(&request);
  NifmInternetConnectionType type{};
  u32 strength = 0;
  NifmInternetConnectionStatus status{};
  Result rc = 0;
  bool ok = false;
  const int64_t start = NowMs();
  for (;;) {
    rc = nifmGetInternetConnectionStatus(&type, &strength, &status);
    ok = R_SUCCEEDED(rc) && status == NifmInternetConnectionStatus_Connected;
    const int64_t waited = NowMs() - start;
    if (ok || waited > 5000 || (!wireless && R_FAILED(rc) && waited > 500) || !Looking()) break;
    svcSleepThread(50000000);
  }
  Note("network: %s after %lld ms (status 0x%x/%d, type %d, wifi switch %d, cable %d, request 0x%x)",
       ok ? "connected" : "NOT connected", (long long)(NowMs() - start), rc, int(status), int(type), int(wireless),
       int(ethernet), asked);
  return ok;  // nifm stays open with the request: closing it would let the connection go
}

// Two seconds of a message (A or B: at once), then the game.
void Say(Screen* screen, const std::string& title, const std::string& detail) {
  const int64_t until = NowMs() + 2000;
  while (appletMainLoop() && NowMs() < until && !(screen->Pressed() & (HidNpadButton_A | HidNpadButton_B)))
    screen->Draw(title, detail, -1, "A: play");
}

// True: the new NRO is in place and the loader opens it when this program returns to it.
bool Step(const std::string& nro, Screen* screen) {
  struct stat st {};
  if (stat(nro.c_str(), &st) != 0) return false;
  Release release;
  g_looking = screen;
  const Found found = FindNewer(nro, uint64_t(st.st_size), &release);
  g_looking = nullptr;
  if (g_left) {
    Note("the player did not wait for the check");
    return false;
  }
  if (found != Found::kNew) {
    if (found == Found::kNothing) Say(screen, "No new updates", "You have the newest version");
    else Say(screen, "No new updates found", "The updates page did not answer");
    return false;
  }
  if (!screen->Open()) {
    Note("no screen: the update waits for the next start");
    return false;
  }
  char detail[64];
  std::snprintf(detail, sizeof(detail), "Download: %.0f MB", release.size / 1048576.0);
  const std::vector<std::string> notes = screen->Wrap(release.notes, 10);
  for (;;) {
    if (!appletMainLoop()) return false;
    const uint64_t keys = screen->Pressed();
    if (keys & HidNpadButton_A) break;
    if (keys & HidNpadButton_B) {
      Note("the player chose to play without updating");
      return false;
    }
    screen->Draw("There is a new version: " + release.tag, detail, -1, "A: update     B: play without updating", &notes);
  }
  appletSetMediaPlaybackState(true);  // no sleep by itself during the download
  const std::string why = Install(nro, release, screen);
  appletSetMediaPlaybackState(false);
  if (!why.empty()) {
    Note("not updated: %s", why.c_str());
    if (why == "skipped") return false;
    const int64_t until = NowMs() + 4000;
    while (appletMainLoop() && NowMs() < until && !(screen->Pressed() & HidNpadButton_A))
      screen->Draw("The update was not installed", why + ". The installed version stays.", -1, "A: play");
    return false;
  }
  const bool reopens = CanRestart();
  while (appletMainLoop() && !(screen->Pressed() & HidNpadButton_A))
    screen->Draw("Updated to the new version " + release.tag, reopens ? "" : "Open the game again to use it", -1,
                 reopens ? "A: play" : "A: close");
  return true;
}

}  // namespace
}  // namespace di::update

// windowed_app_main_switch.cpp calls it first thing in main. True: leave now (the loader opens the new version).
extern "C" bool RexAppUpdateAtStart(int argc, char** argv) {
  using namespace di::update;
  if (argc < 1 || !argv || !argv[0]) return false;
  const std::string nro = argv[0];
  const size_t slash = nro.rfind('/');
  if (slash == std::string::npos || nro.size() < 4 || nro.compare(nro.size() - 4, 4, ".nro") != 0) {
    Note("not started from a .nro file: no update");
    return false;
  }
  {
    Screen screen;
    if (Recover(nro, &screen)) {
      screen.Close();
      Leave(CanRestart());
    }
  }
  // t96 (2026-12-28): a key written twice made the whole di.toml ignored, and the player saw only the defaults.
  if (const std::string error = rex::cvar::ConfigFileError(nro.substr(0, slash + 1) + "di.toml"); !error.empty()) {
    Note("di.toml not valid: %s", error.c_str());
    Screen screen;
    if (screen.Open()) {
      const std::vector<std::string> lines = screen.Wrap(
          error + "\n \nEach setting may be in the file only once. Close the game, fix that line and open it again.", 10);
      while (appletMainLoop() && !(screen.Pressed() & HidNpadButton_A))
        screen.Draw("There is an error in di.toml", "None of your settings are in use", -1, "A: play with the default settings",
                    &lines);
      screen.Close();
    }
  }
  if (TurnedOff(nro.substr(0, slash + 1))) return false;
  std::remove((nro + ".new").c_str());  // a download cut by a closed game
  const int64_t start = NowMs();
  Screen screen;
  screen.Open();
  g_looking = &screen;
  const bool connected = Connected();
  g_looking = nullptr;
  if (g_left) {
    Note("the player did not wait for the connection");
    return false;
  }
  if (!connected) {
    Note("no internet connection: no check");
    Say(&screen, "No new updates found", "The internet connection is off");
    return false;
  }
  SocketInitConfig config = *socketGetDefaultInitConfig();
  config.tcp_rx_buf_size = 0x40000;
  config.tcp_rx_buf_max_size = 0x80000;
  if (R_FAILED(socketInitialize(&config))) return false;
  bool leave = false;
  if (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
    leave = Step(nro, &screen);
    curl_global_cleanup();
  }
  screen.Close();
  socketExit();  // the game opens its own
  if (leave) Leave(CanRestart());
  Note("the check took %lld ms", (long long)(NowMs() - start));
  return false;
}

#endif
