#pragma once

#include <algorithm>
#include <cstdint>

// Placement math for the full-screen image viewer, per axis where possible. Origins are screen coordinates of the
// image's top-left corner, so a zoomed image usually has negative ones.
namespace ImageZoomGeometry {

struct Size {
  int width = 0;
  int height = 0;
};

// Largest size with the image's aspect ratio that fits the screen. Small images are enlarged.
constexpr Size fit(const Size image, const Size screen) {
  if (image.width <= 0 || image.height <= 0) return {};
  if (static_cast<int64_t>(image.width) * screen.height >= static_cast<int64_t>(image.height) * screen.width) {
    const int height = static_cast<int>(static_cast<int64_t>(image.height) * screen.width / image.width);
    return {screen.width, std::max(1, height)};
  }
  const int width = static_cast<int>(static_cast<int64_t>(image.width) * screen.height / image.height);
  return {std::max(1, width), screen.height};
}

// Center an image smaller than the screen; otherwise never pull its edge inside the screen.
constexpr int clampOrigin(const int origin, const int size, const int screen) {
  if (size <= screen) return (screen - size) / 2;
  return std::clamp(origin, screen - size, 0);
}

// Origin after resizing that keeps the tapped image point under the finger.
constexpr int zoomOrigin(const int origin, const int oldSize, const int newSize, const int screen, const int tap) {
  if (oldSize <= 0) return clampOrigin(0, newSize, screen);
  const int point = std::clamp(tap - origin, 0, oldSize);
  return clampOrigin(tap - static_cast<int>(static_cast<int64_t>(point) * newSize / oldSize), newSize, screen);
}

}  // namespace ImageZoomGeometry
