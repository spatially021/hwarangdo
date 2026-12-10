# Initialize the CRT before FetchContent creates any third-party targets.
if(WIN32 AND MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
  add_compile_definitions(_ITERATOR_DEBUG_LEVEL=0)
endif()
# ============================================================
# External Libraries
# ============================================================

add_subdirectory(
  ${PROJECT_SOURCE_DIR}/external/magic_enum
  ${PROJECT_BINARY_DIR}/external/magic_enum
)

include(FetchContent)

# ============================================================
# toml++
# ============================================================

FetchContent_Declare(
  tomlplusplus
  GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
  GIT_TAG v3.4.0
  GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(tomlplusplus)

# ============================================================
# miniz
# ============================================================

FetchContent_Declare(
  miniz
  GIT_REPOSITORY https://github.com/richgel999/miniz.git
  GIT_TAG 3.1.0
  GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(miniz)
# ============================================================
# LLVM
# ============================================================

if(WIN32)
  if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Windows requires MSVC x64. Use windows-debug/windows-release in an x64 developer shell and a fresh build directory.")
  endif()
  find_package(LLVM 21.1.8 EXACT REQUIRED CONFIG)
  if(NOT TARGET LLVMCore)
    message(FATAL_ERROR "Install the full MSVC LLVM development SDK with component .lib files.")
  endif()
  # Some LLVM Windows SDKs export the build machine's absolute DIA path.
  if(TARGET LLVMDebugInfoPDB)
    get_target_property(_hrd_pdb_links LLVMDebugInfoPDB INTERFACE_LINK_LIBRARIES)
    set(_hrd_fixed_pdb_links "")
    foreach(_hrd_link IN LISTS _hrd_pdb_links)
      if(_hrd_link MATCHES "[/\\]diaguids\\.lib$" AND NOT EXISTS "${_hrd_link}")
        find_library(HRD_DIAGUIDS_LIBRARY NAMES diaguids
          PATHS "$ENV{VSINSTALLDIR}/DIA SDK/lib/amd64" NO_DEFAULT_PATH REQUIRED)
        list(APPEND _hrd_fixed_pdb_links "${HRD_DIAGUIDS_LIBRARY}")
      else()
        list(APPEND _hrd_fixed_pdb_links "${_hrd_link}")
      endif()
    endforeach()
    set_property(TARGET LLVMDebugInfoPDB PROPERTY INTERFACE_LINK_LIBRARIES "${_hrd_fixed_pdb_links}")
  endif()
  # Installed LLVM Release SDK uses /MT and the release STL ABI.
  set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
  add_compile_definitions(_ITERATOR_DEBUG_LEVEL=0)
else()
  find_package(LLVM 22.1.8 EXACT REQUIRED CONFIG)
endif()

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")
message(STATUS "LLVM config directory: ${LLVM_DIR}")

add_library(llvm_interface INTERFACE)

target_include_directories(llvm_interface
  SYSTEM INTERFACE
    ${LLVM_INCLUDE_DIRS}
)

separate_arguments(HRD_LLVM_DEFINITIONS NATIVE_COMMAND "${LLVM_DEFINITIONS}")
target_compile_options(llvm_interface INTERFACE ${HRD_LLVM_DEFINITIONS})

llvm_map_components_to_libnames(LLVM_LIBS
  core
  support
  analysis
  passes
  transformutils
  native
  nativecodegen
  target
  mc
  bitwriter
  bitreader
)

target_link_libraries(llvm_interface
  INTERFACE
    ${LLVM_LIBS}
)
