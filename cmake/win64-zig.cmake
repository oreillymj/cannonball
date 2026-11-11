# -----------------------------------------------------------------------------
# CannonBall Windows Setup - Zig (x86_64-windows-gnu) toolchain
#
# Used by zig-setup.ps1:
#   cmake -S cmake -B build -G Ninja
#         -DCMAKE_TOOLCHAIN_FILE=../zig-windows.cmake
#         -DTARGET=win64-zig.cmake
#
# Dependencies are fetched into ../extern by zig-setup.ps1. They can be
# overridden with -DCANNONBALL_SDL2_DIR=... and -DCANNONBALL_BOOST_DIR=...
#
# DirectInput (force feedback), OpenGL and GLU import libraries all ship
# with Zig's bundled MinGW-w64, so the DirectX 8.1 SDK is not required.
# -----------------------------------------------------------------------------

set(cannonball_extern "${CMAKE_CURRENT_LIST_DIR}/../extern")

set(CANNONBALL_SDL2_DIR "${cannonball_extern}/SDL2"
    CACHE PATH "Root of the extracted SDL2 MinGW development package")
set(CANNONBALL_BOOST_DIR "${cannonball_extern}/boost"
    CACHE PATH "Boost root (headers only)")

set(sdl2_dir  ${CANNONBALL_SDL2_DIR}/cmake)
set(boost_dir ${CANNONBALL_BOOST_DIR})

# SDL2's MinGW sdl2-config.cmake gives SDL2::SDL2main the link option
# "-Wl,--undefined=WinMain", which zig's linker driver rejects. It only
# creates the target if it does not already exist, so define it here
# without that option. WinMain is still pulled in by the MinGW CRT.
if(NOT TARGET SDL2::SDL2main)
    add_library(SDL2::SDL2main STATIC IMPORTED)
    set_target_properties(SDL2::SDL2main PROPERTIES
        IMPORTED_LOCATION "${CANNONBALL_SDL2_DIR}/x86_64-w64-mingw32/lib/libSDL2main.a")
endif()

# Use OpenGL for rendering.
set(OPENGL 1)

# Platform Specific Libraries
set(platform_link_libs
    opengl32 # For OpenGL
    glu32    # For OpenGL
    dxguid   # Direct X Haptic Support
    dinput8  # Direct X Haptic Support
)

set(platform_link_dirs "")
