# -----------------------------------------------------------------------------
# CannonBall Android Setup
#
# Used by the Gradle project in mobile/android, which passes
# -DTARGET=android.cmake to the NDK CMake build. See mobile/android/README.md.
#
# SDL2 is built from source as libSDL2.so (SDLActivity loads it) and the game
# is built as libmain.so. Dependencies are fetched into ../extern by
# mobile/android/Setup-AndroidEnv.ps1. They can be overridden with
# -DCANNONBALL_SDL2_SOURCE_DIR=... and -DCANNONBALL_BOOST_DIR=...
# -----------------------------------------------------------------------------

set(cannonball_extern "${CMAKE_CURRENT_LIST_DIR}/../extern")

set(CANNONBALL_SDL2_SOURCE_DIR "${cannonball_extern}/SDL2-src"
    CACHE PATH "SDL2 source tree (release zip)")
set(CANNONBALL_BOOST_DIR "${cannonball_extern}/boost"
    CACHE PATH "Boost root (headers only)")

if(NOT EXISTS "${CANNONBALL_SDL2_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "SDL2 source not found at ${CANNONBALL_SDL2_SOURCE_DIR}. "
                        "Run mobile/android/Setup-AndroidEnv.ps1 to fetch it.")
endif()
if(NOT EXISTS "${CANNONBALL_BOOST_DIR}/boost/version.hpp")
    message(FATAL_ERROR "Boost headers not found at ${CANNONBALL_BOOST_DIR}. "
                        "Run mobile/android/Setup-AndroidEnv.ps1 to fetch them.")
endif()

# Build SDL2 as a shared library only.
set(SDL_SHARED ON  CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST   OFF CACHE BOOL "" FORCE)
add_subdirectory("${CANNONBALL_SDL2_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/SDL2")

# find_package(SDL2) in CMakeLists.txt resolves to a small shim that points
# at the SDL2::SDL2 target built above.
set(sdl2_dir "${CMAKE_CURRENT_LIST_DIR}/android")

# The NDK toolchain restricts find_* to its sysroot, so give FindBoost the
# header location directly.
set(boost_dir ${CANNONBALL_BOOST_DIR})
set(Boost_INCLUDE_DIR "${CANNONBALL_BOOST_DIR}" CACHE PATH "Boost include directory" FORCE)

# OpenGL ES 2.0 renderer (sdl2/rendergles.cpp).
set(OPENGLES 1)

# Platform Specific Libraries
set(platform_link_libs
    GLESv2
    log
    android
)

set(platform_link_dirs "")
