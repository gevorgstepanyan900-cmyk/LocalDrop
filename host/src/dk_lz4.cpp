#include "dk_lz4.h"

#include <cstring>

namespace dk {

size_t lz4_bound(size_t n) { return n + n / 255 + 32; }

static inline uint32_t rd32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return v;
}

static inline uint8_t* put_length(uint8_t* op, size_t rest) {
  while (rest >= 255) { *op++ = 255; rest -= 255; }
  *op++ = uint8_t(rest);
  return op;
}

size_t lz4_compress(const uint8_t* src, size_t n, uint8_t* dst) {
  uint8_t* op = dst;
  const uint8_t* ip = src;
  const uint8_t* anchor = src;
  if (n >= 13) {
    const int bits = n < 4096 ? 10 : 12;  // a smaller table is cheaper to clear for small inputs
    uint32_t tab[4096];
    std::memset(tab, 0, sizeof(uint32_t) << bits);
    const uint8_t* const mflimit = src + n - 12;    // a match may not start in the last 12 bytes
    const uint8_t* const matchlimit = src + n - 5;  // and may not reach the last 5 bytes
    ip++;
    while (ip < mflimit) {
      uint32_t seq = rd32(ip);
      uint32_t h = (seq * 2654435761u) >> (32 - bits);
      const uint8_t* ref = src + tab[h];
      tab[h] = uint32_t(ip - src);
      if (ref < ip && size_t(ip - ref) <= 65535 && rd32(ref) == seq) {
        while (ip > anchor && ref > src && ip[-1] == ref[-1]) { ip--; ref--; }  // extend backwards
        const uint8_t* mp = ip + 4;
        const uint8_t* rp = ref + 4;
        while (mp + 8 <= matchlimit) {  // extend forwards, 8 bytes at a time
          uint64_t a, b;
          std::memcpy(&a, mp, 8);
          std::memcpy(&b, rp, 8);
          if (a != b) {
            uint64_t d = a ^ b;
            int bytes = 0;
            while (!(d & 0xff)) { d >>= 8; bytes++; }  // little endian: the first differing byte
            mp += bytes;
            rp += bytes;
            goto matched;
          }
          mp += 8;
          rp += 8;
        }
        while (mp < matchlimit && *mp == *rp) { mp++; rp++; }
      matched:;
        size_t mlen = size_t(mp - ip), lit = size_t(ip - anchor), ml = mlen - 4;
        uint8_t* token = op++;
        if (lit >= 15) { *token = 15 << 4; op = put_length(op, lit - 15); } else *token = uint8_t(lit << 4);
        if (lit) std::memcpy(op, anchor, lit);
        op += lit;
        size_t off = size_t(ip - ref);
        *op++ = uint8_t(off & 255);
        *op++ = uint8_t(off >> 8);
        if (ml >= 15) { *token |= 15; op = put_length(op, ml - 15); } else *token |= uint8_t(ml);
        ip = mp;
        anchor = ip;
        if (ip - 2 > src) tab[(rd32(ip - 2) * 2654435761u) >> (32 - bits)] = uint32_t(ip - 2 - src);  // helps the next match
        continue;
      }
      ip += 1 + ((ip - anchor) >> 6);  // go faster through data that does not compress
    }
  }
  size_t lit = size_t(src + n - anchor);
  uint8_t* token = op++;
  if (lit >= 15) { *token = 15 << 4; op = put_length(op, lit - 15); } else *token = uint8_t(lit << 4);
  if (lit) std::memcpy(op, anchor, lit);
  op += lit;
  return size_t(op - dst);
}

bool lz4_decompress(const uint8_t* src, size_t n, uint8_t* dst, size_t expected) {
  const uint8_t* ip = src;
  const uint8_t* const iend = src + n;
  uint8_t* op = dst;
  uint8_t* const oend = dst + expected;
  while (ip < iend) {
    uint8_t token = *ip++;
    size_t lit = token >> 4;
    if (lit == 15) {
      uint8_t s;
      do {
        if (ip >= iend) return false;
        s = *ip++;
        lit += s;
      } while (s == 255);
    }
    if (lit > size_t(iend - ip) || lit > size_t(oend - op)) return false;
    if (lit) std::memcpy(op, ip, lit);
    op += lit;
    ip += lit;
    if (ip >= iend) break;  // the last sequence has literals only
    if (iend - ip < 2) return false;
    size_t off = size_t(ip[0]) | size_t(ip[1]) << 8;
    ip += 2;
    if (off == 0 || off > size_t(op - dst)) return false;
    size_t ml = token & 15;
    if (ml == 15) {
      uint8_t s;
      do {
        if (ip >= iend) return false;
        s = *ip++;
        ml += s;
      } while (s == 255);
    }
    ml += 4;
    if (ml > size_t(oend - op)) return false;
    const uint8_t* m = op - off;
    for (size_t i = 0; i < ml; i++) op[i] = m[i];  // may overlap: byte by byte
    op += ml;
  }
  return op == oend;
}

}  // namespace dk
