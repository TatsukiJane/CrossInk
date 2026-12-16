#pragma once

// Keeps a bad firmware update from stranding the reader.
//
// A new image runs on trial until the main loop has run for a while, the renderer is free and the user has pressed or
// touched something. If it crashes, freezes or is reset before that, the next boot returns to the previous image in the
// other OTA slot. Holding Power for 15 seconds restarts a reader whose main loop is frozen.
//
// Limit: a crash before setup() is only caught when the installed bootloader supports rollback.
namespace boot_guard {

#ifdef SIMULATOR
inline void begin() {}
inline void loopTick() {}
inline void noteUserInput() {}
inline void confirmBeforeRestart() {}
inline void stopFrozenLoopCheck() {}
#else
// Call first in setup(), right after the power rails are held.
void begin();
// Call at the top of every main-loop pass.
void loopTick();
void noteUserInput();
// Call before a deliberate sleep or restart, so it is not mistaken for a failed start.
void confirmBeforeRestart();
// Call right before deep sleep, which waits for Power to be released: a button stuck down must not restart the reader.
void stopFrozenLoopCheck();
#endif

}  // namespace boot_guard
