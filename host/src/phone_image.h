// Decodes the pictures the phone sends in mirror mode (JPEG) into BGRA, the byte order Windows draws.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dk {
bool decode_phone_jpeg(const uint8_t* data, size_t n, std::vector<uint8_t>* bgra, int* w, int* h);
}
