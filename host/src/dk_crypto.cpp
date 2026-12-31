#include "dk_crypto.h"

#include <cstdio>
#include <cstring>
#include <string>

#ifdef _WIN32
#include <windows.h>
extern "C" BOOLEAN NTAPI SystemFunction036(PVOID, ULONG);  // RtlGenRandom (advapi32): Windows XP and later
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace dk {

// ============================================================ SHA-256
static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
    0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
    0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
    0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
    0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
    0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void Sha256::init() {
  static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::memcpy(h_, iv, sizeof h_);
  used_ = 0;
  total_ = 0;
}

void Sha256::block(const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & g);
    uint32_t t1 = h + S1 + ch + K256[i] + w[i];
    uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + mj;
    h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e; h_[5] += f; h_[6] += g; h_[7] += h;
}

void Sha256::update(const void* data, size_t n) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  total_ += n;
  if (used_) {
    size_t take = 64 - used_ < n ? 64 - used_ : n;
    std::memcpy(buf_ + used_, p, take);
    used_ += take; p += take; n -= take;
    if (used_ == 64) { block(buf_); used_ = 0; }
  }
  while (n >= 64) { block(p); p += 64; n -= 64; }
  if (n) { std::memcpy(buf_, p, n); used_ = n; }
}

void Sha256::final(uint8_t out[32]) {
  uint64_t bits = total_ * 8;
  uint8_t pad = 0x80;
  update(&pad, 1);
  uint8_t zero = 0;
  while (used_ != 56) update(&zero, 1);
  uint8_t len[8];
  for (int i = 0; i < 8; i++) len[i] = uint8_t(bits >> (56 - 8 * i));
  update(len, 8);
  for (int i = 0; i < 8; i++) { out[4 * i] = uint8_t(h_[i] >> 24); out[4 * i + 1] = uint8_t(h_[i] >> 16); out[4 * i + 2] = uint8_t(h_[i] >> 8); out[4 * i + 3] = uint8_t(h_[i]); }
}

void sha256(const void* data, size_t n, uint8_t out[32]) {
  Sha256 s;
  s.update(data, n);
  s.final(out);
}

void hmac_sha256(const uint8_t* key, size_t keyLen, const uint8_t* data, size_t dataLen, uint8_t out[32]) {
  uint8_t k[64] = {0};
  if (keyLen > 64) sha256(key, keyLen, k);
  else if (keyLen) std::memcpy(k, key, keyLen);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
  uint8_t inner[32];
  Sha256 a;
  a.update(ipad, 64);
  if (dataLen) a.update(data, dataLen);
  a.final(inner);
  Sha256 b;
  b.update(opad, 64);
  b.update(inner, 32);
  b.final(out);
}

void hkdf_extract(const uint8_t* salt, size_t saltLen, const uint8_t* ikm, size_t ikmLen, uint8_t prk[32]) {
  static const uint8_t zeros[32] = {0};
  if (saltLen == 0) hmac_sha256(zeros, 32, ikm, ikmLen, prk);
  else hmac_sha256(salt, saltLen, ikm, ikmLen, prk);
}

void hkdf_expand(const uint8_t prk[32], const uint8_t* info, size_t infoLen, uint8_t* out, size_t outLen) {
  uint8_t t[32];
  size_t tl = 0, done = 0;
  uint8_t counter = 1;
  while (done < outLen) {
    std::vector<uint8_t> in(t, t + tl);
    in.insert(in.end(), info, info + infoLen);
    in.push_back(counter++);
    hmac_sha256(prk, 32, in.data(), in.size(), t);
    tl = 32;
    size_t take = outLen - done < 32 ? outLen - done : 32;
    std::memcpy(out + done, t, take);
    done += take;
  }
}

// ============================================================ X25519 (TweetNaCl-style, 16 limbs of 16 bits)
namespace {
typedef int64_t gf[16];
const gf k121665 = {0xDB41, 1};

void car25519(gf o) {
  for (int i = 0; i < 16; i++) {
    o[i] += (int64_t(1) << 16);
    int64_t c = o[i] >> 16;
    o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
    o[i] -= c * 65536;
  }
}
void sel25519(gf p, gf q, int b) {
  int64_t c = ~(int64_t(b) - 1);
  for (int i = 0; i < 16; i++) {
    int64_t t = c & (p[i] ^ q[i]);
    p[i] ^= t;
    q[i] ^= t;
  }
}
void pack25519(uint8_t* o, const gf n) {
  gf m, t;
  for (int i = 0; i < 16; i++) t[i] = n[i];
  car25519(t); car25519(t); car25519(t);
  for (int j = 0; j < 2; j++) {
    m[0] = t[0] - 0xffed;
    for (int i = 1; i < 15; i++) {
      m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
      m[i - 1] &= 0xffff;
    }
    m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
    int b = int((m[15] >> 16) & 1);
    m[14] &= 0xffff;
    sel25519(t, m, 1 - b);
  }
  for (int i = 0; i < 16; i++) { o[2 * i] = uint8_t(t[i] & 0xff); o[2 * i + 1] = uint8_t(t[i] >> 8); }
}
void unpack25519(gf o, const uint8_t* n) {
  for (int i = 0; i < 16; i++) o[i] = n[2 * i] + (int64_t(n[2 * i + 1]) << 8);
  o[15] &= 0x7fff;
}
void A(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
void Z(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
void M(gf o, const gf a, const gf b) {
  int64_t t[31];
  for (int i = 0; i < 31; i++) t[i] = 0;
  for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
  for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
  for (int i = 0; i < 16; i++) o[i] = t[i];
  car25519(o);
  car25519(o);
}
void S(gf o, const gf a) { M(o, a, a); }
void inv25519(gf o, const gf i) {
  gf c;
  for (int a = 0; a < 16; a++) c[a] = i[a];
  for (int a = 253; a >= 0; a--) {
    S(c, c);
    if (a != 2 && a != 4) M(c, c, i);
  }
  for (int a = 0; a < 16; a++) o[a] = c[a];
}
}  // namespace

bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
  uint8_t z[32];
  int64_t x[80];
  gf a, b, c, d, e, f;
  for (int i = 0; i < 31; i++) z[i] = scalar[i];
  z[31] = (scalar[31] & 127) | 64;
  z[0] &= 248;
  unpack25519(x, point);
  for (int i = 0; i < 16; i++) { b[i] = x[i]; d[i] = a[i] = c[i] = 0; }
  a[0] = d[0] = 1;
  for (int i = 254; i >= 0; --i) {
    int r = (z[i >> 3] >> (i & 7)) & 1;
    sel25519(a, b, r);
    sel25519(c, d, r);
    A(e, a, c); Z(a, a, c); A(c, b, d); Z(b, b, d);
    S(d, e); S(f, a); M(a, c, a); M(c, b, e);
    A(e, a, c); Z(a, a, c); S(b, a); Z(c, d, f);
    M(a, c, k121665); A(a, a, d); M(c, c, a); M(a, d, f);
    M(d, b, x); S(b, e);
    sel25519(a, b, r);
    sel25519(c, d, r);
  }
  for (int i = 0; i < 16; i++) { x[i + 16] = a[i]; x[i + 32] = c[i]; x[i + 48] = b[i]; x[i + 64] = d[i]; }
  inv25519(x + 32, x + 32);
  M(x + 16, x + 16, x + 32);
  pack25519(out, x + 16);
  uint8_t acc = 0;
  for (int i = 0; i < 32; i++) acc |= out[i];
  return acc != 0;
}

void x25519_public(uint8_t pub[32], const uint8_t priv[32]) {
  uint8_t base[32] = {9};
  x25519(pub, priv, base);
}

// ============================================================ AES (encryption only: GCM needs nothing else) + GCM
namespace {
uint8_t SBOX[256];
uint32_t TE[4][256];
bool tablesReady = false;

uint8_t xtime(uint8_t x) { return uint8_t((x << 1) ^ ((x >> 7) * 0x1b)); }

void make_tables() {
  // the S-box from its definition (multiplicative inverse in GF(2^8) + affine transform)
  uint8_t p = 1, q = 1;
  do {
    p = uint8_t(p ^ (p << 1) ^ ((p & 0x80) ? 0x1b : 0));
    q ^= q << 1; q ^= q << 2; q ^= q << 4;
    if (q & 0x80) q ^= 0x09;
    uint8_t x = uint8_t(q ^ ((q << 1) | (q >> 7)) ^ ((q << 2) | (q >> 6)) ^ ((q << 3) | (q >> 5)) ^ ((q << 4) | (q >> 4)));
    SBOX[p] = uint8_t(x ^ 0x63);
  } while (p != 1);
  SBOX[0] = 0x63;
  for (int i = 0; i < 256; i++) {
    uint8_t s = SBOX[i], s2 = xtime(s), s3 = uint8_t(s2 ^ s);
    uint32_t w = uint32_t(s2) << 24 | uint32_t(s) << 16 | uint32_t(s) << 8 | s3;
    TE[0][i] = w;
    TE[1][i] = (w >> 8) | (w << 24);
    TE[2][i] = (w >> 16) | (w << 16);
    TE[3][i] = (w >> 24) | (w << 8);
  }
  tablesReady = true;
}

inline uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
inline void put_be32(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }
inline uint64_t be64(const uint8_t* p) { return uint64_t(be32(p)) << 32 | be32(p + 4); }
inline void put_be64(uint8_t* p, uint64_t v) { put_be32(p, uint32_t(v >> 32)); put_be32(p + 4, uint32_t(v)); }
}  // namespace

bool AesGcm::set_key(const uint8_t* key, size_t keyLen) {
  if (keyLen != 16 && keyLen != 32) return false;
  static bool once = (make_tables(), true);
  (void)once;
  int nk = int(keyLen / 4);
  rounds_ = nk + 6;
  int total = 4 * (rounds_ + 1);
  for (int i = 0; i < nk; i++) rk_[i] = be32(key + 4 * i);
  uint8_t rcon = 1;
  for (int i = nk; i < total; i++) {
    uint32_t t = rk_[i - 1];
    if (i % nk == 0) {
      t = (t << 8) | (t >> 24);
      t = uint32_t(SBOX[t >> 24]) << 24 | uint32_t(SBOX[(t >> 16) & 255]) << 16 | uint32_t(SBOX[(t >> 8) & 255]) << 8 | SBOX[t & 255];
      t ^= uint32_t(rcon) << 24;
      rcon = xtime(rcon);
    } else if (nk > 6 && i % nk == 4) {
      t = uint32_t(SBOX[t >> 24]) << 24 | uint32_t(SBOX[(t >> 16) & 255]) << 16 | uint32_t(SBOX[(t >> 8) & 255]) << 8 | SBOX[t & 255];
    }
    rk_[i] = rk_[i - nk] ^ t;
  }
  // GHASH key H = E(0) and its 4-bit multiplication tables
  uint8_t zero[16] = {0}, h[16];
  encrypt_block(zero, h);
  uint64_t vh = be64(h), vl = be64(h + 8);
  hl_[8] = vl; hh_[8] = vh; hh_[0] = 0; hl_[0] = 0;
  for (int i = 4; i > 0; i >>= 1) {
    uint32_t T = uint32_t(vl & 1) * 0xe1000000u;
    vl = (vh << 63) | (vl >> 1);
    vh = (vh >> 1) ^ (uint64_t(T) << 32);
    hl_[i] = vl; hh_[i] = vh;
  }
  for (int i = 2; i <= 8; i *= 2) {
    uint64_t* hiL = hl_ + i;
    uint64_t* hiH = hh_ + i;
    vh = *hiH; vl = *hiL;
    for (int j = 1; j < i; j++) { hiH[j] = vh ^ hh_[j]; hiL[j] = vl ^ hl_[j]; }
  }
  return true;
}

void AesGcm::encrypt_block(const uint8_t in[16], uint8_t out[16]) const {
  uint32_t s0 = be32(in) ^ rk_[0], s1 = be32(in + 4) ^ rk_[1], s2 = be32(in + 8) ^ rk_[2], s3 = be32(in + 12) ^ rk_[3];
  int k = 4;
  for (int r = 1; r < rounds_; r++, k += 4) {
    uint32_t t0 = TE[0][s0 >> 24] ^ TE[1][(s1 >> 16) & 255] ^ TE[2][(s2 >> 8) & 255] ^ TE[3][s3 & 255] ^ rk_[k];
    uint32_t t1 = TE[0][s1 >> 24] ^ TE[1][(s2 >> 16) & 255] ^ TE[2][(s3 >> 8) & 255] ^ TE[3][s0 & 255] ^ rk_[k + 1];
    uint32_t t2 = TE[0][s2 >> 24] ^ TE[1][(s3 >> 16) & 255] ^ TE[2][(s0 >> 8) & 255] ^ TE[3][s1 & 255] ^ rk_[k + 2];
    uint32_t t3 = TE[0][s3 >> 24] ^ TE[1][(s0 >> 16) & 255] ^ TE[2][(s1 >> 8) & 255] ^ TE[3][s2 & 255] ^ rk_[k + 3];
    s0 = t0; s1 = t1; s2 = t2; s3 = t3;
  }
  uint32_t o0 = (uint32_t(SBOX[s0 >> 24]) << 24 | uint32_t(SBOX[(s1 >> 16) & 255]) << 16 | uint32_t(SBOX[(s2 >> 8) & 255]) << 8 | SBOX[s3 & 255]) ^ rk_[k];
  uint32_t o1 = (uint32_t(SBOX[s1 >> 24]) << 24 | uint32_t(SBOX[(s2 >> 16) & 255]) << 16 | uint32_t(SBOX[(s3 >> 8) & 255]) << 8 | SBOX[s0 & 255]) ^ rk_[k + 1];
  uint32_t o2 = (uint32_t(SBOX[s2 >> 24]) << 24 | uint32_t(SBOX[(s3 >> 16) & 255]) << 16 | uint32_t(SBOX[(s0 >> 8) & 255]) << 8 | SBOX[s1 & 255]) ^ rk_[k + 2];
  uint32_t o3 = (uint32_t(SBOX[s3 >> 24]) << 24 | uint32_t(SBOX[(s0 >> 16) & 255]) << 16 | uint32_t(SBOX[(s1 >> 8) & 255]) << 8 | SBOX[s2 & 255]) ^ rk_[k + 3];
  put_be32(out, o0); put_be32(out + 4, o1); put_be32(out + 8, o2); put_be32(out + 12, o3);
}

void AesGcm::gmult(uint8_t x[16]) const {
  static const uint64_t last4[16] = {0x0000, 0x1c20, 0x3840, 0x2460, 0x7080, 0x6ca0, 0x48c0, 0x54e0,
                                     0xe100, 0xfd20, 0xd940, 0xc560, 0x9180, 0x8da0, 0xa9c0, 0xb5e0};
  uint8_t lo = x[15] & 0xf;
  uint64_t zh = hh_[lo], zl = hl_[lo];
  for (int i = 15; i >= 0; i--) {
    lo = x[i] & 0xf;
    uint8_t hi = (x[i] >> 4) & 0xf;
    if (i != 15) {
      uint8_t rem = uint8_t(zl & 0xf);
      zl = (zh << 60) | (zl >> 4);
      zh = zh >> 4;
      zh ^= last4[rem] << 48;
      zh ^= hh_[lo];
      zl ^= hl_[lo];
    }
    uint8_t rem = uint8_t(zl & 0xf);
    zl = (zh << 60) | (zl >> 4);
    zh = zh >> 4;
    zh ^= last4[rem] << 48;
    zh ^= hh_[hi];
    zl ^= hl_[hi];
  }
  put_be64(x, zh);
  put_be64(x + 8, zl);
}

void AesGcm::ghash(const uint8_t* aad, size_t aadLen, const uint8_t* ct, size_t n, uint8_t out[16]) const {
  uint8_t y[16] = {0};
  auto feed = [&](const uint8_t* p, size_t len) {
    while (len > 0) {
      size_t take = len < 16 ? len : 16;
      for (size_t i = 0; i < take; i++) y[i] ^= p[i];
      gmult(y);
      p += take;
      len -= take;
    }
  };
  feed(aad, aadLen);
  feed(ct, n);
  uint8_t lens[16];
  put_be64(lens, uint64_t(aadLen) * 8);
  put_be64(lens + 8, uint64_t(n) * 8);
  for (int i = 0; i < 16; i++) y[i] ^= lens[i];
  gmult(y);
  std::memcpy(out, y, 16);
}

void AesGcm::ctr(const uint8_t iv[12], const uint8_t* in, size_t n, uint8_t* out) const {
  uint8_t cb[16], ks[16];
  std::memcpy(cb, iv, 12);
  uint32_t counter = 2;  // counter 1 is used for the tag
  for (size_t off = 0; off < n; off += 16) {
    put_be32(cb + 12, counter++);
    encrypt_block(cb, ks);
    size_t take = n - off < 16 ? n - off : 16;
    for (size_t i = 0; i < take; i++) out[off + i] = in[off + i] ^ ks[i];
  }
}

void AesGcm::encrypt(const uint8_t iv[12], const uint8_t* aad, size_t aadLen, const uint8_t* in, size_t n, uint8_t* out, uint8_t tag[16]) const {
  ctr(iv, in, n, out);
  uint8_t g[16], j0[16], ek[16];
  ghash(aad, aadLen, out, n, g);
  std::memcpy(j0, iv, 12);
  put_be32(j0 + 12, 1);
  encrypt_block(j0, ek);
  for (int i = 0; i < 16; i++) tag[i] = g[i] ^ ek[i];
}

bool AesGcm::decrypt(const uint8_t iv[12], const uint8_t* aad, size_t aadLen, const uint8_t* in, size_t n, const uint8_t tag[16], uint8_t* out) const {
  uint8_t g[16], j0[16], ek[16], want[16];
  ghash(aad, aadLen, in, n, g);
  std::memcpy(j0, iv, 12);
  put_be32(j0 + 12, 1);
  encrypt_block(j0, ek);
  for (int i = 0; i < 16; i++) want[i] = g[i] ^ ek[i];
  if (!ct_equal(want, tag, 16)) return false;
  ctr(iv, in, n, out);
  return true;
}

bool ct_equal(const void* a, const void* b, size_t n) {
  const uint8_t* x = static_cast<const uint8_t*>(a);
  const uint8_t* y = static_cast<const uint8_t*>(b);
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= uint8_t(x[i] ^ y[i]);
  return d == 0;
}

void random_bytes(uint8_t* out, size_t n) {
#ifdef _WIN32
  SystemFunction036(out, ULONG(n));
#else
  int fd = open("/dev/urandom", O_RDONLY);
  size_t got = 0;
  while (fd >= 0 && got < n) {
    ssize_t r = read(fd, out + got, n - got);
    if (r <= 0) break;
    got += size_t(r);
  }
  if (fd >= 0) close(fd);
#endif
}

std::string to_hex_str(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) { s += d[p[i] >> 4]; s += d[p[i] & 15]; }
  return s;
}

}  // namespace dk
