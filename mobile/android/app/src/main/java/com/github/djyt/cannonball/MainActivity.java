package com.github.djyt.cannonball;

import android.os.Bundle;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;

public final class MainActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // Record Java exceptions in crash.txt in the data folder, the same file the native
        // crash handler writes (src/main/sdl2/crashlog.cpp). The next launch shows it.
        final Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try {
                File dir = getExternalFilesDir(null);
                if (dir == null) dir = getFilesDir();
                try (PrintWriter out = new PrintWriter(new FileWriter(new File(dir, "crash.txt")))) {
                    out.println("Java exception in thread \"" + thread.getName() + "\":");
                    error.printStackTrace(out);
                }
            } catch (Throwable ignored) {
                // Nothing more can be done; the default handler still runs.
            }
            if (previous != null) previous.uncaughtException(thread, error);
        });
        super.onCreate(savedInstanceState);
    }

    @Override
    protected String[] getLibraries() {
        // SDL2 first, then the CMake target whose OUTPUT_NAME is "main" (cmake/CMakeLists.txt).
        return new String[] { "SDL2", "main" };
    }
}
