/***************************************************************************
    Crash and exit reporting (Android).

    Devices such as a Fire TV Stick give no easy access to logcat, so when
    CannonBall disappears back to the launcher there is no way to tell why.
    This records it in the app's data folder instead:

    - crash.txt: written by a native signal handler (SIGSEGV, SIGABRT, ...)
      or by the Java uncaught-exception handler (MainActivity). It holds the
      crash address as library+offset, a best-effort backtrace and the last
      log lines.
    - session.txt: "running" while the game runs in the foreground,
      "background" while it is in the background and "quit" after a normal
      exit. "running" at the next launch means the process was ended
      without a crash being recorded (killed by Android, or a crash this
      handler couldn't catch).

    The next launch shows a report on screen and keeps it as last-crash.txt.
    On other platforms these functions do nothing.
***************************************************************************/

#pragma once

namespace crashlog
{
    // Call once the working directory is the data folder. Returns the report from the
    // previous session ("" if it ended normally), then marks this session as running.
    const char* init();

    // Track background/foreground in session.txt. Call after SDL_Init.
    void watch_app_events();

    // Mark a normal exit.
    void set_quit();
}
