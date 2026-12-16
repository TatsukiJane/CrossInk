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

// The single zoom step: one and a half times the full-screen size.
constexpr Size zoomed(const Size fitted) { return {fitted.width * 3 / 2, fitted.height * 3 / 2}; }

struct Placement {
  int x = 0;
  int y = 0;
  Size size;
};

// Where an image with the given screen origin lands in panel memory, which is rotated against the screen. `rotation`
// is GfxRenderer::Orientation: portrait, landscape clockwise, portrait inverted, landscape counter-clockwise.
constexpr Placement panelPlacement(const int rotation, const Size image, const int originX, const int originY,
                                   const Size panel) {
  switch (rotation) {
    case 0:
      return {originY, panel.height - image.width - originX, {image.height, image.width}};
    case 1:
      return {panel.width - image.width - originX, panel.height - image.height - originY, image};
    case 2:
      return {panel.width - image.height - originY, originX, {image.height, image.width}};
    default:
      return {originX, originY, image};
  }
}

// Copies a 1-bit image (first pixel in the top bit) onto another with its corner at (x, y), clipped to the target.
inline void blitBits(uint8_t* target, const int targetStride, const Size targetSize, const uint8_t* source,
                     const int sourceStride, const Size sourceSize, const int x, const int y) {
  const int left = std::max(x, 0);
  const int right = std::min(x + sourceSize.width, targetSize.width);
  const int bottom = std::min(y + sourceSize.height, targetSize.height);
  for (int row = std::max(y, 0); row < bottom; ++row) {
    uint8_t* to = target + static_cast<int64_t>(row) * targetStride;
    const uint8_t* from = source + static_cast<int64_t>(row - y) * sourceStride;
    // One target byte per step; the bytes at both ends keep their bits outside the copied range.
    for (int bit = left; bit < right;) {
      const int skip = bit & 7;
      const int count = std::min(8 - skip, right - bit);
      const int sourceBit = bit - x;
      const int sourceSkip = sourceBit & 7;
      const uint8_t* bytes = from + (sourceBit >> 3);
      // Read the second byte only when the range reaches it: the last one may end the buffer.
      const unsigned window = (bytes[0] << 8) | (sourceSkip + count > 8 ? bytes[1] : 0);
      const unsigned mask = (1u << count) - 1;
      const int shift = 8 - skip - count;
      uint8_t& out = to[bit >> 3];
      out = static_cast<uint8_t>((out & ~(mask << shift)) | (((window >> (16 - sourceSkip - count)) & mask) << shift));
      bit += count;
    }
  }
}

}  // namespace ImageZoomGeometry
