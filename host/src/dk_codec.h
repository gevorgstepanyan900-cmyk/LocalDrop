// LocalDesk screen codec. The screen is cut into 32x32 tiles. Only the tiles that changed are sent:
//  - few changes or flat tiles (text, windows, buttons): lossless (LZ4), a single colour: "solid"
//  - many changes of photographic content (video, scrolling pictures): JPEG
//  - when the picture stops, every JPEG tile is sent again losslessly ("refine"): the final picture is exactly the screen.
// Frame payload (big endian):  frameId u32, width u16, height u16, flags u8 (bit0 = full picture), count u16, then
// `count` x { x u16, y u16, w u16, h u16, enc u8, len u32, data[len] }.
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace dk {

constexpr int kTile = 32;
enum RectEnc : uint8_t { ENC_SOLID = 0, ENC_LZ4 = 1, ENC_JPEG = 2, ENC_RAW = 3 };

struct EncoderStats {
  size_t bytes = 0, rects = 0, solid = 0, lz4 = 0, jpeg = 0, raw = 0, dirtyTiles = 0, refineTiles = 0;
};

class FrameEncoder {
 public:
  void set_jpeg_quality(int q) { quality_ = q < 20 ? 20 : q > 95 ? 95 : q; }
  int jpeg_quality() const { return quality_; }
  void force_full() { full_ = true; }
  // `cur`: BGRA pixels, `stride` bytes per row. Returns false when nothing changed (and nothing is left to refine).
  bool encode(const uint8_t* cur, int w, int h, int stride, uint32_t frameId, int64_t nowMs, std::vector<uint8_t>* payload, EncoderStats* stats = nullptr);

  int refine_delay_ms = 250;    // a lossy tile is made exact after this long without changes
  int lossless_max_tiles = 12;  // up to this many changed tiles everything is sent losslessly (typing, hover, small updates)
  int lossy_color_limit = 24;   // above that many colours in a tile (and many changed tiles) the tile goes as JPEG

 private:
  std::vector<uint8_t> prev_;
  int pw_ = 0, ph_ = 0;
  std::vector<uint8_t> lossy_;
  std::vector<int64_t> changedMs_;
  bool full_ = true;
  int quality_ = 70;
};

// Applies a frame payload to a BGRA screen buffer (used by the tests; JPEG rects are handed to `jpeg`).
struct FrameDecoder {
  std::vector<uint8_t> screen;  // BGRA, width*height*4
  int width = 0, height = 0;
  uint32_t lastFrame = 0;
  size_t jpegRects = 0;
  // returns false when the payload is damaged
  bool apply(const uint8_t* data, size_t n);
};

}  // namespace dk
