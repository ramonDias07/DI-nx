// portsetup - DKSH variant cache writer (port of the writer of lp3-nx tools\deko3d_variant_cache.py).
// The list (data\lp3_variants.txt) names each cache record by shader and by the constants that differ from the shader's defaults,
// taken from the tested cache. A variant's text is the GLSL after glsl_opt with "#define SPIRV_CROSS_CONSTANT_ID_<id> <value>u"
// lines after its first line; the record key is FNV-1a 64 of that text (checked against the list); the DKSH is what uam makes.
// File: "BDKC", u32 1, the 16-byte compiler tag, records (u64 key, u32 size, DKSH) sorted by key.
// Optional index beside it (<file>.idx, "BDKI" version 1, as deko3d_cache_index.py of lp2-nx): the first start on the console then
// reads the index instead of walking the whole cache.
// The GLSL comes from folders of <stem>.glsl or from a "BDKG" package (deko3d_glsl.bin), so an installed copy is enough.
// Compiled records go to <tmp>/partial.bin as they are made: a run that stops continues from there (same uam and tag only).
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#include "dksh_cache.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <unordered_map>

#include "comum.h"
#include "zstd.h"

namespace ps {
namespace {
using pc::Bytes;
void P32(Bytes& b, uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); }
void P64(Bytes& b, uint64_t v) { for (int k = 0; k < 8; ++k) b.push_back(uint8_t(v >> (8 * k))); }
uint64_t Fnv1a64(const std::string& s) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (unsigned char c : s) { h ^= c; h *= 0x100000001b3ull; }
  return h;
}
uint32_t L32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint64_t L64(const uint8_t* p) { return uint64_t(L32(p)) | uint64_t(L32(p + 4)) << 32; }

// "BDKG" version 1 (deko3d_glsl.bin): the GLSL of one shader at a time, unpacked when asked for.
class GlslPackage {
 public:
  explicit GlslPackage(const fs::path& p) : d_(pc::LerArq(p)) {
    const std::string nome = pc::U8(p);
    if (d_.size() < 32 || std::memcmp(d_.data(), "BDKG", 4) != 0 || L32(&d_[4]) != 1) pc::Erro(nome + " is not a deko3d_glsl.bin file of this game (or it is damaged)");
    const uint64_t n = L32(&d_[8]), dsz = L32(&d_[12]), table = L32(&d_[16]), data = L32(&d_[20]);
    if (32 + dsz > d_.size() || table + 56 * n > d_.size() || data > d_.size()) pc::Erro(nome + " is incomplete: copy the file again");
    dict_.reset(ZSTD_createDDict(&d_[32], size_t(dsz)));
    if (!dict_) pc::Erro(nome + ": bad dictionary");
    for (uint64_t i = 0; i < n; ++i) {
      const uint8_t* e = &d_[size_t(table + 56 * i)];
      const uint64_t at = data + L32(e + 8);
      const uint32_t csize = L32(e + 12), size = L32(e + 16);
      if (at + csize > d_.size() || size > (64u << 20)) pc::Erro(nome + " is incomplete: copy the file again");
      idx_[(L32(e + 20) == 4 ? "ps_" : "vs_") + pc::Hex16(L64(e))] = {size_t(at), csize, size};
    }
  }
  bool Has(const std::string& stem) const { return idx_.count(stem) != 0; }
  bool Get(const std::string& stem, std::string& text) const {
    auto it = idx_.find(stem);
    if (it == idx_.end()) return false;
    text.resize(it->second.size);
    std::unique_ptr<ZSTD_DCtx, size_t (*)(ZSTD_DCtx*)> c(ZSTD_createDCtx(), ZSTD_freeDCtx);
    const size_t got = ZSTD_decompress_usingDDict(c.get(), text.data(), text.size(), &d_[it->second.at], it->second.csize, dict_.get());
    return !ZSTD_isError(got) && got == text.size();
  }

 private:
  struct E { size_t at; uint32_t csize, size; };
  Bytes d_;
  std::unique_ptr<ZSTD_DDict, size_t (*)(ZSTD_DDict*)> dict_{nullptr, ZSTD_freeDDict};
  std::map<std::string, E> idx_;
};

struct Var { uint64_t key; std::string stem, defines; };
std::vector<Var> LerLista(const fs::path& list) {
  std::vector<Var> vars;
  {
    std::istringstream in(pc::LerTexto(list));
    std::string line;
    while (std::getline(in, line)) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (line.empty() || line[0] == '#') continue;
      const size_t a = line.find(' '), b = line.find(' ', a + 1);
      if (a != 16) pc::Erro("the variant list " + pc::U8(list) + " has a broken line");
      Var v;
      v.key = std::stoull(line.substr(0, 16), nullptr, 16);
      v.stem = b == std::string::npos ? line.substr(a + 1) : line.substr(a + 1, b - a - 1);
      std::string rest = b == std::string::npos ? std::string() : line.substr(b + 1);
      size_t p = 0;
      while (p < rest.size()) {
        size_t c = rest.find(',', p);
        if (c == std::string::npos) c = rest.size();
        const std::string item = rest.substr(p, c - p);
        const size_t eq = item.find('=');
        if (eq == std::string::npos) pc::Erro("the variant list has a broken constant");
        v.defines += "#define SPIRV_CROSS_CONSTANT_ID_" + item.substr(0, eq) + " " + item.substr(eq + 1) + "u\n";
        p = c + 1;
      }
      vars.push_back(std::move(v));
    }
  }
  if (vars.empty()) pc::Erro("the variant list " + pc::U8(list) + " is empty");
  return vars;
}
std::string TextoVariante(const std::string& glsl, const std::string& defines) {
  const size_t nl = defines.empty() ? std::string::npos : glsl.find('\n');
  return nl == std::string::npos ? glsl : glsl.substr(0, nl + 1) + defines + glsl.substr(nl + 1);
}

struct Fechar { void operator()(FILE* f) const { if (f) std::fclose(f); } };
using Arq = std::unique_ptr<FILE, Fechar>;
void Escrever(FILE* f, const void* p, size_t n, const fs::path& nome) {
  if (n && std::fwrite(p, 1, n, f) != n) pc::Erro("could not write " + pc::U8(nome) + " (disk full?)");
}
}  // namespace

void BuildDkshCache(const fs::path& list, const std::vector<fs::path>& glsl_dirs, const fs::path& uam, const std::string& tag_txt, const fs::path& outfile, const fs::path& tmp_in, int jobs, bool with_index,
                    const std::string& uam_flags, bool skip_changed) {
  pc::Ambiente amb;
  if (!uam_flags.empty()) amb.definir.push_back({L"UAM_BANJO_FLAGS", std::wstring(uam_flags.begin(), uam_flags.end())});
  if (tag_txt.size() > 15) pc::Erro("recipe error: dksh.tag has more than 15 characters");
  std::vector<Var> vars = LerLista(list);
  std::sort(vars.begin(), vars.end(), [](const Var& a, const Var& b) { return a.key < b.key; });
  vars.erase(std::unique(vars.begin(), vars.end(), [](const Var& a, const Var& b) { return a.key == b.key; }), vars.end());
  // where each shader's GLSL is
  std::map<std::string, fs::path> glsl;
  std::vector<std::unique_ptr<GlslPackage>> pacotes;
  for (const auto& d : glsl_dirs) {
    if (fs::is_regular_file(d)) pacotes.push_back(std::make_unique<GlslPackage>(d));
    else if (fs::is_directory(d)) { for (const auto& f : fs::directory_iterator(d)) glsl[pc::U8(f.path().stem())] = f.path(); }
    else pc::Erro(pc::U8(d) + " not found");
  }
  auto ler_glsl = [&](const std::string& stem, std::string& text) {
    auto g = glsl.find(stem);
    if (g != glsl.end()) { text = pc::LerTexto(g->second); return true; }
    for (const auto& p : pacotes) if (p->Get(stem, text)) return true;
    return false;
  };
  if (!fs::is_regular_file(uam)) pc::Erro("uam not found: " + pc::U8(uam));
  const fs::path tmp = fs::absolute(tmp_in);
  fs::create_directories(tmp);

  // records already compiled by a run that stopped
  struct Rec { int64_t at; uint32_t size; };
  std::unordered_map<uint64_t, Rec> prontos;
  const fs::path parcial = tmp / "partial.bin";
  Bytes marca;  // whose records they are: this uam and this tag
  { const Bytes u = pc::LerArq(uam); P64(marca, Fnv1a64(std::string(u.begin(), u.end()) + tag_txt + (uam_flags.empty() ? "" : "|" + uam_flags))); }
  int64_t fim = int64_t(marca.size());
  if (fs::is_regular_file(parcial)) {
    Arq f(_wfopen(parcial.c_str(), L"rb"));
    const int64_t total = int64_t(fs::file_size(parcial));
    uint8_t h[16];
    if (f && std::fread(h, 1, 8, f.get()) == 8 && std::memcmp(h, marca.data(), 8) == 0) {
      while (fim + 16 <= total && _fseeki64(f.get(), fim, SEEK_SET) == 0 && std::fread(h, 1, 16, f.get()) == 16) {
        const uint32_t size = L32(h + 8);
        if (size < 64 || fim + 12 + int64_t(size) > total || std::memcmp(h + 12, "DKSH", 4) != 0) break;
        prontos[L64(h)] = {fim + 12, size};
        fim += 12 + int64_t(size);
      }
    }
  }
  if (prontos.empty()) { fim = int64_t(marca.size()); pc::GravarArq(parcial, marca.data(), marca.size()); }
  else fs::resize_file(parcial, uint64_t(fim));
  std::vector<size_t> faltam;
  for (size_t i = 0; i < vars.size(); ++i) if (!prontos.count(vars[i].key)) faltam.push_back(i);
  pc::Log("dksh cache: %zu variants, %zu already compiled, %d jobs", vars.size(), vars.size() - faltam.size(), jobs);

  std::vector<std::string> falhas(faltam.size());
  std::vector<char> pulado(faltam.size(), 0);
  std::atomic<size_t> feitos{0};
  const double t0 = pc::Agora();
  {
    Arq ap(_wfopen(parcial.c_str(), L"ab"));
    if (!ap) pc::Erro("could not write " + pc::U8(parcial));
    std::mutex m;
    bool cheio = false;
    double ult = 0;  // hora do ultimo aviso de progresso
    pc::EmParalelo(faltam.size(), std::max(1, jobs), [&](size_t k) {
      const Var& v = vars[faltam[k]];
      std::string text;
      if (!ler_glsl(v.stem, text)) { falhas[k] = v.stem + ": missing or damaged in the shader package"; return; }
      text = TextoVariante(text, v.defines);
      if (Fnv1a64(text) != v.key) {
        if (skip_changed) { pulado[k] = 1; return; }
        falhas[k] = v.stem + ": the variant text does not give its key (a different shader text)"; return; }
      const fs::path src = tmp / pc::P8("v" + std::to_string(k) + ".glsl"), out = tmp / pc::P8("v" + std::to_string(k) + ".dksh");
      pc::GravarTexto(src, text);
      const int r = pc::Rodar(uam, {L"-s", v.stem[0] == 'v' ? L"vert" : L"frag", L"-o", out.wstring(), src.wstring()}, {}, INFINITE, &amb);
      std::error_code ec;
      fs::remove(src, ec);
      if (r != 0 || !fs::is_regular_file(out)) { falhas[k] = v.stem + ": uam exit " + std::to_string(r); return; }
      const Bytes d = pc::LerArq(out);
      fs::remove(out, ec);
      if (d.size() < 64 || std::memcmp(d.data(), "DKSH", 4) != 0) { falhas[k] = v.stem + ": uam made no DKSH"; return; }
      Bytes rec;
      P64(rec, v.key);
      P32(rec, uint32_t(d.size()));
      rec.insert(rec.end(), d.begin(), d.end());
      {
        std::lock_guard<std::mutex> g(m);
        if (cheio || std::fwrite(rec.data(), 1, rec.size(), ap.get()) != rec.size()) { cheio = true; falhas[k] = v.stem + ": could not write partial.bin (disk full?)"; return; }
        prontos[v.key] = {fim + 12, uint32_t(d.size())};
        fim += int64_t(rec.size());
      }
      const size_t n = ++feitos;
      const double t = pc::Agora() - t0;
      bool avisar = false;
      { std::lock_guard<std::mutex> g(m); if (n < faltam.size() && t - ult >= (ult == 0 ? 15 : 60)) { avisar = true; ult = t; } }
      if (avisar) {
        pc::Log("dksh cache: %zu of %zu (%.0f s, about %.0f min left)", n, faltam.size(), t, t / double(n) * double(faltam.size() - n) / 60.0);
      }
    });
    if (std::fflush(ap.get()) != 0) pc::Erro("could not write " + pc::U8(parcial) + " (disk full?)");
  }
  size_t nf = 0;
  for (auto& f : falhas) if (!f.empty() && nf++ < 5) pc::Log("  %s", f.c_str());
  if (nf) pc::Erro(std::to_string(nf) + " cache variants did not compile");
  const size_t np = size_t(std::count(pulado.begin(), pulado.end(), 1));
  if (np) {
    if (np * 100 > vars.size()) pc::Erro(std::to_string(np) + " variants are of other shader texts: this deko3d_glsl.bin is not the one the list was made for");
    pc::Log("dksh cache: %zu variants left out: their shader changed after your deko3d_glsl.bin was made (the game compiles them itself)", np);
    vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const Var& v) { return !prontos.count(v.key); }), vars.end());
  }

  // the cache, sorted by key, and its index
  const fs::path novo = fs::path(outfile.wstring() + L".tmp"), idx_path = fs::path(outfile.wstring() + L".idx");
  Bytes cab, idx;
  const char magic[4] = {'B', 'D', 'K', 'C'};
  Bytes tag(16, 0);
  std::memcpy(tag.data(), tag_txt.data(), tag_txt.size());
  cab.insert(cab.end(), magic, magic + 4);
  P32(cab, 1);
  cab.insert(cab.end(), tag.begin(), tag.end());
  uint64_t pos = cab.size(), first_at = 0, last_at = 0;
  uint32_t first_size = 0, last_size = 0;
  {
    Arq in(_wfopen(parcial.c_str(), L"rb")), o(_wfopen(novo.c_str(), L"wb"));
    if (!in || !o) pc::Erro("could not write " + pc::U8(novo));
    Escrever(o.get(), cab.data(), cab.size(), novo);
    Bytes buf;
    for (const Var& v : vars) {
      const Rec r = prontos.at(v.key);
      buf.resize(12 + size_t(r.size));
      if (_fseeki64(in.get(), r.at - 12, SEEK_SET) != 0 || std::fread(buf.data(), 1, buf.size(), in.get()) != buf.size() || L64(buf.data()) != v.key || L32(&buf[8]) != r.size)
        pc::Erro("could not read back " + pc::U8(parcial));
      Escrever(o.get(), buf.data(), buf.size(), novo);
      last_at = pos + 12;
      last_size = r.size;
      if (!first_at) { first_at = last_at; first_size = last_size; }
      P64(idx, v.key);
      P64(idx, last_at | uint64_t(r.size) << 40);
      pos += buf.size();
    }
    if (std::fflush(o.get()) != 0) pc::Erro("could not write " + pc::U8(novo) + " (disk full?)");
  }
  std::error_code ec;
  fs::remove(idx_path, ec);
  fs::remove(outfile, ec);
  fs::rename(novo, outfile);
  if (with_index) {
    Bytes h = {'B', 'D', 'K', 'I'};
    P32(h, 1);
    h.insert(h.end(), tag.begin(), tag.end());
    for (uint64_t x : {pos, uint64_t(vars.size()), vars.front().key, vars.back().key, first_at, last_at}) P64(h, x);
    P32(h, first_size);
    P32(h, last_size);
    h.insert(h.end(), idx.begin(), idx.end());
    pc::GravarArq(idx_path, h.data(), h.size());
  }
  fs::remove_all(tmp, ec);
  pc::Log("dksh cache: %zu variants, %.1f MB written in %.0f s", vars.size(), double(pos) / 1048576.0, pc::Agora() - t0);
}

void CheckGlslPackage(const fs::path& list, const fs::path& package, int jobs) {
  const std::vector<Var> vars = LerLista(list);
  const GlslPackage pac(package);
  const std::string nome = pc::U8(package);
  std::map<std::string, std::vector<const Var*>> por;
  for (const Var& v : vars) por[v.stem].push_back(&v);
  std::vector<const std::pair<const std::string, std::vector<const Var*>>*> grupos;
  size_t faltam = 0;
  for (const auto& g : por) {
    if (pac.Has(g.first)) grupos.push_back(&g);
    else faltam += g.second.size();
  }
  const std::string outro = nome + " is from another game or another version of the port: this installer cannot use it";
  if (faltam * 100 > vars.size()) pc::Erro(outro);
  std::atomic<size_t> outras{faltam}, ruins{0};
  pc::EmParalelo(grupos.size(), std::max(1, jobs), [&](size_t i) {
    std::string glsl;
    if (!pac.Get(grupos[i]->first, glsl)) { ++ruins; return; }
    for (const Var* v : grupos[i]->second) if (Fnv1a64(TextoVariante(glsl, v->defines)) != v->key) ++outras;
  });
  if (ruins) pc::Erro(nome + " is damaged (" + std::to_string(ruins.load()) + " shaders cannot be read): copy the file again");
  if (outras * 100 > vars.size()) pc::Erro(outro);
}

}  // namespace ps
