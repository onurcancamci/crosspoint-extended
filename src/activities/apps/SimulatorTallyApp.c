// The browser/native simulator cannot execute Xtensa app ELFs. Compile the
// bundled Tally example for the simulator target and expose it under a unique
// symbol name so the simulator app registry can run it from its SD metadata.
#ifdef SIMULATOR

#define cp_app_entry sim_tally_entry
#define cp_app_metadata sim_tally_metadata
#include "../../../apps/tally/tally.c"
#undef cp_app_entry
#undef cp_app_metadata

#endif
