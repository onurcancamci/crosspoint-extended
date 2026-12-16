#include "SimulatorApps.h"

#include <cstring>

#ifdef SIMULATOR
extern "C" {
extern const cp_app_metadata_t sim_tally_metadata;
int sim_tally_entry(void);
}

namespace {

const appruntime::SimulatorApp kSimulatorApps[] = {
    {&sim_tally_metadata, &sim_tally_entry},
};

}  // namespace

namespace appruntime {

const SimulatorApp* findSimulatorApp(const char* id) {
  if (id == nullptr) return nullptr;
  for (const auto& app : kSimulatorApps) {
    if (app.metadata != nullptr && std::strcmp(app.metadata->id, id) == 0) return &app;
  }
  return nullptr;
}

}  // namespace appruntime
#else
namespace appruntime {

const SimulatorApp* findSimulatorApp(const char* id) {
  (void)id;
  return nullptr;
}

}  // namespace appruntime
#endif
