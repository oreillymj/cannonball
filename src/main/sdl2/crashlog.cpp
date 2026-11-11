/***************************************************************************
    Crash and exit reporting (Android). See crashlog.hpp.
***************************************************************************/

#include "sdl2/crashlog.hpp"

#ifndef __ANDROID__

namespace crashlog
{
    const char* init() { return ""; }
    void watch_app_events() {}
    void set_quit() {}
}

#else

#include <SDL.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#include <unwind.h>
#include <string>

namespace crashlog
{

static const char* CRASH_FILE   = "crash.txt";
static const char* LAST_FILE    = "last-crash.txt";
static const char* SESSION_FILE = "session.txt";

// ------------------------------------------------------------------------------------------------
// Recent log lines, kept so a crash report can include them.
// ------------------------------------------------------------------------------------------------
static const int LOG_LINES = 12;
static const int LOG_WIDTH = 160;
static char log_ring[LOG_LINES][LOG_WIDTH];
static volatile int log_next = 0;
static SDL_LogOutputFunction log_previous = NULL;
static void* log_previous_data = NULL;

static void log_hook(void* userdata, int category, SDL_LogPriority priority, const char* message)
{
    const int slot = log_next;
    log_next = (slot + 1) % LOG_LINES;
    snprintf(log_ring[slot], LOG_WIDTH, "%s", message);

    if (log_previous)
        log_previous(log_previous_data, category, priority, message);
}

// ------------------------------------------------------------------------------------------------
// Session state
// ------------------------------------------------------------------------------------------------
static void write_session(const char* state)
{
    const int fd = open(SESSION_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
    {
        const ssize_t written = write(fd, state, strlen(state));
        (void)written;
        close(fd);
    }
}

static std::string read_file(const char* name, size_t limit)
{
    std::string text;
    FILE* f = fopen(name, "rb");
    if (f)
    {
        char buffer[1024];
        size_t n;
        while (text.size() < limit && (n = fread(buffer, 1, sizeof(buffer), f)) > 0)
            text.append(buffer, n);
        fclose(f);
    }
    if (text.size() > limit)
        text.resize(limit);
    return text;
}

static int app_event_watch(void*, SDL_Event* event)
{
    // Called on the thread that sends the event (Android's UI thread), so the state is
    // written even while the game thread is blocked in the background.
    switch (event->type)
    {
        case SDL_APP_WILLENTERBACKGROUND:
        case SDL_APP_DIDENTERBACKGROUND:
            write_session("background");
            break;
        case SDL_APP_DIDENTERFOREGROUND:
            write_session("running");
            break;
        case SDL_APP_TERMINATING:
            write_session("quit");
            break;
    }
    return 0;
}

void watch_app_events()
{
    SDL_AddEventWatch(app_event_watch, NULL);
}

void set_quit()
{
    write_session("quit");
}

// ------------------------------------------------------------------------------------------------
// Native crash handler
//
// Writes crash.txt, then restores the previous handler so Android's own crash handling
// (debuggerd and its tombstone) still happens. Only does what it must: formatting with
// snprintf and dladdr aren't strictly async-signal-safe, but the process is ending anyway.
// ------------------------------------------------------------------------------------------------
static const int SIGNALS[] = { SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL, SIGTRAP };
static const int NUM_SIGNALS = sizeof(SIGNALS) / sizeof(SIGNALS[0]);
static struct sigaction previous_action[NUM_SIGNALS];

static void put(int fd, const char* fmt, ...)
{
    char line[256];
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    if (n > 0)
    {
        const ssize_t written = write(fd, line, n < (int)sizeof(line) ? n : (int)sizeof(line) - 1);
        (void)written;
    }
}

// "libmain.so+0x1234 (function+0x10)"
static void put_address(int fd, const char* label, uintptr_t pc)
{
    Dl_info info;
    if (pc != 0 && dladdr((void*)pc, &info) && info.dli_fname)
    {
        const char* lib = strrchr(info.dli_fname, '/');
        lib = lib ? lib + 1 : info.dli_fname;
        if (info.dli_sname && info.dli_saddr)
            put(fd, "%s %s+0x%zx (%s+0x%zx)\n", label, lib, (size_t)(pc - (uintptr_t)info.dli_fbase),
                info.dli_sname, (size_t)(pc - (uintptr_t)info.dli_saddr));
        else
            put(fd, "%s %s+0x%zx\n", label, lib, (size_t)(pc - (uintptr_t)info.dli_fbase));
    }
    else
    {
        put(fd, "%s 0x%zx\n", label, (size_t)pc);
    }
}

struct Backtrace { int fd; int frames; };

static _Unwind_Reason_Code unwind_frame(struct _Unwind_Context* context, void* arg)
{
    Backtrace* bt = (Backtrace*)arg;
    const uintptr_t pc = _Unwind_GetIP(context);
    if (pc != 0)
    {
        char label[16];
        snprintf(label, sizeof(label), "  #%02d", bt->frames);
        put_address(bt->fd, label, pc);
    }
    return ++bt->frames < 24 ? _URC_NO_REASON : _URC_END_OF_STACK;
}

static const char* signal_name(int sig)
{
    switch (sig)
    {
        case SIGSEGV: return "SIGSEGV (invalid memory access)";
        case SIGABRT: return "SIGABRT (abort)";
        case SIGBUS:  return "SIGBUS (bus error)";
        case SIGFPE:  return "SIGFPE (arithmetic error)";
        case SIGILL:  return "SIGILL (illegal instruction)";
        case SIGTRAP: return "SIGTRAP (trap)";
    }
    return "signal";
}

static void crash_handler(int sig, siginfo_t* info, void* context)
{
    const int fd = open(CRASH_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0)
    {
        put(fd, "Crash: %s, code %d, address %p\n", signal_name(sig), info->si_code, info->si_addr);
        put(fd, "Build: " __DATE__ " " __TIME__ ", thread %d%s\n", gettid(),
            gettid() == getpid() ? " (main)" : "");

        const ucontext_t* uc = (const ucontext_t*)context;
#if defined(__aarch64__)
        put_address(fd, "PC:", (uintptr_t)uc->uc_mcontext.pc);
        put_address(fd, "LR:", (uintptr_t)uc->uc_mcontext.regs[30]);
#elif defined(__arm__)
        put_address(fd, "PC:", (uintptr_t)uc->uc_mcontext.arm_pc);
        put_address(fd, "LR:", (uintptr_t)uc->uc_mcontext.arm_lr);
#elif defined(__x86_64__)
        put_address(fd, "PC:", (uintptr_t)uc->uc_mcontext.gregs[REG_RIP]);
#elif defined(__i386__)
        put_address(fd, "PC:", (uintptr_t)uc->uc_mcontext.gregs[REG_EIP]);
#endif

        put(fd, "Backtrace:\n");
        Backtrace bt = { fd, 0 };
        _Unwind_Backtrace(unwind_frame, &bt);

        put(fd, "Last log lines:\n");
        for (int i = 0; i < LOG_LINES; i++)
        {
            const char* line = log_ring[(log_next + i) % LOG_LINES];
            if (line[0])
                put(fd, "  %s\n", line);
        }
        close(fd);
    }

    // Hand over to the previous handler. A fault re-executes and reaches it on return; a
    // signal that was sent (abort, kill) has to be raised again.
    for (int i = 0; i < NUM_SIGNALS; i++)
        if (SIGNALS[i] == sig)
            sigaction(sig, &previous_action[i], NULL);
    if (info->si_code <= 0)
        raise(sig);
}

static void install_crash_handler()
{
    // An alternate stack, so a stack overflow on the game thread can still be reported.
    static char alt_stack[64 * 1024];
    stack_t ss;
    ss.ss_sp    = alt_stack;
    ss.ss_size  = sizeof(alt_stack);
    ss.ss_flags = 0;
    sigaltstack(&ss, NULL);

    struct sigaction action;
    memset(&action, 0, sizeof(action));
    sigemptyset(&action.sa_mask);
    action.sa_sigaction = crash_handler;
    action.sa_flags     = SA_SIGINFO | SA_ONSTACK;
    for (int i = 0; i < NUM_SIGNALS; i++)
        sigaction(SIGNALS[i], &action, &previous_action[i]);
}

// ------------------------------------------------------------------------------------------------

const char* init()
{
    static std::string report;
    report.clear();

    const std::string crash = read_file(CRASH_FILE, 8192);
    if (!crash.empty())
    {
        report = "CannonBall stopped because of an error the last time it ran.\n\n" + crash;
        remove(LAST_FILE);
        rename(CRASH_FILE, LAST_FILE);
    }
    else if (read_file(SESSION_FILE, 64).compare(0, 7, "running") == 0)
    {
        report = "CannonBall closed unexpectedly the last time it ran, without recording an error. "
                 "Android may have stopped it, for example when the device was short of memory.";
        FILE* f = fopen(LAST_FILE, "wb");
        if (f)
        {
            fputs(report.c_str(), f);
            fclose(f);
        }
    }

    write_session("running");

    SDL_LogGetOutputFunction(&log_previous, &log_previous_data);
    SDL_LogSetOutputFunction(log_hook, NULL);
    install_crash_handler();

    return report.c_str();
}

} // namespace crashlog

#endif
