#include "BootGuard.h"

#ifndef SIMULATOR
#include <Arduino.h>
#include <BoardConfig.h>
#include <Logging.h>
#include <driver/gpio.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <nvs.h>

#include <atomic>

#include "BootGuardPolicy.h"
#include "activities/RenderLock.h"

// Arduino otherwise confirms a new image before setup() runs, which leaves nothing to roll back.
extern "C" bool verifyRollbackLater() { return true; }

namespace boot_guard {
namespace {

constexpr char NVS_NAMESPACE[] = "bootguard";
constexpr char NVS_TRIAL_KEY[] = "trial";

bool onTrial = false;
bool inputSeen = false;
uint32_t firstLoopAt = 0;
std::atomic<uint32_t> lastLoopAt{0};
FrozenLoopEscape escape;  // timer task only
esp_timer_handle_t escapeTimer = nullptr;

uint32_t readTrialSeq() {
  nvs_handle_t handle;
  if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) return 0;
  uint32_t seq = 0;
  nvs_get_u32(handle, NVS_TRIAL_KEY, &seq);
  nvs_close(handle);
  return seq;
}

void saveTrialSeq(const uint32_t seq) {
  nvs_handle_t handle;
  if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
    LOG_ERR("GUARD", "Cannot open the trial record");
    return;
  }
  if (nvs_set_u32(handle, NVS_TRIAL_KEY, seq) != ESP_OK || nvs_commit(handle) != ESP_OK) {
    LOG_ERR("GUARD", "Cannot save the trial record");
  }
  nvs_close(handle);
}

void rollBack() {
  const esp_partition_t* previous = esp_ota_get_next_update_partition(nullptr);
  uint8_t magic = 0;
  if (!previous || previous == esp_ota_get_running_partition() ||
      esp_partition_read(previous, 0, &magic, sizeof(magic)) != ESP_OK || magic != 0xE9) {
    LOG_ERR("GUARD", "No previous firmware to return to");
    return;
  }
  LOG_ERR("GUARD", "New firmware failed to start, returning to %s", previous->label);
  if (ota_boot::switchTo(previous)) ESP.restart();
}

void confirm() {
  onTrial = false;  // one attempt per boot: never rewrite flash on every loop pass
  // If marking the image valid fails, the cleared record still makes the next boot a new trial, not a rollback.
  saveTrialSeq(0);
  const esp_err_t result = esp_ota_mark_app_valid_cancel_rollback();
  if (result != ESP_OK) {
    LOG_ERR("GUARD", "Cannot confirm firmware: %d", static_cast<int>(result));
    return;
  }
  LOG_INF("GUARD", "Firmware confirmed");
}

void checkFrozenLoop(void*) {
  const auto& input = BoardConfig::ACTIVE.input;
  const bool held = gpio_get_level(static_cast<gpio_num_t>(input.power)) == (input.powerActiveHigh ? 1 : 0);
  // Read the loop time first: a pass that lands in between must not underflow the difference.
  const uint32_t loopAt = lastLoopAt.load(std::memory_order_relaxed);
  // The panic path needs no locks, unlike an orderly restart, and leaves a crash report.
  if (escape.update(millis(), loopAt, held)) esp_system_abort("Main loop frozen, Power held");
}

}  // namespace

void begin() {
  ota_boot::SelectEntry entry{};
  if (ota_boot::readActiveEntry(entry) && ota_boot::selects(entry, esp_ota_get_running_partition())) {
    const bool woke = esp_reset_reason() == ESP_RST_DEEPSLEEP;
    switch (bootAction(entry.ota_state, entry.ota_seq, readTrialSeq(), woke)) {
      case BootAction::RollBack:
        rollBack();
        break;
      case BootAction::Trial:
        saveTrialSeq(entry.ota_seq);
        onTrial = true;
        break;
      case BootAction::Normal:
        break;
    }
  }

  const auto& input = BoardConfig::ACTIVE.input;
  if (input.power < 0) return;
  // Same setup as InputManager, which runs later. An unconfigured pin reads LOW, as if an active-low button were held.
  pinMode(input.power, input.powerActiveHigh ? INPUT_PULLDOWN : INPUT_PULLUP);
  const esp_timer_create_args_t args = {.callback = checkFrozenLoop,
                                        .arg = nullptr,
                                        .dispatch_method = ESP_TIMER_TASK,
                                        .name = "bootguard",
                                        .skip_unhandled_events = true};
  if (esp_timer_create(&args, &escapeTimer) != ESP_OK || esp_timer_start_periodic(escapeTimer, 500 * 1000) != ESP_OK) {
    LOG_ERR("GUARD", "Cannot start the frozen-loop check");
  }
}

void loopTick() {
  const uint32_t now = millis();
  lastLoopAt.store(now, std::memory_order_relaxed);
  if (!onTrial) return;
  if (firstLoopAt == 0) firstLoopAt = now;
  if (inputSeen && now - firstLoopAt >= TRIAL_MS && !RenderLock::peek()) confirm();
}

void noteUserInput() { inputSeen = true; }

void confirmBeforeRestart() {
  if (onTrial && inputSeen) confirm();
}

void stopFrozenLoopCheck() {
  if (escapeTimer) esp_timer_stop(escapeTimer);
}

}  // namespace boot_guard
#endif
