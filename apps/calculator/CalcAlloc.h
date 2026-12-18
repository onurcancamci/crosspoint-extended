#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace calc {

// Allocates an aligned block from PSRAM on PSRAM-capable boards, or from
// internal RAM with headroom on non-PSRAM boards. Returns null on failure.
void* calcAllocateAligned(size_t bytes, size_t alignment);
void calcFreeAligned(void* pointer);

// Owning, fixed-size, fallible array for calculator workspaces and scratch.
// Non-copyable; movable so arena slots can be compacted.
template <typename T>
class CalcArray {
 public:
  CalcArray() = default;
  ~CalcArray() { release(); }

  CalcArray(CalcArray&& other) noexcept { *this = std::move(other); }
  CalcArray& operator=(CalcArray&& other) noexcept {
    if (this != &other) {
      release();
      data_ = other.data_;
      count_ = other.count_;
      other.data_ = nullptr;
      other.count_ = 0;
    }
    return *this;
  }
  CalcArray(const CalcArray&) = delete;
  CalcArray& operator=(const CalcArray&) = delete;

  bool allocate(const size_t count) {
    release();
    if (count == 0) return true;
    if (count > static_cast<size_t>(-1) / sizeof(T)) return false;
    void* pointer = calcAllocateAligned(count * sizeof(T), alignof(T) < sizeof(void*) ? sizeof(void*) : alignof(T));
    if (pointer == nullptr) return false;
    T* typed = static_cast<T*>(pointer);
    for (size_t i = 0; i < count; ++i) new (typed + i) T();
    data_ = typed;
    count_ = count;
    return true;
  }

  void release() {
    if (data_ != nullptr) {
      if constexpr (!std::is_trivially_destructible<T>::value) {
        for (size_t i = count_; i > 0; --i) data_[i - 1].~T();
      }
      calcFreeAligned(data_);
    }
    data_ = nullptr;
    count_ = 0;
  }

  T* data() { return data_; }
  const T* data() const { return data_; }
  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }

 private:
  T* data_ = nullptr;
  size_t count_ = 0;
};

}  // namespace calc
