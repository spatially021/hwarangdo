# Windows MSVC build

Install Visual Studio 2022 Build Tools (or Visual Studio) with **Desktop development with C++**, MSVC x64/x86 tools and a Windows 10/11 SDK. Install CMake >= 3.25 (preset schema 6) and Ninja and make them available on PATH.

Use the full LLVM 21.1.8 MSVC development SDK at `C:/Program Files/LLVM`, including `lib/cmake/llvm/LLVMConfig.cmake` and component `.lib` files. The compiler-only installer is insufficient.

From PowerShell in the repository:

```powershell
.\build.ps1 check
.\build.ps1 debug -Clean
.\build.ps1 release -Clean
```

The script discovers Visual Studio through vswhere and imports its x64 developer environment. Alternatively, in an x64 Native Tools developer shell:

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --parallel
cmake --preset windows-release
cmake --build --preset windows-release --parallel
```

`-LLVMRoot` selects another full LLVM SDK. Windows presets use separate `build/windows-msvc-debug` and `build/windows-msvc-release` directories, so existing GCC caches are never reused. `-Clean` uses CMake --fresh on only the selected Windows directory. Do not reuse a MinGW cache or pass an MSYS2 LLVM_DIR/CMAKE_TOOLCHAIN_FILE. On a toolchain change, use a new build directory. `ide` maps to Windows debug; `all` builds release and debug. The GNU ASan/UBSan preset is unavailable on Windows.

This installed LLVM package exports Release static CRT (`MultiThreaded`, /MT). Windows presets use /MT in both configurations and `_ITERATOR_DEBUG_LEVEL=0` to match its STL ABI; Debug retains symbols and unoptimized project compilation, but does not use the debug CRT/STL. Revisit both settings if replacing LLVM with a differently built SDK. LLVM definitions are split into individual options and component imported targets carry transitive dependencies.

Host compiler and SDK target are distinct concepts. This project currently builds its runtime with the host C++ compiler and LLVM emits objects for its default triple. With MSVC LLVM the supported runtime/manifest target is `x86_64-pc-windows-msvc`, with `hrd_runtime.lib`. An existing `x86_64-pc-windows-gnu` SDK cannot be relabeled or linked as an MSVC runtime. Producing that SDK from an MSVC host requires a separate GNU runtime build plus explicit object-generation/linker target support; this change deliberately rejects such a mismatched `HRD_SDK_TARGET` rather than installing an invalid SDK.

Linux/macOS presets and their existing LLVM 22.1.8 requirement remain unchanged. They were not executed on this Windows host.
