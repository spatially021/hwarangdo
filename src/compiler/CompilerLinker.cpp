#include "hrd/compiler/CompilerLinker.h"
#include "hrd/util/PlatformPath.h"
#include <llvm/Support/Process.h>
#include <llvm/TargetParser/Triple.h>

#include <iostream>

#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/Program.h>

bool CompilerLinker::link(const LinkInput &input) {

  // A Manager-launched compiler must use its pinned LLVM, not a PATH fallback.
  std::string clang;
  if (auto managed = llvm::sys::Process::GetEnv("HRD_CLANGXX")) {
    auto path = std::filesystem::u8path(*managed);
    if (!path.is_absolute() || !std::filesystem::is_regular_file(path)) {
      std::cerr << "error: invalid managed clang++ path\n";
      return false;
    }
    clang = *managed;
  } else if (auto found = llvm::sys::findProgramByName("clang++")) {
    clang = *found;
  } else {
    std::cerr << "error: clang++ was not found\n";
    return false;
  }
  if (input.target.empty()) {
    std::cerr << "error: SDK target is missing\n";
    return false;
  }

  std::error_code ec;

  const auto parent = input.output.parent_path();

  if (!parent.empty()) {
    std::filesystem::create_directories(parent, ec);

    if (ec) {
      std::cerr << "error: failed to create output directory\n"
                << "path: " << parent << '\n';
      return false;
    }
  }

  std::vector<std::string> storage;

  storage.push_back(clang);
  storage.push_back("--target=" + input.target);
  if (llvm::Triple(input.target).isWindowsMSVCEnvironment()) {
    // The supported MSVC SDK is built with the static CRT (/MT).
    storage.push_back("-fms-runtime-lib=static");
  }
  storage.push_back(hrd::pathUtf8(input.input));
  storage.push_back(hrd::pathUtf8(input.runtime));

  for (const auto &library : input.libraries) {
    storage.push_back(hrd::pathUtf8(library));
  }
  for (const auto &natvie : input.natives) {
    storage.push_back(hrd::pathUtf8(natvie));
  }

  storage.push_back("-o");
  storage.push_back(hrd::pathUtf8(input.output));

  llvm::SmallVector<llvm::StringRef, 16> args;
  args.reserve(storage.size());

  for (const auto &arg : storage) {
    args.push_back(arg);
  }

  const int result = llvm::sys::ExecuteAndWait(clang, args);

  if (result != 0) {
    std::cerr << "error: linker failed\n";
    return false;
  }

  return true;
}