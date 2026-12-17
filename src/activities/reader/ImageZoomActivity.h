#pragma once

#include <Epub/blocks/ImageBlock.h>
#include <Memory.h>

#include <atomic>

#include "ImageZoomGeometry.h"
#include "activities/Activity.h"

#if CROSSINK_APP_CAP_TOUCH
// Full-screen view of a book image. A tap zooms in around the finger and the next tap returns to the page. Two
// fingers resize the image anywhere between full screen and MAX_ZOOM_PERCENT; one finger pans a zoomed image. Back
// and the Home key return at any point.
class ImageZoomActivity final : public Activity {
 public:
  ImageZoomActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const ImageBlock& image)
      : Activity("ImageZoom", renderer, mappedInput), image(image) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  // A pan or a pinch can look like the gestures reserved for the frontlight and Home. Block those only while a
  // finger is down: the Home key is not delivered at all to an activity that blocks global input.
  bool blocksGlobalInput() const override;
  // Each frame starts from the finger position the main loop last saw, so poll faster while the image follows one.
  uint8_t inputPollDelayMs() const override { return dragging || pinching ? 2 : 10; }

 private:
  // Zoom is in percent of the full-screen size.
  static constexpr int TAP_ZOOM_PERCENT = 150;
  static constexpr int MAX_ZOOM_PERCENT = 300;
  // A pinch that ends this close to the decoded size is a pan: not worth decoding the image again.
  static constexpr int MIN_ZOOM_CHANGE_PERCENT = 5;
  static constexpr int DRAG_SLOP_PX = 28;
  // A frame that moved or grew at least this much since the last one uses the quick motion frame: detail is not
  // visible at that speed. Five percent of a full-screen image is 24 pixels at its edge.
  static constexpr int QUICK_PAN_PX = 24;
  static constexpr int QUICK_ZOOM_PERCENT = 5;
  // One finger may lift before the other, and the touch controller may lose one for a moment.
  static constexpr unsigned long PINCH_END_MS = 150;

  bool loadZoom();
  bool buildPanelImage();
  bool panTo(int x, int y);
  void pinchTo(int x1, int y1, int x2, int y2);
  void endPinch();
  bool movedFar(int x, int y, int percent);

  ImageBlock image;

  // Main loop only.
  bool touching = false;
  int touchStartX = 0;
  int touchStartY = 0;
  int touchX = 0;
  int touchY = 0;
  int pannedToX = 0;
  int pannedToY = 0;
  bool pinchTracking = false;  // both fingers were on the screen on the previous loop
  unsigned long pinchSeenMs = 0;
  struct {
    int distance;
    int percent;
    int centerX;
    int centerY;
    int originX;
    int originY;
  } pinchStart{};

  // Written by the main loop; a drag draws fast black-and-white frames, pale ones where the panel has motion frames.
  std::atomic<bool> dragging{false};
  // Written by the main loop; two fingers are resizing the image and the screen shows a stretched preview.
  std::atomic<bool> pinching{false};
  // Written by the render task after a quick motion frame; the main loop then asks for one full-strength frame when
  // the fingers rest, so a held image is not left pale.
  std::atomic<bool> settle{false};
  // Written by the render task; the main loop then closes the viewer.
  std::atomic<bool> failed{false};

  // Guarded by RenderLock. The main loop reads zoomPercent without it: the only other writer is the fallback in
  // loadZoom(), and both values there mean "zoomed".
  int zoomPercent = 100;  // wanted zoom
  int loadedPercent = 0;  // zoom of `pixels`, 0 before the first load
  // A pinch chose the origin for the next load. Otherwise the load keeps the tapped point under the finger.
  bool originChosen = false;
  int tapX = 0;
  int tapY = 0;
  ImageZoomGeometry::Size fitSize;
  ImageZoomGeometry::Size size;
  int originX = 0;
  int originY = 0;
  // Zoom and corner of the preview while two fingers resize the image.
  int previewPercent = 100;
  int previewX = 0;
  int previewY = 0;
  // Packed 2-bit image at the current zoom, so panning never decodes. On a 480x800 screen: 216 KB at the tap zoom,
  // up to 864 KB at the largest.
  HeapByteBuffer pixels;
  // The image again, dithered to 1 bit and rotated as panel memory is: half the size of `pixels`. A drag frame
  // copies its rows and a pinch frame stretches it, so neither dithers every pixel. At full-screen size it is built
  // by the first pinch; empty after a failed allocation.
  HeapByteBuffer panelImage;
  ImageZoomGeometry::Size panelImageSize;
  // Motion frames are on the panel: the next ordinary refresh must follow HalDisplay::endMotion().
  bool inMotion = false;
  // Render task only: where the last frame drew the image and at what zoom. See movedFar().
  int shownX = 0;
  int shownY = 0;
  int shownPercent = 0;
};
#endif
