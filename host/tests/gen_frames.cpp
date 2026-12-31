// Writes testvectors/frames.bin: real packets of the C++ encoder plus the picture they must produce (for the Kotlin unit test).
//   format: count u32, count x { len u32, payload }, width u32, height u32, crc32 u32   (big endian)
#include <cstdio>
#include <vector>

#include "../src/dk_codec.h"
#include "dk_test_support.h"

using namespace dk;

static void be32(FILE* f, uint32_t v) {
  uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
  std::fwrite(b, 1, 4, f);
}

int main(int argc, char** argv) {
  const int W = 320, H = 200;
  std::vector<uint8_t> src(size_t(W) * H * 4), payload;
  std::vector<std::vector<uint8_t>> frames;
  FrameEncoder enc;
  int64_t now = 0;
  for (int i = 0; i < 80; i++) {
    int f = i < 12 ? i : kStaticFrom;  // a few moving pictures, then still
    synth_render(W, H, f, src.data());
    now += i < 14 ? 16 : 120;
    if (enc.encode(src.data(), W, H, W * 4, uint32_t(i + 1), now, &payload)) frames.push_back(payload);
  }
  FILE* out = std::fopen(argc > 1 ? argv[1] : "frames.bin", "wb");
  if (!out) return 1;
  be32(out, uint32_t(frames.size()));
  for (const auto& p : frames) { be32(out, uint32_t(p.size())); std::fwrite(p.data(), 1, p.size(), out); }
  be32(out, uint32_t(W));
  be32(out, uint32_t(H));
  be32(out, crc32_of(src.data(), src.size()));
  std::fclose(out);
  std::printf("%zu frames\n", frames.size());
  return 0;
}
