#pragma once

#include <Epub/blocks/ImageBlock.h>
#include <Memory.h>

#include <atomic>

#include "ImageZoomGeometry.h"
#include "activities/Activity.h"

#if CROSSINK_APP_CAP_TOUCH
// Full-screen view of a book image. Each tap zooms in around the finger, a drag pans, and the tap after the last zoom
// step returns to the page. Back and the Home key return at any point.
class ImageZoomActivity final : public Activity {
 public:
  ImageZoomActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const ImageBlock& image)
      : Activity("ImageZoom", renderer, mappedInput), image(image) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  // A pan can cross the edges reserved for the frontlight and Home gestures. Block those only while the finger is
  // down: the Home key is not delivered at all to an activity that blocks global input.
  bool blocksGlobalInput() const override;

 private:
  static constexpr int MAX_LEVEL = 2;  // each level doubles the full-screen size
  static constexpr int DRAG_SLOP_PX = 28;

  bool loadLevel();
  void panTo(int x, int y);

  ImageBlock image;

  // Main loop only.
  bool touching = false;
  int touchStartX = 0;
  int touchStartY = 0;
  int touchX = 0;
  int touchY = 0;
  int pannedToX = 0;
  int pannedToY = 0;

  // Written by the main loop; a drag draws fast black-and-white frames.
  std::atomic<bool> dragging{false};
  // Written by the render task; the main loop then closes the viewer.
  std::atomic<bool> failed{false};

  // Guarded by RenderLock.
  int level = 0;
  int loadedLevel = -1;
  int tapX = 0;
  int tapY = 0;
  ImageZoomGeometry::Size fitSize;
  ImageZoomGeometry::Size size;
  int originX = 0;
  int originY = 0;
  // Packed 2-bit image at the current zoom, so panning never decodes. 4x of a 480x800 screen needs 1.5 MB of PSRAM.
  HeapByteBuffer pixels;
};
#endif
