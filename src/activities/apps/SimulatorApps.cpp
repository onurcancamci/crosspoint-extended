#include "SimulatorApps.h"

#include <cstring>

#ifdef SIMULATOR
extern "C" {
extern const cp_app_metadata_t sim_tally_metadata;
int sim_tally_entry(void);
extern const cp_app_metadata_t sim_calculator_metadata;
int sim_calculator_entry(void);
extern const cp_app_metadata_t sim_backgammon_metadata;
int sim_backgammon_entry(void);
extern const cp_app_metadata_t sim_chess_metadata;
int sim_chess_entry(void);
extern const cp_app_metadata_t sim_sudoku_metadata;
int sim_sudoku_entry(void);
extern const cp_app_metadata_t sim_poker_metadata;
int sim_poker_entry(void);
extern const cp_app_metadata_t sim_reading_stats_metadata;
int sim_reading_stats_entry(void);
}

namespace {

const appruntime::SimulatorApp kSimulatorApps[] = {
    {&sim_tally_metadata, &sim_tally_entry},
    {&sim_calculator_metadata, &sim_calculator_entry},
    {&sim_backgammon_metadata, &sim_backgammon_entry},
    {&sim_chess_metadata, &sim_chess_entry},
    {&sim_sudoku_metadata, &sim_sudoku_entry},
    {&sim_poker_metadata, &sim_poker_entry},
    {&sim_reading_stats_metadata, &sim_reading_stats_entry},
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
