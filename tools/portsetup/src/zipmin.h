// portsetup - minimal ZIP reader/writer on zlib.
// The writer makes the same bytes as CPython 3.13's zipfile (seekable file, ZipInfo with a fixed date_time, writestr,
// ZIP_DEFLATED, compress_level None -> Z_DEFAULT_COMPRESSION, raw deflate wbits -15, memLevel 8): local header with
// version 20, flags 0 (ASCII names, like zipfile), CRC and sizes filled in; central directory with create_system 0 (Windows), create/extract
// version 20, external_attr 0o600 << 16; no zip64, no comment.
// Copyright (C) 2026 portsetup contributors. GPL-3.0-or-later (see LICENSE).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <zlib.h>

namespace zipmin {

using Bytes = std::vector<uint8_t>;

// zlib stream (zlib_header = true, as Python's zlib.decompress) or raw deflate (false, as in a ZIP entry).
inline bool Inflar(const uint8_t* d, size_t n, Bytes& out, bool zlib_header, size_t dica = 0) {
  z_stream s{};
  if (inflateInit2(&s, zlib_header ? 15 : -15) != Z_OK) return false;
  out.clear();
  out.resize(dica ? dica : std::max<size_t>(n * 4, 4096));
  s.next_in = const_cast<uint8_t*>(d);
  s.avail_in = uInt(n);
  int r;
  do {
    if (s.total_out == out.size()) out.resize(out.size() * 2);
    s.next_out = out.data() + s.total_out;
    s.avail_out = uInt(out.size() - s.total_out);
    r = inflate(&s, Z_NO_FLUSH);
  } while (r == Z_OK);
  out.resize(s.total_out);
  inflateEnd(&s);
  return r == Z_STREAM_END;
}

inline Bytes Deflar(const uint8_t* d, size_t n, int nivel = Z_DEFAULT_COMPRESSION) {
  z_stream s{};
  deflateInit2(&s, nivel, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
  Bytes out(deflateBound(&s, uLong(n)) + 64);
  s.next_in = const_cast<uint8_t*>(d);
  s.avail_in = uInt(n);
  s.next_out = out.data();
  s.avail_out = uInt(out.size());
  deflate(&s, Z_FINISH);
  out.resize(s.total_out);
  deflateEnd(&s);
  return out;
}

inline uint16_t L16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t L32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

struct Entrada {
  std::string nome;
  uint16_t metodo = 0;
  uint32_t crc = 0, csize = 0, usize = 0, local = 0;
};

// Central directory, in file order (as Python's namelist()).
inline bool Listar(const uint8_t* d, size_t n, std::vector<Entrada>& out, std::string& err) {
  out.clear();
  if (n < 22) { err = "too small"; return false; }
  size_t e = n - 22;
  const size_t lim = n > 22 + 65535 ? n - 22 - 65535 : 0;
  while (true) {
    if (L32(d + e) == 0x06054b50) break;
    if (e == lim) { err = "no end of central directory"; return false; }
    --e;
  }
  const uint32_t cnt = L16(d + e + 10), tam = L32(d + e + 12), off = L32(d + e + 16);
  if (uint64_t(off) + tam > n) { err = "bad central directory"; return false; }
  size_t p = off;
  for (uint32_t i = 0; i < cnt; ++i) {
    if (p + 46 > n || L32(d + p) != 0x02014b50) { err = "bad central directory entry"; return false; }
    Entrada en;
    en.metodo = L16(d + p + 10);
    en.crc = L32(d + p + 16);
    en.csize = L32(d + p + 20);
    en.usize = L32(d + p + 24);
    const uint16_t nl = L16(d + p + 28), xl = L16(d + p + 30), cl = L16(d + p + 32);
    en.local = L32(d + p + 42);
    if (p + 46 + nl > n) { err = "bad name"; return false; }
    en.nome.assign(reinterpret_cast<const char*>(d + p + 46), nl);
    out.push_back(std::move(en));
    p += 46 + size_t(nl) + xl + cl;
  }
  return true;
}

inline bool Ler(const uint8_t* d, size_t n, const Entrada& en, Bytes& out, std::string& err) {
  const size_t p = en.local;
  if (p + 30 > n || L32(d + p) != 0x04034b50) { err = "bad local header"; return false; }
  const size_t ini = p + 30 + L16(d + p + 26) + L16(d + p + 28);
  if (ini + en.csize > n) { err = "truncated entry"; return false; }
  if (en.metodo == 0) {
    out.assign(d + ini, d + ini + en.csize);
  } else if (en.metodo == 8) {
    if (!Inflar(d + ini, en.csize, out, false, en.usize ? en.usize : 0)) { err = "bad deflate data"; return false; }
  } else {
    err = "compression method " + std::to_string(en.metodo);
    return false;
  }
  if (out.size() != en.usize || crc32(0, out.data(), uInt(out.size())) != en.crc) { err = "CRC/size mismatch"; return false; }
  return true;
}

class Escritor {
 public:
  // date_time as (year, month, day, hour, minute, second)
  Escritor(int a, int m, int di, int h = 0, int mi = 0, int s = 0)
      : data_(uint16_t((a - 1980) << 9 | m << 5 | di)), hora_(uint16_t(h << 11 | mi << 5 | s / 2)) {}

  void Adicionar(const std::string& nome, const Bytes& dados, int nivel = Z_DEFAULT_COMPRESSION) {
    const Bytes c = Deflar(dados.data(), dados.size(), nivel);
    Cab k;
    k.nome = nome;
    k.crc = crc32(0, dados.data(), uInt(dados.size()));
    k.csize = uint32_t(c.size());
    k.usize = uint32_t(dados.size());
    k.off = uint32_t(buf_.size());
    P32(0x04034b50); P8(20); P8(0); P16(0); P16(8); P16(hora_); P16(data_);
    P32(k.crc); P32(k.csize); P32(k.usize); P16(uint16_t(nome.size())); P16(0);
    buf_.insert(buf_.end(), nome.begin(), nome.end());
    buf_.insert(buf_.end(), c.begin(), c.end());
    cabs_.push_back(std::move(k));
  }

  Bytes Fechar() {
    const uint32_t ini = uint32_t(buf_.size());
    for (const auto& k : cabs_) {
      P32(0x02014b50); P8(20); P8(0); P8(20); P8(0); P16(0); P16(8); P16(hora_); P16(data_);
      P32(k.crc); P32(k.csize); P32(k.usize); P16(uint16_t(k.nome.size())); P16(0); P16(0); P16(0); P16(0);
      P32(0600u << 16); P32(k.off);
      buf_.insert(buf_.end(), k.nome.begin(), k.nome.end());
    }
    const uint32_t tam = uint32_t(buf_.size()) - ini;
    P32(0x06054b50); P16(0); P16(0); P16(uint16_t(cabs_.size())); P16(uint16_t(cabs_.size())); P32(tam); P32(ini); P16(0);
    return std::move(buf_);
  }

 private:
  struct Cab { std::string nome; uint32_t crc, csize, usize, off; };
  void P8(uint8_t v) { buf_.push_back(v); }
  void P16(uint16_t v) { P8(uint8_t(v)); P8(uint8_t(v >> 8)); }
  void P32(uint32_t v) { P16(uint16_t(v)); P16(uint16_t(v >> 16)); }
  uint16_t data_, hora_;
  Bytes buf_;
  std::vector<Cab> cabs_;
};

}  // namespace zipmin
