#include "dk_jpeg.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#define STBIW_ASSERT(x) ((void)0)
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "../../third_party/stb_image_write.h"

namespace dk {

static void sink(void* ctx, void* data, int size) {
  auto* v = static_cast<std::vector<uint8_t>*>(ctx);
  v->insert(v->end(), static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
}

bool jpeg_encode_bgra(const uint8_t* bgra, int stride, int w, int h, int quality, std::vector<uint8_t>* out) {
  if (w <= 0 || h <= 0) return false;
  static thread_local std::vector<uint8_t> rgb;
  rgb.resize(size_t(w) * size_t(h) * 3);
  uint8_t* d = rgb.data();
  for (int y = 0; y < h; y++) {
    const uint8_t* s = bgra + size_t(y) * size_t(stride);
    for (int x = 0; x < w; x++, s += 4, d += 3) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; }
  }
  out->clear();
  return stbi_write_jpg_to_func(sink, out, w, h, 3, rgb.data(), quality) != 0;
}

}  // namespace dk
