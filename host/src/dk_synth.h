// A deterministic "screen" for tests and for the simulator: flat background, a window with text-like lines, a typing line,
// an animated photo-like area and a moving square. From frame `kStaticFrom` on nothing changes any more.
#pragma once
#include <cstdint>
#include <cstring>

namespace dk {

constexpr int kStaticFrom = 40;

inline uint32_t synth_hash(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u ^ (c + 0x165667B1u) * 0xC2B2AE3Du;
  h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
  return h;
}

inline void synth_render(int w, int h, int frame, uint8_t* bgra) {
  int f = frame < kStaticFrom ? frame : kStaticFrom;
  auto put = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    uint8_t* p = bgra + (size_t(y) * size_t(w) + size_t(x)) * 4;
    p[0] = b; p[1] = g; p[2] = r; p[3] = 255;
  };
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) put(x, y, 30, 60, 90);
  int wx = w / 10, wy = h / 8, ww = w * 6 / 10, wh = h * 6 / 10;
  for (int y = wy; y < wy + wh; y++) for (int x = wx; x < wx + ww; x++) put(x, y, y < wy + 24 ? 40 : 250, y < wy + 24 ? 90 : 250, y < wy + 24 ? 200 : 250);
  for (int line = 0; line < (wh - 40) / 16; line++)  // text-like bars
    for (int x = wx + 10; x < wx + ww - 10; x++)
      if (synth_hash(uint32_t(line), uint32_t(x / 6), 1) % 5 != 0 && (x % 6) < 4)
        for (int y = 0; y < 8; y++) put(x, wy + 34 + line * 16 + y, 20, 20, 20);
  int typed = f * 3;  // the typing line grows: a small change per frame
  for (int c = 0; c < typed; c++)
    for (int y = 0; y < 10; y++) for (int x = 0; x < 5; x++)
      if (synth_hash(uint32_t(c), uint32_t(x), uint32_t(y)) % 3) put(wx + 10 + c * 6 + x, wy + wh - 24 + y, 0, 0, 120);
  int px = w * 62 / 100, py = h * 55 / 100, pw = w * 3 / 10, ph = h * 3 / 10;  // "photo": colourful, moves until kStaticFrom
  for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) {
    uint32_t n = synth_hash(uint32_t(x + f * 5), uint32_t(y + f * 3), 7);
    put(px + x, py + y, uint8_t(x * 255 / pw + (n & 15)), uint8_t(y * 255 / ph + ((n >> 4) & 15)), uint8_t(((x + y + f * 7) & 255) + ((n >> 8) & 15)));
  }
  int sx = 10 + (f * 17) % (w - 40), sy = 10 + (f * 11) % (h - 40);  // a moving square
  for (int y = 0; y < 24; y++) for (int x = 0; x < 24; x++) put(sx + x, sy + y, 255, 200, 0);
}

}  // namespace dk
