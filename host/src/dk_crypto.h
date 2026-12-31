// LocalDesk cryptography, portable C++ (no external libraries): SHA-256, HMAC, HKDF, X25519, AES-GCM.
// Every function is tested against an independent reference implementation (testvectors/crypto.txt).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dk {

void sha256(const void* data, size_t n, uint8_t out[32]);

class Sha256 {
 public:
  Sha256() { init(); }
  void init();
  void update(const void* data, size_t n);
  void final(uint8_t out[32]);

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t used_ = 0;
  uint64_t total_ = 0;
};

void hmac_sha256(const uint8_t* key, size_t keyLen, const uint8_t* data, size_t dataLen, uint8_t out[32]);
// HKDF (RFC 5869) with SHA-256
void hkdf_extract(const uint8_t* salt, size_t saltLen, const uint8_t* ikm, size_t ikmLen, uint8_t prk[32]);
void hkdf_expand(const uint8_t prk[32], const uint8_t* info, size_t infoLen, uint8_t* out, size_t outLen);

// X25519 (RFC 7748). out = scalar * point. Returns false when the result is all zero (a bad public key).
bool x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
void x25519_public(uint8_t pub[32], const uint8_t priv[32]);

class AesGcm {
 public:
  bool set_key(const uint8_t* key, size_t keyLen);  // 16 or 32 bytes
  // iv: 12 bytes. out has n bytes; tag 16 bytes.
  void encrypt(const uint8_t iv[12], const uint8_t* aad, size_t aadLen, const uint8_t* in, size_t n, uint8_t* out, uint8_t tag[16]) const;
  // false when the tag does not match (out is then undefined)
  bool decrypt(const uint8_t iv[12], const uint8_t* aad, size_t aadLen, const uint8_t* in, size_t n, const uint8_t tag[16], uint8_t* out) const;

 private:
  void encrypt_block(const uint8_t in[16], uint8_t out[16]) const;
  void ghash(const uint8_t* aad, size_t aadLen, const uint8_t* ct, size_t n, uint8_t out[16]) const;
  void gmult(uint8_t x[16]) const;
  void ctr(const uint8_t iv[12], const uint8_t* in, size_t n, uint8_t* out) const;
  uint32_t rk_[60];
  int rounds_ = 0;
  uint64_t hh_[16], hl_[16];
};

bool ct_equal(const void* a, const void* b, size_t n);   // constant time
void random_bytes(uint8_t* out, size_t n);               // the operating system's random generator
std::string to_hex_str(const uint8_t* p, size_t n);

}  // namespace dk
