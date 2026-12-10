# HwarangDo Manager

Java 21 / Gradle application for user-scoped installation, version selection, update, repair and removal of HwarangDo releases. The manager owns LLVM packages; it does not discover or use a system LLVM installation. Only the official release index base address is built in; artifact addresses and SHA-256 digests are read from versioned manifests.

## Build

```sh
./gradlew test build installDist
# Windows: gradlew.bat test build installDist
```

The JVM distribution is in `build/install/hrd-manager/`. Run `bin/hrd-manager` (`bin/hrd-manager.bat` on Windows).

For native deployment, use GraalVM JDK 21 with Native Image and the native compiler prerequisites for the host. Build separately on each target OS/architecture:

```sh
./gradlew nativeCompile
```

On Windows, if Gradle worker class loading fails because the checkout path contains non-ASCII characters, copy the installer source to an ASCII-named temporary build directory or use an ASCII checkout. Recent GraalVM 21 and the matching MSVC Build Tools are required; setting `VSLANG=1033` may help MSVC toolchain detection.

The generated executable is `build/native/nativeCompile/hrd-manager[.exe]`. Native `install`/`update` automatically bootstrap the launcher; the standalone `bootstrap` command can also copy the exact native manager image into the installation's `bin/hrd-manager` and `bin/hrd` entry points. `hrd` dispatches to the active compiler and preserves arguments, exit status, and current working directory. The JVM distribution supports `hrd-manager run ...` without bootstrap. Self-update intentionally returns exit code 2; change both native launcher copies manually with no running manager/compiler process.

## CLI

```text
hrd-manager [--root directory] [--repository URI/] install [version]
hrd-manager update [version]       # new stable or explicitly pinned release; keeps old releases
hrd-manager repair                 # all installed releases, using saved package pins
hrd-manager uninstall [version]    # all releases if omitted; shared packages retained while referenced
hrd-manager status | list | doctor
hrd-manager use <installed-version>
hrd-manager clean                  # garbage and abandoned transaction objects only
hrd-manager run <compiler args...>
hrd-manager bootstrap              # native distribution only
hrd-manager register-path | unregister-path | path
hrd-manager self-update            # explicitly unsupported
```

`HRD_MANAGER_HOME` overrides the default install root. The official repository is `https://raw.githubusercontent.com/spatially021/hwarangdo/release-index/` (built into the manager); `HRD_RELEASE_REPOSITORY` overrides it, and `--repository` takes precedence. `--root` overrides the environment root. Repository configuration is only needed for install and update. Repair uses the saved absolute artifact URI and hash, never re-resolves a release to a newer dependency.

Windows native clients read the original UTF-16 command line through Win32 (rather than the narrow GraalVM arguments), preserving non-ASCII usernames, custom roots and compiler arguments. `scripts/test-native-windows.ps1` verifies the native binary end to end with a Unicode fixture root and computed local hashes.

Native users can opt in to `register-path`: Windows appends exactly `<root>\bin` to current-user Path, Linux appends a managed block to `~/.profile`, macOS to `~/.zprofile`. `unregister-path`/full uninstall remove only the entry/block recorded as added by this manager. Alternative shells can use `path` to configure their own profile. Launch a new login shell after registration. The manager never registers LLVM in persistent PATH; the child compiler process alone prepends managed LLVM's `bin` and receives the managed library path on Unix. These environment/profile edits are separate from package transactions; manually remove edited or orphaned PATH blocks if interrupted during registration.

Uninstalling the active version clears activation; use `use <version>` if another is installed. Full uninstall removes release payloads (including unreferenced LLVMs) and managed PATH entry but retains the ownership marker, state/lock files and any manager/launcher executable. A running Windows executable cannot safely remove itself; after exit, remove these remaining manager files manually if desired. Unknown user files are never enumerated for deletion.

## Release repository protocol (schema 1)

The default official base is the `release-index` branch of `spatially021/hwarangdo`; override it with a trusted HTTPS repository (or `file:` directory URI for offline fixtures). The base URI must end in `/`. The official index links to GitHub Releases assets with absolute URLs. `index.toml` selects a stable version, and `releases/<version>.toml` pins precisely three package records for each platform. A package identity is `(type, version, platform)` and is immutable including its digest, URI, and archive format. A published release must not change its pins.

`index.toml`:

```toml
schema = 1
stable = "<published version>"
```

`releases/<published version>.toml` (schematic placeholders; not a valid deployed manifest):

```toml
schema = 1
version = "<published version>"

[artifacts.linux-x86_64.compiler]
version = "<compiler version>"
url = "<relative artifact URL or HTTPS URL>"
sha256 = "<actual 64-character lowercase SHA-256>"
format = "zip"

[artifacts.linux-x86_64.sdk]
version = "<SDK version>"
url = "<relative artifact URL or HTTPS URL>"
sha256 = "<actual SHA-256>"
format = "tar.gz"

[artifacts.linux-x86_64.llvm]
version = "<LLVM version>"
url = "<relative artifact URL or HTTPS URL>"
sha256 = "<actual SHA-256>"
format = "tar.gz"
```

Platform keys: `windows-x86_64`, `windows-aarch64`, `linux-x86_64`, `linux-aarch64`, `macos-x86_64`, `macos-aarch64`. Publish only combinations actually verified. An HTTPS repository cannot specify a local-file artifact or downgrade to HTTP. HTTPS and operator trust establish the manifest trust boundary; checksums protect artifact content, not a compromised repository. Signed release manifests are future work.

Archives contain **relative prefix contents** directly (no outer directory, no `./`, absolute paths, backslashes, traversal, special devices, symlinks, hardlinks, duplicates or Windows reserved names). Use package-specific archives: compiler contains `bin/hrd[.exe]`; SDK contains `share/hwarangdo/sdk.json`, runtime and `include/hwarangdo/hrd_runtime.h` as installed by CMake; LLVM contains `bin/clang++[.exe]` and required tools/libraries. Unix executables need executable archive modes. Repack official LLVM archives as HRD-owned packages with real files rather than links, verify executable loader paths and include the required Clang resource directory. Avoid overlapping compiler/SDK files. The manager validates SDK JSON target and compiler/SDK/LLVM version pins, runtime path and header. It refuses unrecognized SDK layouts. JUnit fixtures generate local ZIP archives and compute actual digests, without any real release URL.

## Compiler compatibility

* `cmake/Dependencies.cmake` finds LLVM CMake config and links `LLVM`; `cmake/Compiler.cmake` links the compiler against that interface. This does not prove the released binary will find a dynamic LLVM library at runtime. The packager must build against the pinned LLVM, choose static/dynamic linkage and verified loader/rpath layout.
* The launcher sets `HRD_CLANGXX` to the exact managed compiler path and prepends its LLVM `bin` only to the child process PATH. The compiler honors this absolute path without PATH fallback when set; standalone compilers may still find `clang++` via PATH. The SDK manifest target is used for LLVM object generation and Clang linking. MSVC runtime packages use the static CRT. Clang may still require OS linker, CRT, SDK and headers.
* `src/compiler/CompilerSDK.cpp` finds the executable through `GetModuleFileNameW` (Windows), `/proc/self/exe` (Linux), or `_NSGetExecutablePath` (macOS), then loads `<prefix>/share/hwarangdo/sdk.json`. The manager assembles an immutable **combined execution prefix** from separate compiler and SDK package objects. The SDK must match the native architecture and ABI; cross-compilation and incompatible MSVC/GNU SDKs are not supported.
* Windows CRT/SDK MSVC vs GNU, Linux libc and target system libraries, and macOS SDK/system libraries and availability/licensing remain release prerequisites. `doctor` reports them as notes rather than claiming a successful compiler toolchain smoke test. The fake fixture validates package and launcher wiring only, not compiler functionality.

## Layout and transaction invariants

Default roots: `%LOCALAPPDATA%\HwarangDo`, `$HOME/.local/share/hwarangdo` (Linux), `$HOME/Library/Application Support/HwarangDo` (macOS). New roots must be empty; a root must have `.hrd-manager-v1` ownership marker. The manager does not take over arbitrary existing directories.

```
root/
  bin/                         native manager and active compiler launcher
  objects/<uuid>/              immutable package or assembled release prefix
  staging/<uuid>/              uncommitted download/extraction/prefix
  state/installed.toml         sole committed source of truth: active release and exact package pins
  state/transaction.toml       write-ahead transaction inventory and intended generation
  state/garbage.toml           known-unreferenced managed object IDs
  state/manager.lock           inter-process OS file lock
  state/path-registration.toml optional registration receipt
```

Opaque object IDs avoid in-place replacement of damaged releases and permit shared LLVM objects. File inventories of each package and combined prefix include relative file paths plus SHA-256 digests. The active version is in the same TOML snapshot as installed releases, avoiding two independently updated pointer/state files. `InstallationPlanner` operates on desired/current snapshots; `Manager` executes the plan, with `Store`, `Artifacts`, `ReleaseRepository`, `TomlCodec`, `Launcher`, and `PlatformAdapter` handling external effects.

Each command locks the root. The transaction journals every new ID before allocation, downloads to staging, hashes, safely extracts, validates and atomically moves new objects into place. Only after every desired release is ready does the manager atomically replace installed TOML. On failure before commit, recovery marks only allocated, non-live objects for cleanup; on recovery after commit, it marks superseded unreferenced objects. Garbage records are durable before the journal is removed. `clean` removes only recorded UUID paths that are still unreferenced, never a directory just because its name resembles an object. Existing objects remain unchanged on failed update. `run` holds the process lock for the compiler's lifetime to prevent removing an in-use release. Atomic moves are required; no non-atomic fallback. Power-loss filesystem directory-entry durability depends on filesystem/platform, and malicious concurrent mutation by the same OS account is outside the trust model.

There is no separate persistent archive cache: verified archives are transient staging files and clean removes abandoned staging via the journal. Repair downloads only missing/corrupt packages; it reconstructs a damaged prefix from healthy package objects. Integrity checks compare regular-file inventory/hash and required executable permissions; they do not certify empty directories or arbitrary file permissions. `doctor` does not execute untrusted downloaded binaries.

## Publishing Windows development releases

The current distribution is a Windows x86-64 development preview, not a production stable release; the schema-1 `stable` field selects the default installable release. Linux/macOS assets must be independently built and tested before being added to the index. Preview users need the matching MSVC CRT/Windows SDK/build tools; the LLVM package contains Clang, LLD, resource files and upstream notices, not Microsoft SDK files.

```powershell
# Set JAVA_HOME/GRAALVM_HOME to GraalVM 21, then from installer/:
.\scripts\package-windows-release.ps1 -Version 0.0.1-dev.1
```

The script builds Compiler, SDK and Native Image, collects the redistributed third-party license notices, creates separate ZIP packages under `build/release-packages/<version>/assets/` at the repository root and produces a local repository manifest using real SHA-256 digests. Test an install through that local repository first. Then publish those assets in an immutable GitHub Release tagged with the exact source commit; copy the manifest to `release-index/releases/<version>.toml`, replacing its local URLs with the actual published asset URLs. Update `release-index/index.toml` last. Do not rewrite an already published package pin or use dummy digests. Keep `release-index` metadata separate from source changes.

Download `hrd-manager-windows-x86_64.exe` from the release, and run `hrd-manager-windows-x86_64.exe install` without configuring a repository. After installation, `hrd-manager register-path` is optional.
