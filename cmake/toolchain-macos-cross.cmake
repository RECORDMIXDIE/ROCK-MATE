# Cross-compile ROCK-MATE for macOS on a Linux machine with Clang and lld.
#
# Usage (one architecture per build tree; scripts/cross_build_macos_on_linux.sh does both):
#   cmake -S . -B build-cross-x86_64 -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-macos-cross.cmake \
#     -DRM_MACOS_SDK=/path/to/MacOSX.sdk -DRM_CROSS_ARCH=x86_64
#
# The macOS SDK is not part of this repository and is never copied into it.
# A cross-build cannot run anything it builds: see docs/RELEASE.md for what
# that leaves unverified (docs/RELEASE.md, "Cross-build route").
set(CMAKE_SYSTEM_NAME Darwin)
set(CMAKE_SYSTEM_VERSION 20.0.0)   # Darwin 20 = macOS 11

if(NOT RM_MACOS_SDK)
    set(RM_MACOS_SDK "$ENV{RM_MACOS_SDK}")
endif()
if(NOT RM_CROSS_ARCH)
    set(RM_CROSS_ARCH "$ENV{RM_CROSS_ARCH}")
endif()
if(NOT RM_MACOS_SDK OR NOT EXISTS "${RM_MACOS_SDK}/SDKSettings.json")
    message(FATAL_ERROR "Set RM_MACOS_SDK to a macOS SDK directory (it must contain SDKSettings.json).")
endif()
if(NOT RM_CROSS_ARCH MATCHES "^(x86_64|arm64)$")
    message(FATAL_ERROR "Set RM_CROSS_ARCH to x86_64 or arm64.")
endif()
# try_compile projects re-read this file without the cache: hand the two settings on.
set(ENV{RM_MACOS_SDK} "${RM_MACOS_SDK}")
set(ENV{RM_CROSS_ARCH} "${RM_CROSS_ARCH}")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES RM_MACOS_SDK RM_CROSS_ARCH)

set(CMAKE_SYSTEM_PROCESSOR "${RM_CROSS_ARCH}")
set(CMAKE_OSX_SYSROOT "${RM_MACOS_SDK}" CACHE PATH "macOS SDK" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
set(CMAKE_OSX_ARCHITECTURES "${RM_CROSS_ARCH}" CACHE STRING "macOS architecture" FORCE)

set(RM_TRIPLE "${RM_CROSS_ARCH}-apple-macos11.0")
find_program(RM_CLANG   NAMES clang-18 clang REQUIRED)
find_program(RM_CLANGXX NAMES clang++-18 clang++ REQUIRED)
set(CMAKE_C_COMPILER   "${RM_CLANG}")
set(CMAKE_CXX_COMPILER "${RM_CLANGXX}")
set(CMAKE_OBJC_COMPILER   "${RM_CLANG}")
set(CMAKE_OBJCXX_COMPILER "${RM_CLANGXX}")
foreach(lang C CXX OBJC OBJCXX ASM)
    set(CMAKE_${lang}_COMPILER_TARGET "${RM_TRIPLE}")
endforeach()

find_program(CMAKE_AR                NAMES llvm-ar-18 llvm-ar REQUIRED)
find_program(CMAKE_RANLIB            NAMES llvm-ranlib-18 llvm-ranlib REQUIRED)
find_program(CMAKE_NM                NAMES llvm-nm-18 llvm-nm REQUIRED)
find_program(CMAKE_STRIP             NAMES llvm-strip-18 llvm-strip REQUIRED)
find_program(CMAKE_INSTALL_NAME_TOOL NAMES llvm-install-name-tool-18 llvm-install-name-tool REQUIRED)
find_program(CMAKE_OTOOL             NAMES llvm-otool-18 llvm-otool)
find_program(CMAKE_LIPO              NAMES llvm-lipo-18 llvm-lipo)

# -lSystem and Foundation first: where two libraries of the SDK export the same symbol, LLD records the first one on
# the command line, and without this the umbrella frameworks' re-exports came first: exp2 and log2 were bound to
# CoreServices (which re-exports them) and the NSURLSession classes to CFNetwork. Apple's linker binds them to libSystem
# and to Foundation (seen in EARSHOT's native binary, which is known to load on the artist's macOS 12). With these two
# first, every symbol both plug-ins import is bound to the same library in both. (Found on JIVA's cross-build route,
# 15 Dec 2026; this file is that route's, renamed.)
set(RM_CROSS_LINK "-fuse-ld=lld -Wl,-adhoc_codesign -lSystem -framework Foundation")
set(CMAKE_EXE_LINKER_FLAGS_INIT    "${RM_CROSS_LINK}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${RM_CROSS_LINK}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${RM_CROSS_LINK}")
set(CMAKE_CXX_FLAGS_INIT    "-stdlib=libc++")
set(CMAKE_OBJCXX_FLAGS_INIT "-stdlib=libc++")

# Nothing from the Linux host may be found as a library or header.
set(CMAKE_FIND_ROOT_PATH "${RM_MACOS_SDK}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_FIND_FRAMEWORK FIRST)
