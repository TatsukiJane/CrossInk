#include "ImageZoomActivity.h"

#if CROSSINK_APP_CAP_TOUCH
#include <Epub/converters/ImageToFramebufferDecoder.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <Logging.h>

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
  return level > 0 && (mappedInput.isScreenTouchHeld(x, y) || mappedInput.wasScreenTouchReleased());
}

void ImageZoomActivity::loop() {
  if (failed) {
    finish();
    return;
  }

  // Only the main loop changes level, so reading it here needs no lock.
  const bool zoomed = level > 0;
  // At full-screen size a left-edge swipe is Back; in a zoomed image it is a pan.
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) && !(zoomed && mappedInput.wasLeftEdgeGesture())) {
    finish();
    return;
  }

  int x = 0;
  int y = 0;
  if (!dragging && mappedInput.wasScreenTapped(x, y)) {
    touching = false;
    if (level == MAX_LEVEL) {
      finish();
      return;
    }
    {
      RenderLock lock(*this);
      tapX = x;
      tapY = y;
      ++level;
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
    if (lock.ownsLock()) panTo(x, y);
    return;
  }

  touching = false;
  if (!dragging) return;
  RenderLock lock(*this);
  panTo(touchX, touchY);
  dragging = false;
  requestUpdate();  // replace the last black-and-white frame with grayscale
}

void ImageZoomActivity::panTo(const int x, const int y) {
  const int newX = ImageZoomGeometry::clampOrigin(originX + x - pannedToX, size.width, renderer.getScreenWidth());
  const int newY = ImageZoomGeometry::clampOrigin(originY + y - pannedToY, size.height, renderer.getScreenHeight());
  pannedToX = x;
  pannedToY = y;
  if (newX == originX && newY == originY) return;
  originX = newX;
  originY = newY;
  requestUpdate();
}

bool ImageZoomActivity::loadLevel() {
  GUI.drawPopup(renderer, tr(STR_LOADING));

  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();
  if (fitSize.width == 0) {
    ImageDimensions source{};
    if (!image.getSourceDimensions(source)) return false;
    fitSize = ImageZoomGeometry::fit({source.width, source.height}, {screenWidth, screenHeight});
    if (fitSize.width == 0) return false;
  }

  const ImageZoomGeometry::Size newSize = level == 0 ? fitSize : ImageZoomGeometry::zoomed(fitSize);
  const size_t bytes = static_cast<size_t>((newSize.width + 3) / 4) * newSize.height;
  pixels.reset();
  pixels = psramHeapAvailable() ? makePsramByteBufferNoThrow(bytes) : makeHeapByteBufferNoThrow(bytes);
  if (!pixels) {
    LOG_ERR("ZOOM", "OOM: %u bytes for %dx%d", static_cast<unsigned>(bytes), newSize.width, newSize.height);
    return false;
  }
  memset(pixels.get(), 0xFF, bytes);
  if (!image.decodePixels(renderer, newSize.width, newSize.height, pixels.get())) {
    LOG_ERR("ZOOM", "Decode failed: %s at %dx%d", image.getImagePath().c_str(), newSize.width, newSize.height);
    return false;
  }

  originX = ImageZoomGeometry::zoomOrigin(originX, size.width, newSize.width, screenWidth, tapX);
  originY = ImageZoomGeometry::zoomOrigin(originY, size.height, newSize.height, screenHeight, tapY);
  size = newSize;
  loadedLevel = level;
  panelImage.reset();
  if (level > 0 && !buildPanelImage()) LOG_ERR("ZOOM", "No drag image; drawing every frame instead");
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
  if (loadedLevel != level && !loadLevel()) {
    failed = true;
    return;
  }

  // One reading for the whole frame: the main loop sets the flag without the lock when a drag starts.
  const bool drag = dragging;
  if (!drag && inMotion) {
    display.endMotion();
    inMotion = false;
  }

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
    const ImageZoomGeometry::Size panel{renderer.getDisplayWidth(), renderer.getDisplayHeight()};
    const auto at = ImageZoomGeometry::panelPlacement(renderer.getOrientation(), size, originX, originY, panel);
    ImageZoomGeometry::blitBits(renderer.getFrameBuffer(), renderer.getDisplayWidthBytes(), panel, panelImage.get(),
                                (panelImageSize.width + 7) / 8, panelImageSize, at.x, at.y);
    if (display.displayMotionFrame(renderer.getFrameBuffer())) {
      inMotion = true;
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
