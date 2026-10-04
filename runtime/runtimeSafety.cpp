#include "hrd_runtime.h"
#include <cstdint>
#include <string>

extern "C" [[noreturn]]
void hrd_array_bounds_error(int64_t index, uint64_t length) {
  std::string message =
      "array index out of bounds (index: " +
      std::to_string(static_cast<long long>(index)) +
      ", length: " + std::to_string(static_cast<unsigned long long>(length)) +
      ")";

  hrd_runtime_error(message.c_str());
}