#pragma once

#include "hrd/Inputs.h"
#include "hrd/SemanticAnalyzer/Module.h"
#include "hrd/compiler/LibInfo.h"
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

namespace fs = std::filesystem;

struct PackageWriteInput {
  PackageConfig package;

  fs::path objectPath;
  fs::path metaPath;
  fs::path mirPath;

  fs::path outputPath;

  std::unordered_map<Module *, LibInfo> &libInfos;
  std::unordered_set<Module *> &usedLibs;
};

class PackageWriter {
public:
  bool write(PackageWriteInput &input);

private:
  bool validateInput(const PackageWriteInput &input) const;

  bool writeManifest(const PackageConfig &package, const fs::path &path) const;
};