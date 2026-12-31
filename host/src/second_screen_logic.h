// The arithmetic of the "second screen" mode, without Windows, so that it can be tested anywhere.
#pragma once
#include <algorithm>

namespace dk {

struct Box {
  int left = 0, top = 0, right = 0, bottom = 0;
  int width() const { return right - left; }
  int height() const { return bottom - top; }
  bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// Where a window of `window` (now on the screen `from`) goes on a screen whose free area is `work`: the same distance
// from the top left corner where it fits, never larger than the screen and never outside it.
inline Box place_on_screen(const Box& window, const Box& from, const Box& work) {
  int w = std::max(1, std::min(window.width(), work.width()));
  int h = std::max(1, std::min(window.height(), work.height()));
  int dx = std::max(0, std::min(window.left - from.left, work.width() - w));
  int dy = std::max(0, std::min(window.top - from.top, work.height() - h));
  return Box{work.left + dx, work.top + dy, work.left + dx + w, work.top + dy + h};
}

}  // namespace dk
