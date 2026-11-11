package com.github.djyt.cannonball;

import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;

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

        // Android 13+ (and always for apps targeting Android 16): Back, whether the button or
        // the gesture, arrives as a back event instead of a key, and by default closes the app.
        // Send it to the game as the Back key instead (see dispatchKeyEvent below).
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::sendBackKey);
        }
    }

    // A press and release: the release is delayed so the game, which reads its controls once a
    // frame, sees the key held.
    private void sendBackKey() {
        SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
        new Handler(Looper.getMainLooper()).postDelayed(
            () -> SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK), 100);
    }

    // TV remotes (e.g. the Fire TV remote): send Back and the centre / Enter button to the game
    // as keys, the same way whether Android reports the remote as a keyboard or a joystick.
    // Otherwise Back closes the app at once and the centre button can't select. The game maps
    // them (src/main/sdl2/input.cpp): select, back one menu level, and Back on the main menu
    // still closes the app.
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        switch (event.getKeyCode()) {
            case KeyEvent.KEYCODE_BACK:
                // Android 13+ delivers Back to the callback registered in onCreate, and passes the
                // key here as well; handle the key only on older versions, so Back counts once.
                if (Build.VERSION.SDK_INT >= 33) break;
                // fall through
            case KeyEvent.KEYCODE_DPAD_CENTER:
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_NUMPAD_ENTER:
                if (event.getAction() == KeyEvent.ACTION_DOWN) {
                    if (event.getRepeatCount() == 0) SDLActivity.onNativeKeyDown(event.getKeyCode());
                } else if (event.getAction() == KeyEvent.ACTION_UP) {
                    SDLActivity.onNativeKeyUp(event.getKeyCode());
                }
                return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected String[] getLibraries() {
        // SDL2 first, then the CMake target whose OUTPUT_NAME is "main" (cmake/CMakeLists.txt).
        return new String[] { "SDL2", "main" };
    }
}
