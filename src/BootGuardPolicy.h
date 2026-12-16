#pragma once

#include <cstdint>

#include "network/OtaBootSwitch.h"

// Decisions behind BootGuard, kept free of hardware calls so they can be tested on a host.
namespace boot_guard {

enum class BootAction { Normal, Trial, RollBack };

// `trialSeq` is the otadata sequence whose trial already started on an earlier boot, or 0.
// A rollback-capable bootloader reports PENDING_VERIFY on the first boot and never starts the image a second time
// without a confirmation. Other bootloaders leave NEW forever, so a second NEW boot means that the first one failed.
// Waking from deep sleep is not a failure: the firmware was healthy enough to go to sleep.
constexpr BootAction bootAction(const uint32_t imageState, const uint32_t seq, const uint32_t trialSeq,
                                const bool wokeFromSleep) {
  if (imageState == ota_boot::kOtaImgPendingVerify) return BootAction::Trial;
  if (imageState != ota_boot::kOtaImgNew) return BootAction::Normal;
  return seq == trialSeq && !wokeFromSleep ? BootAction::RollBack : BootAction::Trial;
}

constexpr uint32_t TRIAL_MS = 20000;
constexpr uint32_t STALL_MS = 10000;
constexpr uint32_t ESCAPE_HOLD_MS = 15000;

// Power is handled by the main loop, so it is dead when that loop is. Long foreground work also stalls the loop;
// requiring a deliberate hold keeps it from being cut short.
class FrozenLoopEscape {
 public:
  bool update(const uint32_t now, const uint32_t lastLoopAt, const bool powerHeld) {
    if (!powerHeld) {
      holding = false;
      return false;
    }
    if (!holding) {
      holding = true;
      heldSince = now;
    }
    return now - heldSince >= ESCAPE_HOLD_MS && now - lastLoopAt >= STALL_MS;
  }

 private:
  bool holding = false;
  uint32_t heldSince = 0;
};

}  // namespace boot_guard
