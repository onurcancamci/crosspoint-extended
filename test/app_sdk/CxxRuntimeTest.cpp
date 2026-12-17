// Standalone host test for the in-tree C++ headers/runtime compiled with the
// app's freestanding flags and include path (no gtest/system STL headers).
#include <crosspoint_apps/cp_app.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <vector>

static int gFailures = 0;
#define CHECK(condition)             \
  do {                               \
    if (!(condition)) {              \
      std::snprintf(nullptr, 0, ""); \
      ++gFailures;                   \
    }                                \
  } while (0)

namespace {
alignas(16) unsigned char gPool[128 * 1024];
size_t gPoolOffset = 0;
int gPsramCalls = 0;
int gInternalCalls = 0;
int gFreeCalls = 0;
bool gFailPsram = false;
bool gFailInternal = false;
}  // namespace

extern "C" {
void* cp_malloc_psram(uint32_t bytes) {
  ++gPsramCalls;
  if (gFailPsram || bytes == 0) return nullptr;
  gPoolOffset = (gPoolOffset + 15u) & ~static_cast<size_t>(15u);
  if (gPoolOffset + bytes > sizeof(gPool)) return nullptr;
  void* result = gPool + gPoolOffset;
  gPoolOffset += bytes;
  return result;
}
void* cp_malloc_internal(uint32_t bytes) {
  ++gInternalCalls;
  if (gFailInternal || bytes == 0) return nullptr;
  gPoolOffset = (gPoolOffset + 15u) & ~static_cast<size_t>(15u);
  if (gPoolOffset + bytes > sizeof(gPool)) return nullptr;
  void* result = gPool + gPoolOffset;
  gPoolOffset += bytes;
  return result;
}
void cp_free(void*) { ++gFreeCalls; }
void cp_delay_ms(uint32_t) {}
void cp_request_exit(int32_t) {}
void cp_log(uint32_t, const char*, const char*) {}
uint32_t cp_millis(void) { return 0; }
uint64_t cp_uptime_us(void) { return 0; }
void cp_display(uint32_t) {}
void cp_input_poll(cp_input_snapshot_t*) {}
}

static int runTests() {
  gPsramCalls = gInternalCalls = gFreeCalls = 0;
  gFailPsram = gFailInternal = false;

  int* single = new int(7);
  CHECK(single != nullptr && *single == 7);
  CHECK(gPsramCalls == 1);
  delete single;
  CHECK(gFreeCalls == 1);

  gPsramCalls = gInternalCalls = 0;
  gFailPsram = true;
  char* fallback = new char[32];
  CHECK(fallback != nullptr);
  CHECK(gPsramCalls == 1);
  CHECK(gInternalCalls == 1);
  delete[] fallback;
  gFailPsram = false;

  gFailPsram = true;
  gFailInternal = true;
  int* failed = new (std::nothrow) int(9);
  CHECK(failed == nullptr);
  gFailPsram = false;
  gFailInternal = false;

  std::string text("hello");
  CHECK(text.size() == 5 && text == "hello");
  text += " world";
  CHECK(text == "hello world");
  CHECK(text.find('w') == 6);
  CHECK(text.rfind('l') == 9);
  CHECK(text.substr(6, 5) == "world");
  std::string joined = text + "!";
  CHECK(joined.size() == 12 && joined.back() == '!');
  joined.pop_back();
  CHECK(joined == text);
  for (int i = 0; i < 64; ++i) text.push_back('a');
  CHECK(text.size() == 75);
  std::string moved(std::move(text));
  CHECK(moved.size() == 75);
  CHECK(text.empty());

  std::vector<int> values;
  for (int i : {5, 1, 4, 2, 3}) values.push_back(i);
  std::sort(values.begin(), values.end());
  CHECK(values.size() == 5 && values.front() == 1 && values.back() == 5);
  values.erase(values.begin());
  CHECK(values.size() == 4 && values.front() == 2);
  values.resize(6, 9);
  CHECK(values.size() == 6 && values.back() == 9);

  std::vector<std::string> names;
  names.push_back("alpha");
  names.push_back(std::string("beta"));
  CHECK(names.size() == 2 && names[1] == "beta");
  names.clear();
  CHECK(names.empty());

  std::unique_ptr<int> owned(new int(11));
  CHECK(owned && *owned == 11);
  auto made = std::make_unique<int>(13);
  CHECK(made && *made == 13);
  owned.reset();
  CHECK(!owned);

  std::atomic<int> counter{0};
  CHECK(counter.fetch_add(2) == 0);
  int expected = 2;
  CHECK(counter.compare_exchange_strong(expected, 7));
  CHECK(counter.load() == 7);
  counter.store(1);
  CHECK(counter.exchange(3) == 1);

  CHECK(std::min({4, 2, 8}) == 2);
  CHECK(std::max({4, 2, 8}) == 8);
  CHECK(std::clamp(10, 0, 5) == 5);
  CHECK(std::numeric_limits<int>::digits10 >= 9);
  CHECK(std::numeric_limits<double>::is_specialized);

  char line[64];
  const int written = std::snprintf(line, sizeof(line), "%.3f", 3.14159);
  CHECK(written == 5 && std::strcmp(line, "3.142") == 0);
  const double wave = std::sin(0.0) + std::cos(0.0);
  CHECK(std::fabs(wave - 1.0) < 1e-12);
  return gFailures;
}

int main() { return runTests() == 0 ? 0 : 1; }
