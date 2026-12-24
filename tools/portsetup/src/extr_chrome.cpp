// portsetup - extractor "chrome-rpack": the Xbox 360 shader containers of a Chrome Engine 5 game (Dead Island).
// Port of Dead Island\trabalho\scripts\shaders_da_iso.py + di-nx tools\renut_shader_dump.py (image part):
//   - .rpack ("RP5B"): u32 BE section count at +16, section table at 0x24, 20 bytes each: kind, file offset, unpacked
//     size, packed size (0 = stored), ?. Kind 0x30 = container headers back to back, 0x31 = their microcode (the n-th
//     header's microcode starts at the next 32-byte boundary after the previous one's). Packed sections are one zlib
//     stream each; a section that is not zlib is skipped (the loading-screen packs use another compression);
//   - .pak = ZIP; every entry that starts with RP5B is read as a pack;
//   - default.xex: whole containers in the decrypted image (4-byte aligned headers).
// Name: {vs,ps}_<XXH3_64 of the container, UPPER case>.bin.
//
// Recipe:
//   [extract]
//   extractor   = "chrome-rpack"
//   scan_xex    = true
//   min_shaders = 3900
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_set>

#include <zlib.h>

#include "disco.h"
#include "plugin.h"
#include "xxh.h"
#include "zipmin.h"

namespace ps {
namespace {

uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

// find_shader_headers(data, aligned) of di-nx's renut_shader_dump.py (magics 0x102A0E, 0x102A10, 0x102A11)
std::vector<size_t> Cabecalhos(const uint8_t* d, size_t n, bool aligned) {
  std::vector<size_t> r;
  for (size_t o = 0; o + 3 <= n; ++o) {
    if (d[o] != 0x10 || d[o + 1] != 0x2A || (d[o + 2] != 0x0E && d[o + 2] != 0x10 && d[o + 2] != 0x11)) continue;
    if ((aligned && o % 4) || o + 0x24 > n) continue;
    const uint32_t virt = Be32(d + o + 4), phys = Be32(d + o + 8);
    if (d[o + 2] == 0x0E) {
      const uint32_t defs = Be32(d + o + 12), consts = Be32(d + o + 16), info = Be32(d + o + 20);
      if (0x18 <= virt && virt < 0x10000 && 0 < phys && phys < 0x100000 && uint64_t(o) + virt + phys <= n && defs < virt &&
          consts < virt && 0x18 <= info && info < virt) {
        r.push_back(o);
        continue;
      }
    }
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

// rpack_shaders(d): the containers of one RP5B pack. Returns how many (repeats included).
size_t Rpack(Global& G, const uint8_t* d, size_t n, std::vector<std::string>& notas) {
  if (n < 0x24) return 0;
  const uint32_t cnt = Be32(d + 16);
  std::vector<Bytes> heads, codes;
  for (uint32_t i = 0; i < cnt; ++i) {
    const size_t t = 0x24 + size_t(20) * i;
    if (t + 20 > n) break;
    const uint32_t kind = Be32(d + t) & 0xFF, off = Be32(d + t + 4), unp = Be32(d + t + 8), pk = Be32(d + t + 12);
    if (kind != 0x30 && kind != 0x31) continue;
    Bytes body;
    if (pk) {
      if (uint64_t(off) + pk > n || !zipmin::Inflar(d + off, pk, body, true)) { notas.push_back("section not zlib"); continue; }
    } else {
      const size_t a = std::min<size_t>(off, n), b = std::min<size_t>(size_t(off) + unp, n);
      body.assign(d + a, d + b);
    }
    (kind == 0x30 ? heads : codes).push_back(std::move(body));
  }
  size_t feitos = 0;
  Bytes blob;
  for (size_t k = 0; k < std::min(heads.size(), codes.size()); ++k) {
    const Bytes &H = heads[k], &P = codes[k];
    size_t cur = 0;
    for (size_t h : Cabecalhos(H.data(), H.size(), false)) {
      const uint32_t virt = Be32(H.data() + h + 4), phys = Be32(H.data() + h + 8);
      cur = (cur + 31) & ~size_t(31);
      const size_t c0 = std::min(cur, P.size()), c1 = std::min(cur + phys, P.size());
      cur += phys;
      const size_t hv = std::min<size_t>(h + virt, H.size());
      if ((hv - h) + (c1 - c0) != size_t(virt) + phys) continue;
      blob.assign(H.begin() + h, H.begin() + hv);
      blob.insert(blob.end(), P.begin() + c0, P.begin() + c1);
      Guardar(G, blob.data(), blob.size(), Be32(H.data() + h) & 1);
      ++feitos;
    }
  }
  return feitos;
}

struct ExtratorChrome : Extrator {
  const char* Nome() const override { return "chrome-rpack"; }

  void Executar(Contexto& ctx) override {
    std::error_code ec;
    fs::remove_all(ctx.containers, ec);
    fs::create_directories(ctx.containers);

    struct Arq { fs::path caminho; uint64_t tam; };
    std::vector<Arq> arqs;
    for (fs::recursive_directory_iterator it(ctx.game_root, ec), fim; !ec && it != fim; it.increment(ec)) {
      if (!it->is_regular_file(ec)) continue;
      const std::string ext = pc::Minusc(pc::U8(it->path().extension()));
      if (ext == ".rpack" || ext == ".pak") arqs.push_back({it->path(), it->file_size(ec)});
    }
    if (arqs.empty()) pc::Erro("no .rpack/.pak files under game_root (was the game copied there?)");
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
    if (!imagem.empty()) pc::Log("chrome-rpack: %zu containers in the default.xex image", no_xex);
    imagem = Bytes();

    // The big .pak files (hundreds of MB) are read whole: few threads for those, still at least 3.
    const int jobs = std::max(3, std::min(std::max(ctx.jobs, 3), pc::JobsAuto(1.0)));
    pc::Log("chrome-rpack: scanning %zu .rpack/.pak files, %d threads", arqs.size(), jobs);
    std::atomic<size_t> com{0}, containers{0};
    std::mutex mu_err;
    std::vector<std::string> notas;
    pc::EmParalelo(arqs.size(), jobs, [&](size_t i) {
      std::vector<std::string> meus;
      const std::string onde = pc::U8(fs::relative(arqs[i].caminho, ctx.game_root, ec));
      try {
        const Bytes raw = pc::LerArq(arqs[i].caminho);
        size_t hits = 0;
        if (raw.size() >= 4 && std::memcmp(raw.data(), "RP5B", 4) == 0) {
          hits += Rpack(G, raw.data(), raw.size(), meus);
        } else if (raw.size() >= 4 && std::memcmp(raw.data(), "PK\x03\x04", 4) == 0) {
          std::vector<zipmin::Entrada> ents;
          std::string e;
          if (!zipmin::Listar(raw.data(), raw.size(), ents, e)) meus.push_back("zip: " + e);
          for (const auto& en : ents) {
            Bytes corpo;
            if (!zipmin::Ler(raw.data(), raw.size(), en, corpo, e)) { meus.push_back(en.nome + ": " + e); continue; }
            if (corpo.size() >= 4 && std::memcmp(corpo.data(), "RP5B", 4) == 0) hits += Rpack(G, corpo.data(), corpo.size(), meus);
          }
        }
        if (hits) { ++com; containers += hits; }
      } catch (const pc::Falha& f) {
        meus.push_back(f.msg);
      }
      if (!meus.empty()) {
        std::lock_guard<std::mutex> l(mu_err);
        for (auto& m : meus) notas.push_back(onde + ": " + m);
      }
    });

    size_t vs = 0;
    for (const auto& n : G.nomes) vs += n.rfind("vs_", 0) == 0;
    pc::Log("chrome-rpack: %zu files with shaders, %zu containers; unique shaders: %zu (%zu vertex, %zu pixel), %.1f MiB",
            size_t(com), size_t(containers), G.nomes.size(), vs, G.nomes.size() - vs, double(G.novos_bytes) / 1048576.0);
    pc::Log("  notes: %zu", notas.size());
    for (size_t i = 0; i < notas.size() && i < 20; ++i) pc::Log("    %s", notas[i].c_str());

    const int64_t minimo = ctx.rec->Inteiro("extract.min_shaders", 0);
    if (minimo && int64_t(G.nomes.size()) < minimo)
      pc::Erro("only " + std::to_string(G.nomes.size()) + " shaders were found, " + std::to_string(minimo) +
               " expected: the game files are incomplete or a different version");
    pc::GravarTexto(ctx.work / "extract-report.txt",
                    "shaders " + std::to_string(G.nomes.size()) + " vs " + std::to_string(vs) + " notes " + std::to_string(notas.size()) + "\n");
  }
};
PS_REGISTRAR_EXTRATOR("chrome-rpack", ExtratorChrome);

}  // namespace
}  // namespace ps
