// portsetup - generator "dead-island-paks": the 12 paks di-nx opens in place of game_root/di/Data2.pak / Data3.pak,
// made from the player's Data0.pak + Data1.pak. Port of Dead Island\trabalho\scripts\di_paks_release.py,
// di_mb_pak.py and di_vis_pak.py (19/12/2026); the bytes match CPython's zipfile (see zipmin.h), so the recipe's
// sha256 values hold.
//   Data2{,_mb,_mbhalf}{,_sr,_so}.pak: frame_script.scr text swaps (motion blur x shadows) + the two flickering lamp
//     presets kept lit;
//   Data3{,_medium}.pak: every map's (.exp) m_fMeshCullSize / m_fHSMMeshCullSize divided by 1.5 / 1.25;
//   Data3_original.pak: an unchanged copy of Data/Interface/visbox.def.
// Recipe:
//   [[generate]]
//   kind  = "dead-island-paks"
//   data0 = "di/Data0.pak"      # relative to game_root
//   data1 = "di/Data1.pak"
//   out   = "game_root/di"      # relative to the package
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#include <algorithm>
#include <cstring>
#include <map>

#include "plugin.h"
#include "zipmin.h"

namespace ps {
namespace {

struct Pak {
  Bytes raw;
  std::vector<zipmin::Entrada> ents;
};

Pak AbrirPak(const fs::path& p) {
  Pak k;
  k.raw = pc::LerArq(p);
  std::string e;
  if (!zipmin::Listar(k.raw.data(), k.raw.size(), k.ents, e)) pc::Erro(pc::U8(p) + ": not a valid pak (" + e + ")");
  return k;
}

Bytes LerEntrada(const Pak& k, const zipmin::Entrada& en) {
  Bytes b;
  std::string e;
  if (!zipmin::Ler(k.raw.data(), k.raw.size(), en, b, e)) pc::Erro(en.nome + ": " + e);
  return b;
}

Bytes LerNome(const Pak& k, const std::string& nome) {
  // zipfile.read(name): the last entry with that name
  const zipmin::Entrada* achou = nullptr;
  for (const auto& en : k.ents)
    if (en.nome == nome) achou = &en;
  if (!achou) pc::Erro("the game's Data0.pak has no " + nome + " (different version of the game?)");
  return LerEntrada(k, *achou);
}

std::string Str(const Bytes& b) { return std::string(b.begin(), b.end()); }
Bytes Byt(const std::string& s) { return Bytes(s.begin(), s.end()); }

size_t Contar(const std::string& s, const std::string& x) {
  size_t n = 0;
  for (size_t p = s.find(x); p != std::string::npos; p = s.find(x, p + x.size())) ++n;
  return n;
}

bool EspacoPy(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

// re.subn(a\s*b\s*c..., novo): the pattern is a list of literal pieces with \s* between them.
std::string SubN(const std::string& s, const std::vector<std::string>& partes, const std::string& novo, size_t& n) {
  std::string r;
  n = 0;
  size_t i = 0;
  while (i < s.size()) {
    size_t p = i;
    bool ok = true;
    for (size_t k = 0; k < partes.size() && ok; ++k) {
      if (k)
        while (p < s.size() && EspacoPy(s[p])) ++p;
      if (s.compare(p, partes[k].size(), partes[k]) != 0) ok = false;
      else p += partes[k].size();
    }
    if (ok) { r += novo; i = p; ++n; }
    else r += s[i++];
  }
  return r;
}

const char* kFrame = "Data/Scripts/frame_script.scr";

Bytes PakMb(const Pak& d0, const std::vector<std::string>& modos) {
  auto tem = [&](const char* m) { return std::find(modos.begin(), modos.end(), m) != modos.end(); };
  struct Troca { const char* modo; const char* velho; const char* novo; };
  const std::string blur = "Set(\"f_pp_blur_camera_motion_factor\", min(f_pp_blur_camera_motion_factor, f_blur_camera_motion_max));";
  const std::string blur_on = "Set(\"f_pp_blur_on\", f_pp_blur_on);";
  const std::vector<std::pair<std::string, std::pair<std::string, std::string>>> trocas = {
      {"off", {blur, "Set(\"f_pp_blur_camera_motion_factor\", 0.0);"}},
      {"half", {blur, "Set(\"f_pp_blur_camera_motion_factor\", min(f_pp_blur_camera_motion_factor, f_blur_camera_motion_max) * 0.5); "
                      "Set(\"i_pp_blur_camera_motion_samples\", 8);"}},
      {"ssao", {"Set(\"f_pp_ssao\", f_ssao);", "Set(\"f_pp_ssao\", 0.0);"}},
      {"dof", {blur_on, "Set(\"f_pp_blur_on\", 0.0);"}},
      {"camonly", {blur_on, "Set(\"f_pp_blur_on\", f_pp_blur_camera_motion_factor);"}},
      {"shreduced", {"Set(\"i_engine_shadows_count\", i_shadows_count);", "Set(\"i_engine_shadows_count\", max(i_shadows_count - 1, 1));"}},
      {"shoff", {"int i_pp_shadows_sun_on = max(i_pp_lighting_sun_on, int(f_pp_rain)) * i_shadows_sun_on;", "int i_pp_shadows_sun_on = 0;"}},
  };
  std::vector<std::pair<std::string, Bytes>> arqs;
  std::string fs_ = Str(LerNome(d0, kFrame));
  bool algum = false;
  for (const auto& [m, t] : trocas) {
    if (!tem(m.c_str())) continue;
    algum = true;
    const size_t n = Contar(fs_, t.first);
    if (n != 1) pc::Erro(std::string(kFrame) + ": the '" + m + "' line was found " + std::to_string(n) + " times (expected 1; different version of the game?)");
    const size_t p = fs_.find(t.first);
    fs_.replace(p, t.first.size(), t.second);
  }
  if (algum) arqs.push_back({kFrame, Byt(fs_)});
  if (tem("lamps")) {
    for (const char* q : {"light", "dark"}) {
      const std::string nome = std::string("Data/Scripts/ObjectSequencePresets/lamp_flickering_more_") + q + "_a.osc";
      std::string s = Str(LerNome(d0, nome));
      size_t n1, n2;
      s = SubN(s, {"Enable(0,", "false)"}, "Enable(0, true)", n1);
      s = SubN(s, {"SetSkin(1", ",", "\"default\")"}, "SetSkin(1, \"default_light\")", n2);
      if (n1 == 0 || n1 != n2) pc::Erro(nome + ": " + std::to_string(n1) + " Enable / " + std::to_string(n2) + " SetSkin changed");
      arqs.push_back({nome, Byt(s)});
    }
  }
  zipmin::Escritor z(2011, 9, 6);
  for (const auto& [n, b] : arqs) z.Adicionar(n, b);
  return z.Fechar();
}

Bytes PakVis(const Pak& d0, const Pak& d1, double escala) {
  std::map<std::string, Bytes> mapas;  // sorted by name, as Python's sorted() on str (byte order for ASCII/UTF-8)
  zipmin::Escritor z(2011, 9, 6);
  if (escala == 1.0) {
    z.Adicionar("Data/Interface/visbox.def", LerNome(d0, "Data/Interface/visbox.def"));
    return z.Fechar();
  }
  for (const Pak* k : {&d0, &d1})
    for (const auto& en : k->ents)
      if (pc::Minusc(en.nome).size() >= 4 && pc::Minusc(en.nome).compare(en.nome.size() - 4, 4, ".exp") == 0) mapas[en.nome] = LerEntrada(*k, en);
  size_t alterados = 0;
  for (auto& [nome, b] : mapas) {
    bool mudou = false;
    for (const std::string chave : {"m_fMeshCullSize", "m_fHSMMeshCullSize"}) {
      Bytes pat{0x09, uint8_t(chave.size()), uint8_t(chave.size() >> 8)};
      pat.insert(pat.end(), chave.begin(), chave.end());
      pat.insert(pat.end(), {4, 0, 0, 0});
      std::vector<size_t> em;
      for (auto it = std::search(b.begin(), b.end(), pat.begin(), pat.end()); it != b.end();
           it = std::search(it + pat.size(), b.end(), pat.begin(), pat.end()))
        em.push_back(size_t(it - b.begin()));
      for (size_t p : em) {
        const size_t v = p + pat.size();
        if (v + 4 > b.size()) pc::Erro(nome + ": truncated " + chave);
        float velho;
        std::memcpy(&velho, b.data() + v, 4);
        if (!(0.0f < velho && velho < 1000.0f)) pc::Erro(nome + ": " + chave + " = " + std::to_string(velho) + "?");
        const float novo = float(double(velho) / escala);
        std::memcpy(b.data() + v, &novo, 4);
        mudou = true;
      }
    }
    if (mudou) { z.Adicionar(nome, b); ++alterados; }
  }
  pc::Log("  %zu of %zu maps changed (scale %.2f)", alterados, mapas.size(), escala);
  return z.Fechar();
}

void GerarPaksDI(Contexto& ctx, const valor::Valor& g) {
  const Pak d0 = AbrirPak(ctx.game_root / pc::P8(g.Texto("data0", "di/Data0.pak")));
  const Pak d1 = AbrirPak(ctx.game_root / pc::P8(g.Texto("data1", "di/Data1.pak")));
  const fs::path dest = ctx.saida / pc::P8(g.Texto("out", "game_root/di"));
  fs::create_directories(dest);
  const std::vector<std::pair<std::string, std::vector<std::string>>> mb = {
      {"", {"off", "lamps", "ssao", "dof"}}, {"_mb", {"lamps", "ssao", "camonly"}}, {"_mbhalf", {"half", "lamps", "ssao", "camonly"}}};
  const std::vector<std::pair<std::string, std::vector<std::string>>> sh = {{"", {}}, {"_sr", {"shreduced"}}, {"_so", {"shoff"}}};
  auto gravar = [&](const std::string& nome, const Bytes& b) {
    pc::GravarArq(dest / pc::P8(nome), b.data(), b.size());
    pc::Log("  %s: %zu bytes", nome.c_str(), b.size());
  };
  for (const auto& [m, a] : mb)
    for (const auto& [s, c] : sh) {
      std::vector<std::string> modos = a;
      modos.insert(modos.end(), c.begin(), c.end());
      gravar("Data2" + m + s + ".pak", PakMb(d0, modos));
    }
  for (const auto& [nome, esc] : std::vector<std::pair<std::string, double>>{{"Data3.pak", 1.5}, {"Data3_medium.pak", 1.25}, {"Data3_original.pak", 1.0}})
    gravar(nome, PakVis(d0, d1, esc));
}
PS_REGISTRAR_GERADOR("dead-island-paks", GerarPaksDI);

}  // namespace
}  // namespace ps
