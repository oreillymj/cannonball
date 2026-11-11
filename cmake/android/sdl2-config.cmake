# Shim used by cmake/android.cmake: SDL2 is built from source with
# add_subdirectory(), so point find_package(SDL2) at that target.
# Include directories come from the target's interface properties.
set(SDL2_INCLUDE_DIRS "")
set(SDL2_LIBRARIES SDL2::SDL2)
set(SDL2_FOUND TRUE)
