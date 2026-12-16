#include <gtest/gtest.h>

#include "src/activities/reader/ImageZoomGeometry.h"

using namespace ImageZoomGeometry;

TEST(ImageZoomGeometry, FitKeepsAspectRatioAndEnlargesSmallImages) {
  const Size wide = fit({2000, 1000}, {480, 800});
  EXPECT_EQ(wide.width, 480);
  EXPECT_EQ(wide.height, 240);
  const Size tall = fit({100, 400}, {480, 800});
  EXPECT_EQ(tall.width, 200);
  EXPECT_EQ(tall.height, 800);
  const Size line = fit({30000, 1}, {480, 800});
  EXPECT_EQ(line.width, 480);
  EXPECT_EQ(line.height, 1);
  EXPECT_EQ(fit({0, 10}, {480, 800}).width, 0);
}

TEST(ImageZoomGeometry, ClampCentersSmallAndKeepsLargeCoveringScreen) {
  EXPECT_EQ(clampOrigin(-50, 240, 800), 280);
  EXPECT_EQ(clampOrigin(30, 960, 480), 0);
  EXPECT_EQ(clampOrigin(-900, 960, 480), -480);
  EXPECT_EQ(clampOrigin(-100, 960, 480), -100);
}

TEST(ImageZoomGeometry, ZoomKeepsTappedPointUnderFinger) {
  EXPECT_EQ(zoomOrigin(0, 480, 960, 480, 240), -240);
  EXPECT_EQ(zoomOrigin(-240, 960, 1920, 480, 100), -580);
  // Corners, and taps in the margin beside the image, stay within its edges.
  EXPECT_EQ(zoomOrigin(0, 480, 960, 480, 0), 0);
  EXPECT_EQ(zoomOrigin(280, 240, 960, 800, 790), -160);
  EXPECT_EQ(zoomOrigin(0, 0, 240, 800, 0), 280);
}
