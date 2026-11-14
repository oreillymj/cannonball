# -----------------------------------------------------------------------------
# CannonBall - Zig toolchain for cross-compiling to Linux (from Windows)
#
# Used by zig-linux.ps1:
#   cmake -S cmake -B build-linux-x86_64 -G Ninja
#         -DCMAKE_TOOLCHAIN_FILE=cmake/zig-linux-toolchain.cmake
#         -DZIG_EXE=C:/path/to/zig.exe
#         -DZIG_TARGET=x86_64-linux-gnu.2.31
#         -DTARGET=linux-zig.cmake
#
# ZIG_TARGET is a Zig target triple. The .2.31 suffix is the oldest glibc the
# executable will run on (Zig links against stubs of that version), so the
# result runs on Debian 11 / Ubuntu 20.04 / Raspberry Pi OS 11 and newer.
# Zig links its own C++ library statically, so no libstdc++ is needed either.
# -----------------------------------------------------------------------------

set(ZIG_EXE    "" CACHE FILEPATH "zig executable")
set(ZIG_TARGET "x86_64-linux-gnu.2.31" CACHE STRING "Zig target triple")

# try_compile projects re-read this file: pass the settings on.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ZIG_EXE ZIG_TARGET)

if(NOT ZIG_EXE)
    find_program(ZIG_EXE zig REQUIRED)
endif()

set(CMAKE_SYSTEM_NAME Linux)
string(REGEX MATCH "^[^-]+" CMAKE_SYSTEM_PROCESSOR "${ZIG_TARGET}")

set(CMAKE_C_COMPILER   "${ZIG_EXE}")
set(CMAKE_CXX_COMPILER "${ZIG_EXE}")
set(CMAKE_C_COMPILER_ARG1   "cc")
set(CMAKE_CXX_COMPILER_ARG1 "c++")
set(CMAKE_C_COMPILER_TARGET   "${ZIG_TARGET}")
set(CMAKE_CXX_COMPILER_TARGET "${ZIG_TARGET}")

set(CMAKE_C_FLAGS_INIT   "-fno-sanitize=all")
set(CMAKE_CXX_FLAGS_INIT "-fno-sanitize=all")

# Don't let CMake pick up anything from this (Windows) machine.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
