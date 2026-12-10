#pragma once

#include <cstdio>
#include <filesystem>

namespace hrd {
// LLVM and command-line text use UTF-8; native file APIs use filesystem::path.
inline std::string pathUtf8(const std::filesystem::path &path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

inline std::FILE *openFile(const std::filesystem::path &path, bool write) {
#ifdef _WIN32
  return _wfopen(path.c_str(), write ? L"w+b" : L"rb");
#else
  return std::fopen(path.c_str(), write ? "w+b" : "rb");
#endif
}
} // namespace hrd
