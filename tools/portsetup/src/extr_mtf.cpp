// portsetup - extractor "mtf-arc": the Xbox 360 shader containers of an MT Framework game (Lost Planet 2).
// Port of Lost Planet 2\trabalho\scripts\lp2_extract_shaders.py + lp2-nx tools\renut_shader_dump.py (image part):
//   - *.arc ("\0CRA"): u16 BE entry count at 6, entries at 8 + 80*i: name[64], u32 type, u32 stored size, u32 size<<3|flags,
//     u32 offset (all BE). Shader packages are type 0x02358E1A, LZX (XMemCompress) with a 15/16/17-bit window;
//   - a package ("\0KPS") holds container headers (magic 10 2A 11, at any byte) and, after head[11], a run of 12-byte
//     records (data offset, ?, header pointer); the microcode sits at (len - head[7]) + data offset. A container is
//     header[0:virt] + microcode[0:phys];
//   - default.xex: whole containers in the decrypted image (4-byte aligned headers).
// Name: {vs,ps}_<XXH3_64 of the container, UPPER case>.bin (the Python writes lower case).
//
// Recipe:
//   [extract]
//   extractor     = "mtf-arc"
//   roots         = ["nativeXenon"]   # game_root folders to scan (default: all)
//   scan_xex      = true
//   min_shaders   = 42000
//   reference_dir = ""                # optional: folder of an earlier extraction, only to compare names
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include "disco.h"
#include "lzx_xmem.h"
#include "plugin.h"
#include "xxh.h"

namespace ps {
namespace {

constexpr uint32_t kSpkType = 0x02358E1A;

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// find_shader_headers(data, aligned)
std::vector<size_t> Cabecalhos(const uint8_t* d, size_t n, bool aligned) {
  std::vector<size_t> r;
  for (size_t o = 0; o + 3 <= n; ++o) {
    if (d[o] != 0x10 || d[o + 1] != 0x2A || d[o + 2] != 0x11) continue;
    if ((aligned && o % 4) || o + 0x24 > n) continue;
    const uint32_t virt = Be32(d + o + 4), phys = Be32(d + o + 8);
    if (!(0x24 <= virt && virt < 0x10000 && 0 < phys && phys < 0x100000 && o + virt <= n)) continue;
    const uint32_t ct = Be32(d + o + 0x10), dt = Be32(d + o + 0x14), so = Be32(d + o + 0x18);
    if (ct >= virt || dt >= virt || !(0x24 <= so && so < virt - 8)) continue;
    if (uint64_t(Be32(d + o + so)) + Be32(d + o + so + 4) != phys) continue;
    r.push_back(o);
  }
  return r;
}

struct Global {
  fs::path destino;
  std::mutex mu;
  std::unordered_set<std::string> nomes;
  uint64_t novos_bytes = 0;
};

void Guardar(Global& G, const uint8_t* b, size_t n, bool vs) {
  const std::string nome = std::string(vs ? "vs_" : "ps_") + pc::Hex16(XXH3_64bits(b, n)) + ".bin";
  bool novo;
  {
    std::lock_guard<std::mutex> l(G.mu);
    novo = G.nomes.insert(nome).second;
    if (novo) G.novos_bytes += n;
  }
  if (novo) pc::GravarArq(G.destino / pc::P8(nome), b, n);
}

// extract(d): containers of one decompressed package. Returns the count, or -1 if it is not a usable package.
long Pacote(Global& G, const Bytes& d) {
  const size_t n = d.size();
  if (n < 0x40 || std::memcmp(d.data(), "\0KPS", 4) != 0) return -1;
  const uint32_t h7 = Be32(d.data() + 7 * 4), h11 = Be32(d.data() + 11 * 4);
  const std::vector<size_t> hs = Cabecalhos(d.data(), n, false);
  if (hs.empty()) return -1;
  const int64_t base = int64_t(n) - int64_t(h7);
  if (!(0 < base && base <= int64_t(n))) return -1;
  // records(d, hs, head[11]): the longest run of (a, b, t) with lo <= t < hi, over 16 start phases
  const int64_t lo = int64_t(hs.front()) - 0x1000, hi = int64_t(hs.back()) + 0x400;
  size_t best_s = 0, best_n = 0;
  for (uint64_t s = h11; s < uint64_t(h11) + 64; s += 4) {
    size_t k = 0;
    for (uint64_t o = s; o + 12 <= n; o += 12, ++k) {
      const int64_t t = Be32(d.data() + o + 8);
      if (!(lo <= t && t < hi)) break;
    }
    if (k > best_n) { best_n = k; best_s = size_t(s); }
  }
  long feitos = 0;
  Bytes blob;
  for (size_t i = 0; i < best_n; ++i) {
    const uint8_t* r = d.data() + best_s + 12 * i;
    const uint64_t a = Be32(r), t = Be32(r + 8);
    auto it = std::upper_bound(hs.begin(), hs.end(), size_t(t));
    if (it == hs.begin()) continue;
    const size_t h = *(it - 1);
    const uint32_t v = Be32(d.data() + h + 4), p = Be32(d.data() + h + 8);
    if (t - h >= uint64_t(v) + 0x40 || uint64_t(base) + a + p > n) continue;
    blob.assign(d.begin() + h, d.begin() + h + v);
    blob.insert(blob.end(), d.begin() + size_t(base + a), d.begin() + size_t(base + a + p));
    Guardar(G, blob.data(), blob.size(), d[h + 3] & 1);
    ++feitos;
  }
  return feitos;
}

struct ExtratorMtf : Extrator {
  const char* Nome() const override { return "mtf-arc"; }

  void Executar(Contexto& ctx) override {
    const std::vector<std::string> roots = ctx.rec->Textos("extract.roots");
    std::error_code ec;
    fs::remove_all(ctx.containers, ec);
    fs::create_directories(ctx.containers);

    std::vector<fs::path> pastas;
    if (roots.empty()) pastas.push_back(ctx.game_root);
    else for (const auto& r : roots) pastas.push_back(ctx.game_root / pc::P8(r));
    struct Arq { fs::path caminho; uint64_t tam; };
    std::vector<Arq> arqs;
    for (const auto& pasta : pastas) {
      if (!fs::is_directory(pasta)) pc::Erro("folder to scan not found: " + pc::U8(pasta) + " (was the game copied to game_root?)");
      for (fs::recursive_directory_iterator it(pasta, ec), fim; !ec && it != fim; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".arc") continue;
        arqs.push_back({it->path(), it->file_size(ec)});
      }
    }
    if (arqs.empty()) pc::Erro("no .arc files under game_root (was the game copied there?)");
    std::sort(arqs.begin(), arqs.end(), [](const Arq& a, const Arq& b) { return a.tam > b.tam; });

    Global G;
    G.destino = ctx.containers;
    Bytes imagem;
    if (ctx.rec->Booleano("extract.scan_xex", true)) {
      const fs::path xexp = ctx.game_root / "default.xex";
      std::string info, e;
      if (fs::is_regular_file(xexp)) {
        if (disco::XexImagem(pc::LerArq(xexp), imagem, info, e)) pc::Log("default.xex: %s", info.c_str());
        else { pc::Log("warning: default.xex image not scanned (%s)", e.c_str()); imagem.clear(); }
      }
    }
    size_t no_xex = 0;
    for (size_t h : Cabecalhos(imagem.data(), imagem.size(), true)) {
      const uint32_t v = Be32(imagem.data() + h + 4), p = Be32(imagem.data() + h + 8);
      if (h + uint64_t(v) + p > imagem.size()) continue;
      Guardar(G, imagem.data() + h, v + p, Be32(imagem.data() + h) & 1);
      ++no_xex;
    }
    if (!imagem.empty()) pc::Log("mtf-arc: %zu containers in the default.xex image", no_xex);
    imagem = Bytes();

    // Each thread holds one .arc plus one package (tens of MB): little RAM, so many threads (at least 3).
    const int jobs = std::max(3, std::min(std::max(ctx.jobs, 3), pc::JobsAuto(0.5)));
    pc::Log("mtf-arc: scanning %zu .arc files, %d threads", arqs.size(), jobs);
    std::atomic<size_t> feitos{0}, pacotes{0}, containers{0};
    std::mutex mu_err;
    std::vector<std::string> erros;
    pc::EmParalelo(arqs.size(), jobs, [&](size_t i) {
      std::vector<std::string> meus;
      const std::string onde = pc::U8(fs::relative(arqs[i].caminho, ctx.game_root, ec));
      try {
        const Bytes data = pc::LerArq(arqs[i].caminho);
        if (data.size() >= 8 && std::memcmp(data.data(), "\0CRA", 4) == 0) {
          const size_t n = size_t(data[6]) << 8 | data[7];
          for (size_t k = 0; k < n; ++k) {
            const size_t o = 8 + 80 * k;
            if (o + 80 > data.size()) { meus.push_back(onde + ": entry table past the end"); break; }
            const uint8_t* e = data.data() + o;
            if (Be32(e + 64) != kSpkType) continue;
            const uint32_t cs = Be32(e + 68), real = Be32(e + 72) >> 3, off = Be32(e + 76);
            const std::string nm(reinterpret_cast<const char*>(e), strnlen(reinterpret_cast<const char*>(e), 64));
            const size_t a = std::min<size_t>(off, data.size()), b = std::min<size_t>(size_t(off) + cs, data.size());
            Bytes raw;
            if (b - a == real) raw.assign(data.begin() + a, data.begin() + b);
            else {
              for (int wb : {15, 16, 17}) {
                raw.assign(real, 0);
                const int r = LzxXmem(data.data() + a, b - a, raw.data(), real, wb);
                if (r == 0 || uint32_t(r) == real) break;
                raw.clear();
              }
            }
            if (raw.empty() && real) { meus.push_back(onde + ":" + nm + ": LZX failed"); continue; }
            const long c = Pacote(G, raw);
            if (c < 0) continue;
            ++pacotes;
            containers += size_t(c);
          }
        }
      } catch (const pc::Falha& f) {
        meus.push_back(onde + ": " + f.msg);
      }
      if (!meus.empty()) { std::lock_guard<std::mutex> l(mu_err); erros.insert(erros.end(), meus.begin(), meus.end()); }
      const size_t f = ++feitos;
      if (f % 200 == 0) pc::Log("  %zu/%zu files, %zu shaders so far", f, arqs.size(), G.nomes.size());
    });

    size_t vs = 0;
    for (const auto& n : G.nomes) vs += n.rfind("vs_", 0) == 0;
    pc::Log("mtf-arc: %zu .arc files, %zu shader packages, %zu containers; unique shaders: %zu (%zu vertex, %zu pixel), %.1f MiB",
            arqs.size(), size_t(pacotes), size_t(containers), G.nomes.size(), vs, G.nomes.size() - vs, double(G.novos_bytes) / 1048576.0);
    pc::Log("  decode errors: %zu", erros.size());
    for (size_t i = 0; i < erros.size() && i < 20; ++i) pc::Log("    %s", erros[i].c_str());

    const int64_t minimo = ctx.rec->Inteiro("extract.min_shaders", 0);
    if (minimo && int64_t(G.nomes.size()) < minimo)
      pc::Erro("only " + std::to_string(G.nomes.size()) + " shaders were found, " + std::to_string(minimo) +
               " expected: the game files are incomplete or a different version");

    const std::string ref = ctx.Texto("extract.reference_dir");
    if (!ref.empty() && fs::is_directory(pc::P8(ref))) {
      std::unordered_set<std::string> meus;
      for (const auto& n : G.nomes) meus.insert(pc::Minusc(n));
      size_t total = 0, achados = 0;
      for (const auto& f : fs::directory_iterator(pc::P8(ref)))
        if (f.path().extension() == ".bin") { ++total; achados += meus.count(pc::Minusc(pc::U8(f.path().filename()))); }
      pc::Log("  reference %s: %zu of its %zu shaders are in the result", ref.c_str(), achados, total);
    }
    pc::GravarTexto(ctx.work / "extract-report.txt",
                    "shaders " + std::to_string(G.nomes.size()) + " vs " + std::to_string(vs) + " errors " + std::to_string(erros.size()) + "\n");
  }
};
PS_REGISTRAR_EXTRATOR("mtf-arc", ExtratorMtf);

}  // namespace
}  // namespace ps
