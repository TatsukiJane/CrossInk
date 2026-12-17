#include "ImageZoomActivity.h"

#if CROSSINK_APP_CAP_TOUCH
#include <Epub/converters/ImageToFramebufferDecoder.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "activities/util/ImageViewerGrayscale.h"
#include "components/UITheme.h"

void ImageZoomActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void ImageZoomActivity::onExit() {
  // Leaving in the middle of a drag: the page under the viewer then starts from a clean refresh.
  if (inMotion) display.endMotion();
  inMotion = false;
  Activity::onExit();
}

bool ImageZoomActivity::blocksGlobalInput() const {
  int x = 0;
  int y = 0;
  int x2 = 0;
  int y2 = 0;
  if (pinching || mappedInput.getTwoFingerTouch(x, y, x2, y2)) return true;
  return zoomPercent > 100 && (mappedInput.isScreenTouchHeld(x, y) || mappedInput.wasScreenTouchReleased());
}

void ImageZoomActivity::loop() {
  if (failed) {
    finish();
    return;
  }

  // The main loop reads the zoom without the lock: see zoomPercent.
  const bool zoomed = zoomPercent > 100;
  // At full-screen size a left-edge swipe is Back; in a zoomed image it is a pan.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && !(zoomed && mappedInput.wasLeftEdgeGesture())) {
    finish();
    return;
  }

  int x = 0;
  int y = 0;
  int x2 = 0;
  int y2 = 0;
  if (mappedInput.getTwoFingerTouch(x, y, x2, y2)) {
    pinchTo(x, y, x2, y2);
    return;
  }
  if (pinching) {
    pinchTracking = false;
    if (mappedInput.wasScreenTouchReleased() || millis() - pinchSeenMs >= PINCH_END_MS) endPinch();
    return;
  }

  if (!dragging && mappedInput.wasScreenTapped(x, y)) {
    touching = false;
    if (zoomed) {
      finish();
      return;
    }
    {
      RenderLock lock(*this);
      tapX = x;
      tapY = y;
      originChosen = false;
      zoomPercent = TAP_ZOOM_PERCENT;
    }
    requestUpdate();
    return;
  }
  if (!zoomed) return;

  if (mappedInput.isScreenTouchHeld(x, y)) {
    if (!touching) {
      touching = true;
      touchStartX = pannedToX = x;
      touchStartY = pannedToY = y;
    }
    touchX = x;
    touchY = y;
    if (!dragging && std::abs(x - touchStartX) < DRAG_SLOP_PX && std::abs(y - touchStartY) < DRAG_SLOP_PX) return;
    dragging = true;
    // The panel is slower than the finger: skip positions until the previous frame is done.
    RenderLock lock(*this, RenderLock::Mode::Try);
    if (lock.ownsLock() && !panTo(x, y) && settle.exchange(false)) requestUpdate();
    return;
  }

  touching = false;
  if (!dragging) return;
  RenderLock lock(*this);
  panTo(touchX, touchY);
  dragging = false;
  requestUpdate();  // replace the last black-and-white frame with grayscale
}

bool ImageZoomActivity::panTo(const int x, const int y) {
  const int newX = ImageZoomGeometry::clampOrigin(originX + x - pannedToX, size.width, renderer.getScreenWidth());
  const int newY = ImageZoomGeometry::clampOrigin(originY + y - pannedToY, size.height, renderer.getScreenHeight());
  pannedToX = x;
  pannedToY = y;
  if (newX == originX && newY == originY) return false;
  originX = newX;
  originY = newY;
  requestUpdate();
  return true;
}

void ImageZoomActivity::pinchTo(const int x1, const int y1, const int x2, const int y2) {
  pinchSeenMs = millis();
  // The contact belongs to the viewer from here on: it must not end as a tap, a drag or a global two-finger gesture.
  if (!pinching) mappedInput.suppressCurrentTouchContact();

  // The panel is slower than the fingers: skip positions until the previous frame is done.
  RenderLock lock(*this, RenderLock::Mode::Try);
  if (!lock.ownsLock() || loadedPercent == 0) return;

  const int centerX = (x1 + x2) / 2;
  const int centerY = (y1 + y2) / 2;
  const int distance = static_cast<int>(std::hypot(x2 - x1, y2 - y1));
  if (!pinchTracking) {
    if (!pinching) {
      previewPercent = loadedPercent;
      previewX = originX;
      previewY = originY;
      touching = false;
      dragging = false;
      pinching = true;
    }
    // Also after a finger was lost for a moment: carry on from the size on screen.
    pinchTracking = true;
    pinchStart = {distance, previewPercent, centerX, centerY, previewX, previewY};
    return;
  }

  const int percent =
      ImageZoomGeometry::pinchPercent(pinchStart.percent, pinchStart.distance, distance, MAX_ZOOM_PERCENT);
  const ImageZoomGeometry::Size startSize = ImageZoomGeometry::scaled(fitSize, pinchStart.percent);
  const ImageZoomGeometry::Size newSize = ImageZoomGeometry::scaled(fitSize, percent);
  const int newX = ImageZoomGeometry::pinchOrigin(pinchStart.originX, startSize.width, pinchStart.centerX,
                                                  newSize.width, centerX, renderer.getScreenWidth());
  const int newY = ImageZoomGeometry::pinchOrigin(pinchStart.originY, startSize.height, pinchStart.centerY,
                                                  newSize.height, centerY, renderer.getScreenHeight());
  if (percent == previewPercent && newX == previewX && newY == previewY) {
    if (settle.exchange(false)) requestUpdate();
    return;
  }
  previewPercent = percent;
  previewX = newX;
  previewY = newY;
  requestUpdate();
}

// Records where this frame draws the image and tells whether that is far from the frame before.
bool ImageZoomActivity::movedFar(const int x, const int y, const int percent) {
  const bool far = std::abs(x - shownX) >= QUICK_PAN_PX || std::abs(y - shownY) >= QUICK_PAN_PX ||
                   std::abs(percent - shownPercent) >= QUICK_ZOOM_PERCENT;
  shownX = x;
  shownY = y;
  shownPercent = percent;
  return far;
}

void ImageZoomActivity::endPinch() {
  RenderLock lock(*this);
  pinching = false;
  pinchTracking = false;
  // Just above full screen is full screen: the next tap must zoom in, not close the viewer.
  const int percent = previewPercent < 100 + MIN_ZOOM_CHANGE_PERCENT ? 100 : previewPercent;
  if (std::abs(percent - loadedPercent) >= MIN_ZOOM_CHANGE_PERCENT) {
    zoomPercent = percent;
    originChosen = true;
    originX = previewX;
    originY = previewY;
  } else {
    originX = ImageZoomGeometry::clampOrigin(previewX, size.width, renderer.getScreenWidth());
    originY = ImageZoomGeometry::clampOrigin(previewY, size.height, renderer.getScreenHeight());
  }
  requestUpdate();  // replace the preview with the image at its new size
}

bool ImageZoomActivity::loadZoom() {
  // After a pinch the preview is on screen and stays there while the image is decoded.
  if (!originChosen) GUI.drawPopup(renderer, tr(STR_LOADING));

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  if (fitSize.width == 0) {
    ImageDimensions source{};
    if (!image.getSourceDimensions(source)) return false;
    fitSize = ImageZoomGeometry::fit({source.width, source.height}, {screenWidth, screenHeight});
    if (fitSize.width == 0) return false;
  }

  const ImageZoomGeometry::Size newSize = ImageZoomGeometry::scaled(fitSize, zoomPercent);
  const size_t bytes = static_cast<size_t>((newSize.width + 3) / 4) * newSize.height;
  pixels.reset();
  pixels = psramHeapAvailable() ? makePsramByteBufferNoThrow(bytes) : makeHeapByteBufferNoThrow(bytes);
  if (!pixels && zoomPercent > TAP_ZOOM_PERCENT) {
    // The old image is already freed, so step down to the zoom a tap gives instead of closing the viewer.
    LOG_ERR("ZOOM", "OOM: %u bytes at %d%%; using %d%%", static_cast<unsigned>(bytes), zoomPercent, TAP_ZOOM_PERCENT);
    zoomPercent = TAP_ZOOM_PERCENT;
    return loadZoom();
  }
  if (!pixels) {
    LOG_ERR("ZOOM", "OOM: %u bytes for %dx%d", static_cast<unsigned>(bytes), newSize.width, newSize.height);
    return false;
  }
  memset(pixels.get(), 0xFF, bytes);
  if (!image.decodePixels(renderer, newSize.width, newSize.height, pixels.get())) {
    LOG_ERR("ZOOM", "Decode failed: %s at %dx%d", image.getImagePath().c_str(), newSize.width, newSize.height);
    return false;
  }

  if (originChosen) {
    originX = ImageZoomGeometry::clampOrigin(originX, newSize.width, screenWidth);
    originY = ImageZoomGeometry::clampOrigin(originY, newSize.height, screenHeight);
    originChosen = false;
  } else {
    originX = ImageZoomGeometry::zoomOrigin(originX, size.width, newSize.width, screenWidth, tapX);
    originY = ImageZoomGeometry::zoomOrigin(originY, size.height, newSize.height, screenHeight, tapY);
  }
  size = newSize;
  loadedPercent = zoomPercent;
  panelImage.reset();
  if (zoomPercent > 100 && !buildPanelImage()) LOG_ERR("ZOOM", "No drag image; drawing every frame instead");
  return true;
}

bool ImageZoomActivity::buildPanelImage() {
  const ImageZoomGeometry::Size panel{renderer.getDisplayWidth(), renderer.getDisplayHeight()};
  const int rotation = renderer.getOrientation();
  panelImageSize = ImageZoomGeometry::panelPlacement(rotation, size, 0, 0, panel).size;
  const int stride = (panelImageSize.width + 7) / 8;
  const size_t bytes = static_cast<size_t>(stride) * panelImageSize.height;
  panelImage = psramHeapAvailable() ? makePsramByteBufferNoThrow(bytes) : makeHeapByteBufferNoThrow(bytes);
  if (!panelImage) return false;

  // Draw the image one screen at a time with the ordinary dithered path and keep each screen. Steps of whole dither
  // patterns (16 px) keep the pattern continuous across the seams.
  const int stepX = renderer.getScreenWidth() & ~15;
  const int stepY = renderer.getScreenHeight() & ~15;
  renderer.setRenderMode(GfxRenderer::BW);
  for (int top = 0; top < size.height; top += stepY) {
    for (int left = 0; left < size.width; left += stepX) {
      renderer.clearScreen();
      ImageBlock::drawPixels(renderer, pixels.get(), size.width, size.height, -left, -top, false);
      renderer.preserveImagePolarity(-left, -top, size.width, size.height);
      const auto at = ImageZoomGeometry::panelPlacement(rotation, size, -left, -top, panel);
      ImageZoomGeometry::blitBits(panelImage.get(), stride, panelImageSize, renderer.getFrameBuffer(),
                                  renderer.getDisplayWidthBytes(), panel, -at.x, -at.y);
    }
  }
  return true;
}

void ImageZoomActivity::render(RenderLock&&) {
  if (failed) return;
  // One reading for the whole frame: the main loop sets the flags without the lock.
  const bool drag = dragging;
  const bool pinch = pinching;
  if (!drag && !pinch && inMotion) {
    display.endMotion();
    inMotion = false;
  }
  if (loadedPercent != zoomPercent && !loadZoom()) {
    failed = true;
    return;
  }

  const ImageZoomGeometry::Size panel{renderer.getDisplayWidth(), renderer.getDisplayHeight()};
  if (pinch) {
    // Stretch the dithered copy to the size the fingers ask for. It is rough; the image is decoded at that size
    // when the fingers lift. Without the copy there is no preview, and the pinch still applies.
    if (!panelImage && !buildPanelImage()) return;
    renderer.setRenderMode(GfxRenderer::BW);
    renderer.clearScreen();
    const auto at = ImageZoomGeometry::panelPlacement(
        renderer.getOrientation(), ImageZoomGeometry::scaled(fitSize, previewPercent), previewX, previewY, panel);
    ImageZoomGeometry::scaleBits(renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), panel, panelImage.get(),
                                 (panelImageSize.width + 7) / 8, panelImageSize, at);
    const bool quick = movedFar(previewX, previewY, previewPercent);
    if (display.displayMotionFrame(renderer.getFrameBuffer(), quick)) {
      inMotion = true;
      settle = quick;
      return;
    }
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return;
  }

  if (!drag) movedFar(originX, originY, loadedPercent);
  const auto drawFrame = [this](const bool grayscale, bool) {
    ImageBlock::drawPixels(renderer, pixels.get(), size.width, size.height, originX, originY, grayscale);
    if (renderer.getRenderMode() == GfxRenderer::BW) {
      renderer.preserveImagePolarity(originX, originY, size.width, size.height);
    }
    return true;
  };
  if (SETTINGS.imageGrayscale && !drag) {
    renderImageViewerGrayscale(renderer, drawFrame);
    return;
  }
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.clearScreen();
  if (drag && panelImage) {
    const auto at = ImageZoomGeometry::panelPlacement(renderer.getOrientation(), size, originX, originY, panel);
    ImageZoomGeometry::blitBits(renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), panel, panelImage.get(),
                                (panelImageSize.width + 7) / 8, panelImageSize, at.x, at.y);
    const bool quick = movedFar(originX, originY, loadedPercent);
    if (display.displayMotionFrame(renderer.getFrameBuffer(), quick)) {
      inMotion = true;
      settle = quick;
      return;
    }
  } else {
    drawFrame(false, true);
  }
  // The frame before a drag left panel memory matching the screen, so drag frames skip the resync.
  if (!drag) renderer.cleanupGrayscaleWithFrameBuffer();
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
#endif
