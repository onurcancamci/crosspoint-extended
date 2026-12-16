#pragma once

#include <AppElf.h>

#include <cstdint>

class GfxRenderer;
class MappedInputManager;

namespace appruntime {

void hostApiBegin(GfxRenderer& renderer, MappedInputManager& input, const char* appId);
void hostApiEnd();
void hostApiRequestExit(int32_t code);
bool hostApiExitRequested();
int32_t hostApiExitCode();

AppMemory hostMemoryCallbacks();

// True once after a device reset that interrupted a running app.
bool consumeInterruptedAppRun();
void markAppRunning(bool running);

}  // namespace appruntime
