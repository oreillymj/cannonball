package com.github.djyt.cannonball;

import org.libsdl.app.SDLActivity;

public final class MainActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        // SDL2 first, then the CMake target whose OUTPUT_NAME is "main" (cmake/CMakeLists.txt).
        return new String[] { "SDL2", "main" };
    }
}
