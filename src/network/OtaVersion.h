#pragma once

#include <cstdio>
#include <cstring>

namespace ota_version {

namespace detail {

// Parse major.minor.patch. Released firmware from the old nightly workflow
// reported the release run number glued to the base version (e.g. tag 1.0.25
// built as "1.0.252.1.0" because "1.0.25" was substituted for the "version = "
// prefix of "2.1.0"). Treat those as the release number they actually were so
// devices already running them can still find updates.
inline bool parseVersion(const char* value, int& major, int& minor, int& patch, int& end) {
  end = 0;
  if (!value || std::sscanf(value, "%d.%d.%d%n", &major, &minor, &patch, &end) != 3) return false;
  if (major == 1 && minor == 0 && patch >= 12 && patch % 10 == 2 && std::strcmp(value + end, ".1.0") == 0) {
    patch /= 10;
  }
  return true;
}

}  // namespace detail

// Returns true when `candidate` is strictly newer than `current` under SemVer
// precedence for major.minor.patch and pre-release vs stable (a.b.c-d < a.b.c).
// Build metadata (`+...`, e.g. `2.1.0+slim`) does not affect precedence.
inline bool isNewerThan(const char* candidate, const char* current) {
  if (!candidate || !current || std::strcmp(candidate, current) == 0) return false;

  int candMajor = 0, candMinor = 0, candPatch = 0, candEnd = 0;
  int curMajor = 0, curMinor = 0, curPatch = 0, curEnd = 0;
  if (!detail::parseVersion(candidate, candMajor, candMinor, candPatch, candEnd)) return false;
  if (!detail::parseVersion(current, curMajor, curMinor, curPatch, curEnd)) return false;

  if (candMajor != curMajor) return candMajor > curMajor;
  if (candMinor != curMinor) return candMinor > curMinor;
  if (candPatch != curPatch) return candPatch > curPatch;

  const auto hasPrerelease = [](const char* suffix) {
    return suffix[0] == '-' && suffix[1] != '\0' && suffix[1] != '+';
  };
  return hasPrerelease(current + curEnd) && !hasPrerelease(candidate + candEnd);
}

}  // namespace ota_version
