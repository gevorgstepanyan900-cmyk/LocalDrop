// A small LZ4 block compressor / decompressor (the standard LZ4 block format, so any LZ4 decoder reads it).
#pragma once
#include <cstddef>
#include <cstdint>

namespace dk {
size_t lz4_bound(size_t n);                                           // destination size that always suffices
size_t lz4_compress(const uint8_t* src, size_t n, uint8_t* dst);      // returns the compressed size
bool lz4_decompress(const uint8_t* src, size_t n, uint8_t* dst, size_t expected);  // true when exactly `expected` bytes came out
}  // namespace dk
