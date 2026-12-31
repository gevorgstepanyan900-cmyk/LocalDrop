#include "dk_codec.h"

#include <algorithm>

#include "dk_jpeg.h"
#include "dk_lz4.h"

namespace dk {

namespace {
struct Wr {
  std::vector<uint8_t>& b;
  void u8(uint8_t v) { b.push_back(v); }
  void u16(uint16_t v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
  void u32(uint32_t v) { u16(uint16_t(v >> 16)); u16(uint16_t(v)); }
};

struct TileRect { int tx0, ty0, tx1, ty1; };  // inclusive

// Row runs of marked tiles; runs with the same columns in consecutive rows are merged into one rectangle.
std::vector<TileRect> merge_mask(const std::vector<uint8_t>& mask, int tx, int ty) {
  std::vector<TileRect> done;
  std::vector<TileRect> open;  // rectangles that reach the previous row
  for (int y = 0; y < ty; y++) {
    std::vector<TileRect> next;
    int x = 0;
    while (x < tx) {
      if (!mask[size_t(y) * size_t(tx) + size_t(x)]) { x++; continue; }
      int x0 = x;
      while (x < tx && mask[size_t(y) * size_t(tx) + size_t(x)]) x++;
      int x1 = x - 1;
      bool merged = false;
      for (size_t k = 0; k < open.size(); k++) {
        if (open[k].tx0 == x0 && open[k].tx1 == x1 && open[k].ty1 == y - 1) {
          next.push_back({x0, open[k].ty0, x1, y});
          open[k].tx0 = -1;  // taken
          merged = true;
          break;
        }
      }
      if (!merged) next.push_back({x0, y, x1, y});
    }
    for (auto& r : open) if (r.tx0 >= 0) done.push_back(r);
    open.swap(next);
  }
  for (auto& r : open) done.push_back(r);
  return done;
}

// More distinct colours than `limit` in the tile? (stops early: photographs end after a few pixels)
bool more_colors_than(const uint8_t* base, int stride, int tw, int th, int limit) {
  uint32_t seen[64];
  int n = 0;
  for (int y = 0; y < th; y++) {
    const uint32_t* p = reinterpret_cast<const uint32_t*>(base + size_t(y) * size_t(stride));
    for (int x = 0; x < tw; x++) {
      uint32_t c = p[x] & 0x00ffffff;
      int i = 0;
      while (i < n && seen[i] != c) i++;
      if (i == n) {
        if (n >= limit) return true;
        seen[n++] = c;
      }
    }
  }
  return false;
}
}  // namespace

bool FrameEncoder::encode(const uint8_t* cur, int w, int h, int stride, uint32_t frameId, int64_t nowMs, std::vector<uint8_t>* payload, EncoderStats* stats) {
  if (w <= 0 || h <= 0) return false;
  const int tx = (w + kTile - 1) / kTile, ty = (h + kTile - 1) / kTile;
  const size_t tiles = size_t(tx) * size_t(ty);
  const bool full = full_ || w != pw_ || h != ph_ || prev_.size() != size_t(w) * size_t(h) * 4;
  if (full) {
    prev_.assign(size_t(w) * size_t(h) * 4, 0);
    lossy_.assign(tiles, 0);
    changedMs_.assign(tiles, nowMs);
    pw_ = w;
    ph_ = h;
  }

  std::vector<uint8_t> dirty(tiles, 0);
  size_t dirtyCount = 0;
  for (int j = 0; j < ty; j++) {
    int y0 = j * kTile, th = std::min(kTile, h - y0);
    for (int i = 0; i < tx; i++) {
      int x0 = i * kTile, tw = std::min(kTile, w - x0);
      bool d = full;
      for (int y = 0; !d && y < th; y++)
        d = std::memcmp(cur + size_t(y0 + y) * size_t(stride) + size_t(x0) * 4, prev_.data() + (size_t(y0 + y) * size_t(w) + size_t(x0)) * 4, size_t(tw) * 4) != 0;
      if (d) {
        dirty[size_t(j) * size_t(tx) + size_t(i)] = 1;
        changedMs_[size_t(j) * size_t(tx) + size_t(i)] = nowMs;
        dirtyCount++;
      }
    }
  }

  // which tiles go lossless, which lossy
  std::vector<uint8_t> lossless(tiles, 0), lossy(tiles, 0);
  size_t refine = 0;
  for (size_t t = 0; t < tiles; t++) {
    if (!dirty[t]) continue;
    int i = int(t % size_t(tx)), j = int(t / size_t(tx));
    int x0 = i * kTile, y0 = j * kTile, tw = std::min(kTile, w - x0), th = std::min(kTile, h - y0);
    bool photo = dirtyCount > size_t(lossless_max_tiles) && more_colors_than(cur + size_t(y0) * size_t(stride) + size_t(x0) * 4, stride, tw, th, lossy_color_limit);
    (photo ? lossy : lossless)[t] = 1;
  }
  if (dirtyCount <= 8) {  // quiet moment: make earlier JPEG tiles exact
    for (size_t t = 0; t < tiles && refine < 48; t++)
      if (!dirty[t] && lossy_[t] && nowMs - changedMs_[t] >= refine_delay_ms) { lossless[t] = 1; refine++; }
  }
  if (dirtyCount == 0 && refine == 0) return false;

  std::vector<uint8_t>& out = *payload;
  out.clear();
  Wr wr{out};
  wr.u32(frameId);
  wr.u16(uint16_t(w));
  wr.u16(uint16_t(h));
  wr.u8(full ? 1 : 0);
  size_t countPos = out.size();
  wr.u16(0);
  int count = 0;
  EncoderStats st;
  std::vector<uint8_t> raw, packed, jpg;

  auto emit = [&](const TileRect& r, bool asJpeg) {
    int x0 = r.tx0 * kTile, y0 = r.ty0 * kTile;
    int rw = std::min(w, (r.tx1 + 1) * kTile) - x0, rh = std::min(h, (r.ty1 + 1) * kTile) - y0;
    const uint8_t* base = cur + size_t(y0) * size_t(stride) + size_t(x0) * 4;
    uint8_t enc;
    const uint8_t* data;
    size_t len;
    uint8_t solid[4];
    if (asJpeg) {
      jpeg_encode_bgra(base, stride, rw, rh, quality_, &jpg);
      enc = ENC_JPEG; data = jpg.data(); len = jpg.size(); st.jpeg++;
    } else {
      raw.resize(size_t(rw) * size_t(rh) * 4);
      for (int y = 0; y < rh; y++) std::memcpy(raw.data() + size_t(y) * size_t(rw) * 4, base + size_t(y) * size_t(stride), size_t(rw) * 4);
      const uint32_t* px = reinterpret_cast<const uint32_t*>(raw.data());
      size_t np = size_t(rw) * size_t(rh);
      size_t k = 1;
      while (k < np && px[k] == px[0]) k++;
      if (k == np) {
        std::memcpy(solid, raw.data(), 4);
        enc = ENC_SOLID; data = solid; len = 4; st.solid++;
      } else {
        packed.resize(lz4_bound(raw.size()));
        size_t cs = lz4_compress(raw.data(), raw.size(), packed.data());
        if (cs < raw.size()) { enc = ENC_LZ4; data = packed.data(); len = cs; st.lz4++; }
        else { enc = ENC_RAW; data = raw.data(); len = raw.size(); st.raw++; }
      }
    }
    wr.u16(uint16_t(x0)); wr.u16(uint16_t(y0)); wr.u16(uint16_t(rw)); wr.u16(uint16_t(rh));
    wr.u8(enc);
    wr.u32(uint32_t(len));
    out.insert(out.end(), data, data + len);
    count++;
  };
  for (const TileRect& r : merge_mask(lossless, tx, ty)) emit(r, false);
  for (const TileRect& r : merge_mask(lossy, tx, ty)) emit(r, true);
  out[countPos] = uint8_t(count >> 8);
  out[countPos + 1] = uint8_t(count);

  // remember what the other side has now
  for (size_t t = 0; t < tiles; t++) {
    if (dirty[t]) {
      int i = int(t % size_t(tx)), j = int(t / size_t(tx));
      int x0 = i * kTile, y0 = j * kTile, tw = std::min(kTile, w - x0), th = std::min(kTile, h - y0);
      for (int y = 0; y < th; y++)
        std::memcpy(prev_.data() + (size_t(y0 + y) * size_t(w) + size_t(x0)) * 4, cur + size_t(y0 + y) * size_t(stride) + size_t(x0) * 4, size_t(tw) * 4);
    }
    if (lossy[t]) lossy_[t] = 1;
    else if (lossless[t]) lossy_[t] = 0;
  }
  full_ = false;
  st.bytes = out.size();
  st.rects = size_t(count);
  st.dirtyTiles = dirtyCount;
  st.refineTiles = refine;
  if (stats) *stats = st;
  return true;
}

bool FrameDecoder::apply(const uint8_t* d, size_t n) {
  if (n < 13) return false;
  auto u16 = [&](size_t o) { return int(d[o]) << 8 | d[o + 1]; };
  lastFrame = uint32_t(u16(0)) << 16 | uint32_t(u16(2));
  int w = u16(4), h = u16(6), count = u16(9);
  if (w <= 0 || h <= 0) return false;
  if (w != width || h != height || screen.size() != size_t(w) * size_t(h) * 4) {
    width = w; height = h;
    screen.assign(size_t(w) * size_t(h) * 4, 0);
  }
  size_t o = 11;
  for (int k = 0; k < count; k++) {
    if (n - o < 13) return false;
    int x = u16(o), y = u16(o + 2), rw = u16(o + 4), rh = u16(o + 6);
    uint8_t enc = d[o + 8];
    size_t len = size_t(d[o + 9]) << 24 | size_t(d[o + 10]) << 16 | size_t(d[o + 11]) << 8 | d[o + 12];
    o += 13;
    if (len > n - o || x + rw > w || y + rh > h || rw <= 0 || rh <= 0) return false;
    const uint8_t* p = d + o;
    if (enc == ENC_SOLID) {
      if (len != 4) return false;
      for (int yy = 0; yy < rh; yy++) for (int xx = 0; xx < rw; xx++) std::memcpy(&screen[(size_t(y + yy) * size_t(w) + size_t(x + xx)) * 4], p, 4);
    } else if (enc == ENC_LZ4 || enc == ENC_RAW) {
      std::vector<uint8_t> raw(size_t(rw) * size_t(rh) * 4);
      if (enc == ENC_RAW) { if (len != raw.size()) return false; std::memcpy(raw.data(), p, len); }
      else if (!lz4_decompress(p, len, raw.data(), raw.size())) return false;
      for (int yy = 0; yy < rh; yy++) std::memcpy(&screen[(size_t(y + yy) * size_t(w) + size_t(x)) * 4], raw.data() + size_t(yy) * size_t(rw) * 4, size_t(rw) * 4);
    } else if (enc == ENC_JPEG) {
      jpegRects++;  // (decoding JPEG is done by the Kotlin side in the cross tests)
    } else {
      return false;
    }
    o += len;
  }
  return o == n;
}

}  // namespace dk
