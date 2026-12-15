# -----------------------------------------------------------------------------
# CannonBall Web (WebAssembly) Setup - Emscripten
#
# Used by web-build.ps1, through Emscripten's CMake wrapper:
#   emcmake cmake -S cmake -B build/web -G Ninja -DTARGET=emscripten.cmake
#
# Emscripten provides SDL2 for the browser (-sUSE_SDL=2): WebGL for graphics,
# Web Audio for sound and the Gamepad API for joypads. The OpenGL ES 2.0
# renderer (rendergles.cpp) runs on WebGL 1.
#
# config.xml, res/ and roms/ from the build folder are packed into
# cannonball.data and appear at / in the browser's in-memory file system, so
# the game finds them where it expects (the current folder is /). The ROMs must
# be in <build>/roms before building; web-build.ps1 copies them there.
#
# Output: cannonball.js, cannonball.wasm, cannonball.data (plus the launcher
# page, web/index.html, which web-build.ps1 copies next to them).
# -----------------------------------------------------------------------------

set(CANNONBALL_BOOST_DIR "${CMAKE_CURRENT_LIST_DIR}/../extern/boost"
    CACHE PATH "Boost root (headers only)")
set(boost_dir ${CANNONBALL_BOOST_DIR})
# Emscripten's toolchain only searches its own sysroot for headers, so FindBoost
# wouldn't look in boost_dir: give it the folder directly.
set(Boost_INCLUDE_DIR "${CANNONBALL_BOOST_DIR}" CACHE PATH "Boost headers" FORCE)

# OpenGL ES 2.0 renderer (WebGL 1)
set(OPENGLES 1)

# SDL2 comes from Emscripten's ports (downloaded and built on first use), not a
# package: CMakeLists.txt's find_package(SDL2) gets an empty config, and the
# -sUSE_SDL=2 flags below add the headers and library.
set(sdl2_dir "${CMAKE_BINARY_DIR}/sdl2-config")
file(WRITE "${sdl2_dir}/sdl2-config.cmake"
    "set(SDL2_INCLUDE_DIRS \"\")\n"
    "set(SDL2_LIBRARIES \"\")\n")

# C++ exceptions: the game catches some (a missing high score file, for example), and
# Emscripten turns catching off unless asked. WebAssembly's own exceptions are the fast
# kind, supported by all current browsers.
set(CMAKE_C_FLAGS   "${CMAKE_C_FLAGS} -sUSE_SDL=2")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -sUSE_SDL=2 -fwasm-exceptions")

set(cannonball_web_link_flags
    -sUSE_SDL=2
    -fwasm-exceptions
    # Client-side vertex arrays (the touch-control overlay) need the full ES 2.0 emulation
    -sFULL_ES2=1
    -sMIN_WEBGL_VERSION=1
    -sALLOW_MEMORY_GROWTH=1
    -sINITIAL_MEMORY=64MB
    # Emscripten's default stack is 64KB; Boost's XML parser (config.xml) needs more.
    # Desktop systems give 1-8MB.
    -sSTACK_SIZE=4MB
    -sENVIRONMENT=web
    # The launcher page starts the game itself, after a click (browsers only allow sound then)
    -sINVOKE_RUN=0
    -sEXPORTED_RUNTIME_METHODS=callMain
    "--preload-file ${CMAKE_BINARY_DIR}/config.xml@/config.xml"
    "--preload-file ${CMAKE_BINARY_DIR}/res@/res"
    "--preload-file ${CMAKE_BINARY_DIR}/roms@/roms"
)
string(REPLACE ";" " " cannonball_web_link_flags "${cannonball_web_link_flags}")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${cannonball_web_link_flags}")

# Debug builds: Emscripten's run-time checks, and function names in stack traces.
set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${CMAKE_EXE_LINKER_FLAGS_DEBUG} -sASSERTIONS=2 -sSAFE_HEAP=1 -sSTACK_OVERFLOW_CHECK=2")

set(CMAKE_EXECUTABLE_SUFFIX ".js")

set(platform_link_libs "")
set(platform_link_dirs "")
