#pragma once

#include <AppElf.h>

#include <cstdint>

class GfxRenderer;
class MappedInputManager;

namespace appruntime {

void hostApiBegin(GfxRenderer& renderer, const MappedInputManager& input, const char* appId);
void hostApiEnd();

// Foreground lifecycle driven by AppHostActivity/ActivityManager. Pausing parks
// the app worker before its next host call; stopping asks the app loop to exit
// and parks it if it does not return within the grace window.
void hostApiRequestPause();
void hostApiResume();
void hostApiRequestStop();
bool hostApiWorkerFinishedFlag();
bool hostApiWorkerStoppedFlag();
[[noreturn]] void hostApiWorkerFinished(int32_t code);

// Called once per main-loop frame while the app is foreground. Edge events are
// latched here because the app worker polls asynchronously.
void hostApiCaptureInput(const MappedInputManager& input);

void hostApiRequestExit(int32_t code);
bool hostApiExitRequested();
int32_t hostApiExitCode();

AppMemory hostMemoryCallbacks();

// True once after a device reset that interrupted a running app.
bool consumeInterruptedAppRun();
void markAppRunning(bool running);

}  // namespace appruntime
