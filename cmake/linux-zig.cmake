# -----------------------------------------------------------------------------
# CannonBall Linux Setup - cross-compiled with Zig (see zig-linux.ps1)
#
# Same renderers as linux.cmake / linux-gles.cmake, but the Linux libraries to
# link against come from a folder of unpacked Ubuntu packages instead of the
# system: CANNONBALL_LINUX_SYSROOT, filled by zig-linux.ps1 with
#   usr/include/SDL2, usr/include/<triple>/SDL2     (libsdl2-dev)
#   usr/lib/<triple>/libSDL2-2.0.so.0.*             (libsdl2-2.0-0)
#   usr/lib/<triple>/libGLESv2.so.2.*               (libgles2, GLES only)
# At run time the target machine's own libSDL2-2.0.so.0 is used.
#
#   -DCANNONBALL_GLES=ON    OpenGL ES 2.0 renderer (Raspberry Pi 4/5)
#   -DCANNONBALL_GLES=OFF   standard SDL renderer (desktop Linux)
# -----------------------------------------------------------------------------

set(CANNONBALL_LINUX_SYSROOT "" CACHE PATH "Unpacked Linux SDL2 / GLES packages")
set(CANNONBALL_BOOST_DIR "${CMAKE_CURRENT_LIST_DIR}/../extern/boost"
    CACHE PATH "Boost root (headers only)")
option(CANNONBALL_GLES "Use the OpenGL ES 2.0 renderer" OFF)

set(boost_dir ${CANNONBALL_BOOST_DIR})

set(sysroot "${CANNONBALL_LINUX_SYSROOT}")

file(GLOB sdl2_library "${sysroot}/usr/lib/*/libSDL2-2.0.so.0.*")
file(GLOB sdl2_arch_include "${sysroot}/usr/include/*-linux-gnu*")
if(NOT sdl2_library OR NOT EXISTS "${sysroot}/usr/include/SDL2/SDL.h")
    message(FATAL_ERROR "SDL2 for Linux not found in CANNONBALL_LINUX_SYSROOT (${sysroot}). "
                        "Run zig-linux.ps1 (Windows) or zig-linux.sh (Linux), which download it.")
endif()

# CMakeLists.txt calls find_package(SDL2) in ${sdl2_dir}: give it a config file
# pointing at the unpacked package.
set(sdl2_dir "${CMAKE_BINARY_DIR}/sdl2-config")
file(WRITE "${sdl2_dir}/sdl2-config.cmake"
    "set(SDL2_INCLUDE_DIRS \"${sysroot}/usr/include/SDL2;${sdl2_arch_include}\")\n"
    "set(SDL2_LIBRARIES \"${sdl2_library}\")\n")

if(CANNONBALL_GLES)
    set(OPENGLES 1)
    file(GLOB gles_library "${sysroot}/usr/lib/*/libGLESv2.so.2.*")
    if(NOT gles_library)
        message(FATAL_ERROR "libGLESv2 not found in CANNONBALL_LINUX_SYSROOT (${sysroot}).")
    endif()
    set(platform_link_libs ${gles_library})
    # SDL_opengles2.h normally includes the system's GLES2 / KHR headers (other
    # packages); SDL ships its own copies of them, so use those.
    add_definitions(-DSDL_USE_BUILTIN_OPENGL_DEFINITIONS)
else()
    # linux.cmake links libGL but uses the SDL renderer (rendersurface), which
    # doesn't need it, so nothing to add here.
    set(platform_link_libs "")
endif()

# The Ubuntu libraries were built against a newer glibc than ZIG_TARGET's;
# their symbols are resolved on the target machine, not checked here.
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--allow-shlib-undefined")

# No library search path pointing at this (Windows) machine in the executable.
set(CMAKE_SKIP_RPATH ON)

# Release builds: drop the debug info (zig cc keeps it unless told otherwise).
set(CMAKE_EXE_LINKER_FLAGS_RELEASE    "${CMAKE_EXE_LINKER_FLAGS_RELEASE} -s")
set(CMAKE_EXE_LINKER_FLAGS_MINSIZEREL "${CMAKE_EXE_LINKER_FLAGS_MINSIZEREL} -s")

set(platform_link_dirs "")
