#pragma once

#include <string>
struct LibInfo {
  std::string name;
  std::string developer;
  std::string version;

  bool operator==(const LibInfo &other) const noexcept {
    return name == other.name && developer == other.developer &&
           version == other.version;
  }
};

struct LibInfoHash {
  std::size_t operator()(const LibInfo &info) const noexcept {
    std::size_t seed = 0;

    const std::hash<std::string> hasher;

    seed ^= hasher(info.name) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
    seed ^= hasher(info.developer) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
    seed ^= hasher(info.version) + 0x9e3779b9 + (seed << 6) + (seed >> 2);

    return seed;
  }
};