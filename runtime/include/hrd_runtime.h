#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

using HrdHandle = uint64_t;
using HrdDestroyFn = void (*)(void *);
using HrdOnDestroyFn = void (*)(void *);

struct HrdEntitySlot {
  void *ptr = nullptr;
  HrdOnDestroyFn onDestroy = nullptr;
  HrdDestroyFn destroy = nullptr;

  bool alive = false;
  bool destroyPending = false;
  uint32_t generation = 1;
};

struct HrdString8 {
  uint8_t *data;
  uint64_t len;
  uint64_t cap;
};

struct HrdString16 {
  uint16_t *data;
  uint64_t len;
  uint64_t cap;
};

struct HrdString32 {
  uint32_t *data;
  uint64_t len;
  uint64_t cap;
};

struct HrdWorld {
  bool running = true;
  std::vector<HrdEntitySlot> entities;
  std::vector<uint32_t> freeSlots;
  std::vector<uint32_t> destroyQueue;
};

// -------------------------
// Runtime Diagnostics
// -------------------------

#define HRD_COLOR_RED "\033[31m"
#define HRD_COLOR_YELLOW "\033[33m"
#define HRD_COLOR_MAGENTA "\033[35m"
#define HRD_COLOR_RESET "\033[0m"

[[noreturn]]
inline void hrd_runtime_panic(const char *message) {
  std::fprintf(stderr,
               HRD_COLOR_MAGENTA "HRD runtime panic:" HRD_COLOR_RESET " %s\n",
               message);

  std::abort();
}

[[noreturn]]
inline void hrd_runtime_error(const char *message) {
  std::fprintf(stderr,
               HRD_COLOR_RED "HRD runtime error:" HRD_COLOR_RESET " %s\n",
               message);

  std::exit(EXIT_FAILURE);
}

inline void hrd_runtime_warn(const char *message) {
  std::fprintf(stderr,
               HRD_COLOR_YELLOW "HRD runtime warning:" HRD_COLOR_RESET " %s\n",
               message);
}

extern "C" [[noreturn]] void hrd_array_bounds_error(int64_t index,
                                                    uint64_t length);