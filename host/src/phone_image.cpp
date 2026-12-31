#include "phone_image.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_ASSERT(x) ((void)0)
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "../../third_party/stb_image.h"

namespace dk {

bool decode_phone_jpeg(const uint8_t* data, size_t n, std::vector<uint8_t>* bgra, int* w, int* h) {
  if (!data || n < 4 || n > 16u * 1024 * 1024 || data[0] != 0xFF || data[1] != 0xD8) return false;
  int x = 0, y = 0, comp = 0;
  if (!stbi_info_from_memory(data, int(n), &x, &y, &comp) || x <= 0 || y <= 0 || x > 8192 || y > 8192) return false;
  stbi_uc* px = stbi_load_from_memory(data, int(n), &x, &y, &comp, 4);
  if (!px) return false;
  size_t count = size_t(x) * size_t(y);
  bgra->resize(count * 4);
  uint8_t* d = bgra->data();
  for (size_t i = 0; i < count; i++) {
    d[4 * i] = px[4 * i + 2];
    d[4 * i + 1] = px[4 * i + 1];
    d[4 * i + 2] = px[4 * i];
    d[4 * i + 3] = 255;
  }
  stbi_image_free(px);
  *w = x;
  *h = y;
  return true;
}

}  // namespace dk
