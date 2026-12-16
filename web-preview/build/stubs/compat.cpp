// Emscripten declares settimeofday() but does not provide an implementation.
// The simulator firmware uses it only to restore a persisted clock floor; the
// browser has no authority to set the host clock, so report EPERM like a
// sandboxed native process does.

#include <sys/time.h>

#include <cerrno>

extern "C" int settimeofday(const struct timeval*, const struct timezone*) {
  errno = EPERM;
  return -1;
}
