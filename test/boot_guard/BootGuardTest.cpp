#include <BootGuardPolicy.h>
#include <gtest/gtest.h>

using namespace boot_guard;

namespace {
constexpr uint32_t VALID = 2;
constexpr uint32_t UNDEFINED = 0xFFFFFFFF;
}  // namespace

TEST(BootGuard, ConfirmedAndCableFlashedImagesAreLeftAlone) {
  EXPECT_EQ(bootAction(VALID, 5, 5, false), BootAction::Normal);
  EXPECT_EQ(bootAction(UNDEFINED, 1, 1, false), BootAction::Normal);
}

TEST(BootGuard, SecondUnconfirmedBootReturnsToPreviousImage) {
  EXPECT_EQ(bootAction(ota_boot::kOtaImgNew, 5, 0, false), BootAction::Trial);
  EXPECT_EQ(bootAction(ota_boot::kOtaImgNew, 5, 5, false), BootAction::RollBack);
  // A later update starts its own trial.
  EXPECT_EQ(bootAction(ota_boot::kOtaImgNew, 6, 5, false), BootAction::Trial);
}

TEST(BootGuard, SleepDuringTrialIsNotAFailure) {
  EXPECT_EQ(bootAction(ota_boot::kOtaImgNew, 5, 5, true), BootAction::Trial);
}

TEST(BootGuard, RollbackCapableBootloaderOwnsTheDecision) {
  EXPECT_EQ(bootAction(ota_boot::kOtaImgPendingVerify, 5, 5, false), BootAction::Trial);
}

TEST(BootGuard, PowerHoldRestartsOnlyAFrozenLoop) {
  FrozenLoopEscape escape;
  // Healthy loop: holding Power forever does nothing.
  for (uint32_t now = 0; now <= 60000; now += 500) EXPECT_FALSE(escape.update(now, now, true));
  EXPECT_FALSE(escape.update(60500, 60000, false));
  // Loop frozen at 60 s. Nothing happens without the hold, or with a short one.
  for (uint32_t now = 61000; now <= 90000; now += 500) EXPECT_FALSE(escape.update(now, 60000, false));
  EXPECT_FALSE(escape.update(90500, 60000, true));
  EXPECT_FALSE(escape.update(105000, 60000, true));
  EXPECT_TRUE(escape.update(105500, 60000, true));
}

TEST(BootGuard, PowerHoldSurvivesMillisWraparound) {
  FrozenLoopEscape escape;
  const uint32_t start = 0xFFFFFFFF - 5000;
  EXPECT_FALSE(escape.update(start, start - 20000, true));
  EXPECT_FALSE(escape.update(start + 14999, start - 20000, true));
  EXPECT_TRUE(escape.update(start + 15000, start - 20000, true));
}
