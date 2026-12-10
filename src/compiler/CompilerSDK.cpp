#include "hrd/compiler/CompilerSDK.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

#include <llvm/Support/JSON.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/TargetParser/Triple.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

namespace {

std::optional<fs::path> getExecutablePath() {

#if defined(_WIN32)

  std::wstring buffer(260, L'\0');

  while (true) {
    DWORD length = GetModuleFileNameW(
        nullptr,
        buffer.data(),
        static_cast<DWORD>(buffer.size()));

    if (length == 0) {
      return std::nullopt;
    }

    if (length < buffer.size()) {
      buffer.resize(length);
      return fs::path(buffer);
    }

    if (buffer.size() >= 32768) {
      return std::nullopt;
    }

    buffer.resize(buffer.size() * 2);
  }

#elif defined(__linux__)

  std::error_code ec;

  fs::path path = fs::read_symlink("/proc/self/exe", ec);

  if (ec) {
    return std::nullopt;
  }

  return path;

#elif defined(__APPLE__)

  uint32_t size = 0;

  _NSGetExecutablePath(nullptr, &size);

  std::string buffer(size, '\0');

  if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
    return std::nullopt;
  }

  std::error_code ec;
  fs::path path = fs::canonical(fs::path(buffer.c_str()), ec);

  if (ec) {
    return std::nullopt;
  }

  return path;

#else
#error "SDK executable path detection is not implemented for this platform"
#endif
}

} // namespace

std::optional<SDKPaths> SDKLocator::locate() {

  auto executable = getExecutablePath();

  if (!executable.has_value()) {
    std::cerr << "error: failed to locate hrd executable\n";
    return std::nullopt;
  }

  // <prefix>/bin/hrd
  const fs::path binDir = executable->parent_path();

  // <prefix>
  const fs::path root = binDir.parent_path();

  const fs::path manifest = root / "share" / "hwarangdo" / "sdk.json";

  if (!fs::exists(manifest)) {
    std::cerr << "error: HwarangDo SDK manifest was not found\n"
              << "path: " << manifest << '\n';

    return std::nullopt;
  }

  std::ifstream file(manifest);

  if (!file) {
    std::cerr << "error: failed to open HwarangDo SDK manifest\n";

    return std::nullopt;
  }

  std::stringstream buffer;
  buffer << file.rdbuf();

  auto parsed = llvm::json::parse(buffer.str());

  if (!parsed) {
    std::cerr << "error: invalid HwarangDo SDK manifest\n";

    return std::nullopt;
  }

  auto *object = parsed->getAsObject();

  if (!object) {
    std::cerr << "error: invalid HwarangDo SDK manifest root\n";

    return std::nullopt;
  }

  auto target = object->getString("target");
  auto runtimeLibrary = object->getString("runtimeLibrary");
  auto *paths = object->getObject("paths");

  if (!target || !runtimeLibrary || !paths) {
    std::cerr << "error: incomplete HwarangDo SDK manifest\n";
    return std::nullopt;
  }

  auto runtimePath = paths->getString("runtime");
  auto includePath = paths->getString("include");

  if (!runtimePath || !includePath) {
    std::cerr << "error: incomplete HwarangDo SDK paths\n";
    return std::nullopt;
  }
  SDKPaths sdk;

  sdk.root = root;
  sdk.manifest = manifest;
  sdk.target = target->str();

  const llvm::Triple sdkTarget(sdk.target);
  const llvm::Triple host(llvm::sys::getDefaultTargetTriple());
  const bool sameOS = sdkTarget.getOS() == host.getOS() ||
                      (sdkTarget.isOSDarwin() && host.isOSDarwin());
  if (!sameOS || sdkTarget.getArch() != host.getArch() ||
      sdkTarget.getEnvironment() != host.getEnvironment()) {
    std::cerr << "error: SDK target does not match compiler host ABI: "
              << sdk.target << '\n';
    return std::nullopt;
  }
  sdk.runtime = root / fs::u8path(runtimePath->str()) / fs::u8path(runtimeLibrary->str());
  sdk.include = root / fs::u8path(includePath->str());
  if (!fs::exists(sdk.runtime)) {
    std::cerr << "error: HwarangDo runtime library was not found\n"
              << "path: " << sdk.runtime << '\n';

    return std::nullopt;
  }

  return sdk;
}