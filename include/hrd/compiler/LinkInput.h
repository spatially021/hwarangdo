#pragma once

#include <filesystem>
#include <vector>
#include <string>

struct LinkInput {
  std::filesystem::path input;
  std::filesystem::path output;

  std::filesystem::path runtime;
  std::string target;

  std::vector<std::filesystem::path> libraries;
  std::vector<std::filesystem::path> natives;
};