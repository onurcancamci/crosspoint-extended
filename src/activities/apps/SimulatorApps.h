#pragma once

#include <AppElf.h>
#include <crosspoint_apps/cp_app.h>

namespace appruntime {

struct SimulatorApp {
  const cp_app_metadata_t* metadata;
  int (*entry)();
};

// Simulator builds compile the bundled apps for the host/wasm target because
// the SD-card app format contains Xtensa machine code. Match by metadata id.
const SimulatorApp* findSimulatorApp(const char* id);

}  // namespace appruntime
