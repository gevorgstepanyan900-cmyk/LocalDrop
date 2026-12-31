#pragma once
#include <cstdint>
#include <vector>
namespace dk {
// BGRA pixels (stride in bytes) -> a baseline JPEG (4:2:0 up to quality 90).
bool jpeg_encode_bgra(const uint8_t* bgra, int stride, int w, int h, int quality, std::vector<uint8_t>* out);
}
