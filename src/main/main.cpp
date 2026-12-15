/***************************************************************************
    Cannonball Main Entry Point.
    
    Copyright Chris White.
    See license.txt for more details.
***************************************************************************/

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <iostream>

// SDL Library
#include <SDL.h>

// SDL Specific Code
#include "sdl2/timer.hpp"
#include "sdl2/input.hpp"
#include "sdl2/touchcontrols.hpp"
#include "sdl2/crashlog.hpp"

#include "video.hpp"

#include "romloader.hpp"
#include "trackloader.hpp"
#include "stdint.hpp"
#include "main.hpp"
#include "engine/outrun.hpp"
#include "frontend/config.hpp"
#include "frontend/menu.hpp"

#include "engine/oinputs.hpp"
#include "engine/ooutputs.hpp"
#include "engine/omusic.hpp"

// Direct X Haptic Support.
// Fine to include on non-windows builds as dummy functions used.
#include "directx/ffeedback.hpp"

#ifdef __ANDROID__
#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#define WEB_BUILD 1
#else
#define WEB_BUILD 0
#endif

// ------------------------------------------------------------------------------------------------
// Initialize Shared Variables
// ------------------------------------------------------------------------------------------------
using namespace cannonball;

int    cannonball::state       = STATE_BOOT;
double cannonball::frame_ms    = 0;
int    cannonball::frame       = 0;
bool   cannonball::tick_frame  = true;
int    cannonball::fps_counter = 0;
char   cannonball::perf_text[48] = "";

// ------------------------------------------------------------------------------------------------
// Main Variables and Pointers
// ------------------------------------------------------------------------------------------------
Audio cannonball::audio;
Menu* menu;
bool pause_engine;


// ------------------------------------------------------------------------------------------------

static void quit_func(int code)
{
    crashlog::set_quit();
    audio.stop_audio();
    input.close_joy();
    forcefeedback::close();
    delete menu;
    SDL_Quit();
#ifdef __ANDROID__
    // exit() runs static destructors while Android's Java/HWUI threads are still using
    // them (SIGABRT: "pthread_mutex_lock called on a destroyed mutex"). End the process
    // directly instead; the next launch then starts with fresh global state.
    _exit(code);
#else
    exit(code);
#endif
}

static void process_events(void)
{
    SDL_Event event;

    // Grab all events from the queue.
    while(SDL_PollEvent(&event))
    {
        switch(event.type)
        {
            case SDL_KEYDOWN:
                // Handle key presses.
                // (In a browser, Esc leaves full screen, so there it opens the menu: see Input.)
                if (event.key.keysym.sym == SDLK_ESCAPE && !WEB_BUILD)
                    state = STATE_QUIT;
#ifdef __ANDROID__
                // Back on the main menu closes the app, as Android users expect
                else if (event.key.keysym.sym == SDLK_AC_BACK && state == STATE_MENU && menu->at_top_level())
                    state = STATE_QUIT;
#endif
                else
                    input.handle_key_down(&event.key.keysym);
                break;

            case SDL_KEYUP:
                input.handle_key_up(&event.key.keysym);
                break;

            case SDL_JOYAXISMOTION:
                input.handle_joy_axis(&event.jaxis);
                break;

            case SDL_JOYBUTTONDOWN:
                input.handle_joy_down(&event.jbutton);
                break;

            case SDL_JOYBUTTONUP:
                input.handle_joy_up(&event.jbutton);
                break;

            case SDL_CONTROLLERAXISMOTION:
                input.handle_controller_axis(&event.caxis);
                break;

            case SDL_CONTROLLERBUTTONDOWN:
                input.handle_controller_down(&event.cbutton);
                break;

            case SDL_CONTROLLERBUTTONUP:
                input.handle_controller_up(&event.cbutton);
                break;

            case SDL_JOYHATMOTION:
                input.handle_joy_hat(&event.jhat);
                break;

            case SDL_JOYDEVICEADDED:
                input.open_joy();
                break;

            case SDL_JOYDEVICEREMOVED:
                input.close_joy();
#ifdef __ANDROID__
                // Another device may still be connected (e.g. a TV remote and a gamepad).
                input.open_joy();
#endif
                break;

            // On-screen touch controls (only active when enabled and no gamepad is connected)
            case SDL_FINGERDOWN:
            case SDL_FINGERMOTION:
            case SDL_FINGERUP:
                touch_controls.handle_event(&event);
                break;

            case SDL_APP_WILLENTERBACKGROUND:
                touch_controls.release_all();
                break;

            case SDL_WINDOWEVENT:
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                    touch_controls.release_all();
                break;

            case SDL_QUIT:
                // Handle quit requests (like Ctrl-c).
                state = STATE_QUIT;
                break;
        }
    }
}

static void tick()
{
    frame++;

    // Non standard FPS: Determine whether to tick certain logic for the current frame.
    if (config.fps == 60)
        tick_frame = frame & 1;
    else if (config.fps == 120)
        tick_frame = (frame & 3) == 1;

    process_events();
    touch_controls.apply();

    if (tick_frame)
    {
        oinputs.tick();           // Do Controls
        oinputs.do_gear();        // Digital Gear
    }
     
    switch (state)
    {
        case STATE_GAME:
        {
            if (tick_frame)
            {
                if (input.has_pressed(Input::TIMER)) outrun.freeze_timer = !outrun.freeze_timer;
                if (input.has_pressed(Input::PAUSE)) pause_engine = !pause_engine;
                if (input.has_pressed(Input::MENU))  state = STATE_INIT_MENU;
            }

            // The sound runs on the audio thread (engine/audio/osoundint.hpp); pausing stops it.
            osoundint.paused = pause_engine && !input.has_pressed(Input::STEP);

            if (!pause_engine || input.has_pressed(Input::STEP))
            {
                outrun.tick(tick_frame);
                if (tick_frame) input.frame_done();
            }
            else
            {                
                if (tick_frame) input.frame_done();
            }
        }
        break;

        case STATE_INIT_GAME:
            if (config.engine.jap && !roms.load_japanese_roms())
            {
                state = STATE_QUIT;
            }
            else
            {
                tick_frame = true;
                pause_engine = false;
                outrun.init();
                state = STATE_GAME;
            }
            break;

        case STATE_MENU:
            osoundint.paused = false;
            menu->tick();
            input.frame_done();
            break;

        case STATE_INIT_MENU:
            oinputs.init();
            outrun.outputs->init();
            menu->init();
            state = STATE_MENU;
            break;
    }

    // Map OutRun outputs to CannonBall devices (SmartyPi Interface / Controller Rumble)
    outrun.outputs->writeDigitalToConsole();
    if (tick_frame)
    {
         input.set_rumble(outrun.outputs->is_set(OOutputs::D_MOTOR), config.controls.rumble);
    }
}

// ------------------------------------------------------------------------------------------------
// Decide whether V-Sync can pace the game.
//
// The engine produces one frame of game logic per displayed frame when V-Sync is used. That only
// works when the display refreshes at the game's frame rate: on a 50Hz TV (common in Europe), a
// 120Hz phone or a 144Hz monitor the game runs at the wrong speed. In that case fall back to the
// timer-based frame pacing. (The sound runs on its own clock on the audio thread, so it is
// unaffected either way.)
//
// Approach from CannonBall-SE (https://github.com/J1mbo/cannonball-se), which only trusts V-Sync
// when the reported refresh rate equals the configured frame rate.
// ------------------------------------------------------------------------------------------------
static bool use_vsync()
{
    if (config.video.vsync != 1 || !video.supports_vsync())   // supports_vsync() enables it
        return false;

    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.refresh_rate > 0 && mode.refresh_rate != config.fps)
    {
        SDL_Log("Display refresh rate is %dHz, game runs at %dfps: using timer-based frame pacing",
                mode.refresh_rate, config.fps);
        SDL_GL_SetSwapInterval(0);   // Don't let the display rate throttle the game
        return false;
    }
    return true;
}

// ------------------------------------------------------------------------------------------------
// Check that V-Sync really runs at the game's frame rate.
//
// The refresh rate SDL reports can be missing or wrong (or the TV can change mode while we run).
// While V-Sync paces the game, look at the median time between frames over a couple of seconds:
// if it is clearly not one game frame, stop using V-Sync. The median ignores the odd slow frame,
// so occasional slowdowns don't trigger this; a game that can't keep up at all does, and is
// better off with timer-based pacing anyway (it keeps the game speed and the audio right).
// ------------------------------------------------------------------------------------------------
class VsyncCheck
{
public:
    void reset() { count = 0; last = 0; }

    // Call once per frame while V-Sync is on. Returns false when V-Sync should be abandoned.
    bool frame_ok(int fps)
    {
        const Uint64 now = SDL_GetPerformanceCounter();
        if (last != 0)
        {
            samples[count++] = double(now - last) * 1000.0 / double(SDL_GetPerformanceFrequency());
            if (count == SAMPLES)
            {
                count = 0;
                std::nth_element(samples, samples + SAMPLES / 2, samples + SAMPLES);
                const double median   = samples[SAMPLES / 2];
                const double expected = 1000.0 / fps;
                if (median < expected * 0.9 || median > expected * 1.1)
                {
                    SDL_Log("V-Sync frames take %.1fms, expected %.1fms for %dfps: using timer-based frame pacing",
                            median, expected, fps);
                    last = 0;
                    return false;
                }
            }
        }
        last = now;
        return true;
    }

private:
    static const int SAMPLES = 121;
    double samples[SAMPLES];
    int count = 0;
    Uint64 last = 0;
};

static void main_loop()
{
    // FPS Counter (If Enabled)
    Timer fps_count;
    int frame = 0;
    fps_count.start();

    // General Frame Timing
    bool vsync = use_vsync();
    int vsync_fps = config.fps;         // Frame rate the V-Sync decision was made for
    int vsync_gen = video.renderer_generation;  // Renderer the decision was made for
    VsyncCheck vsync_check;
    Timer frame_time;
    int t;                              // Actual timing of tick in ms as measured by SDL (ms)
    double deltatime  = 0;              // Time we want an entire frame to take (ms)
    int deltaintegral = 0;              // Integer version of above

    // Timing readout, shown with the FPS counter: the worst time in the last second for each
    // part of a frame, in ms. G = game logic, D = drawing the game image (CPU), R = handing it
    // to the GPU and showing it (includes waiting for V-Sync, so ~16 is normal), F = longest
    // whole frame (over 17 means a frame was missed), S = longest sound tick in microseconds
    // (audio thread; 8000 would be a whole tick's worth of time).
    const double perf_ms = 1000.0 / SDL_GetPerformanceFrequency();
    double worst_game = 0, worst_draw = 0, worst_gpu = 0, worst_frame = 0;
    Uint64 last_start = 0;

    while (state != STATE_QUIT)
    {
        // Frame rate changed, or the video was restarted (a new GL context starts with V-Sync
        // on): decide again, and set the new context's swap interval to match.
        if (config.fps != vsync_fps || video.renderer_generation != vsync_gen)
        {
            vsync     = use_vsync();
            vsync_fps = config.fps;
            vsync_gen = video.renderer_generation;
            vsync_check.reset();
        }

        frame_time.start();
        const Uint64 t_start = SDL_GetPerformanceCounter();
        if (last_start)
            worst_frame = std::max(worst_frame, (t_start - last_start) * perf_ms);
        last_start = t_start;

        // Tick Engine
        tick();
        const Uint64 t_game = SDL_GetPerformanceCounter();

        // Draw SDL Video
        video.prepare_frame();
        const Uint64 t_draw = SDL_GetPerformanceCounter();
        video.render_frame();
        const Uint64 t_gpu = SDL_GetPerformanceCounter();

        worst_game = std::max(worst_game, (t_game - t_start) * perf_ms);
        worst_draw = std::max(worst_draw, (t_draw - t_game) * perf_ms);
        worst_gpu  = std::max(worst_gpu,  (t_gpu  - t_draw) * perf_ms);

        if (vsync && !vsync_check.frame_ok(config.fps))
        {
            SDL_GL_SetSwapInterval(0);
            vsync = false;
        }

        // Calculate Timings. Cap Frame Rate. Note this might be trumped by V-Sync
        if (!vsync)
        {
            deltatime += frame_ms;
            deltaintegral = (int)deltatime;
            t = frame_time.get_ticks();
            
            if (t < deltatime)
                SDL_Delay((Uint32)(deltatime - t));

            deltatime -= deltaintegral;
        }

        if (config.video.fps_count)
        {
            frame++;
            // One second has elapsed
            if (fps_count.get_ticks() >= 1000)
            {
                fps_counter = frame;
                frame       = 0;
                fps_count.start();

                int snd_avg, snd_peak;
                audio.get_stats(&snd_avg, &snd_peak);
                snprintf(perf_text, sizeof(perf_text), "G%d D%d R%d F%d S%d",
                         (int) (worst_game + 0.5), (int) (worst_draw + 0.5), (int) (worst_gpu + 0.5),
                         (int) (worst_frame + 0.5), snd_peak);
                worst_game = worst_draw = worst_gpu = worst_frame = 0;
            }
        }
    }

    quit_func(0);
}

#ifdef __EMSCRIPTEN__
// ------------------------------------------------------------------------------------------------
// Browser (WebAssembly) frame loop.
//
// A web page can't loop forever: the canvas is only shown, and input and audio events are only
// delivered, when the code returns to the browser. So instead of main_loop(), the browser calls
// web_frame() once per display refresh (requestAnimationFrame, which also gives smooth, tear-free
// output). A game frame runs whenever one is due, so the game keeps its speed on 60, 75, 120 or
// 144Hz displays; at 60Hz, the 2ms allowance means exactly one game frame per refresh.
// ------------------------------------------------------------------------------------------------
static void web_frame()
{
    static double next      = 0;    // When the next game frame is due (ms)
    static double fps_start = 0;
    static int    fps_frames = 0;
    static int    render_gen = -1;

    // EXIT from the menu: a web page can't close itself, and the game can't be restarted in
    // place (its state is all global). Stop, and let the page reload, which shows the start
    // screen again (the files come from the browser's cache, so it's quick).
    if (state == STATE_QUIT)
    {
        emscripten_cancel_main_loop();
        audio.stop_audio();
        EM_ASM({
            if (Module.onGameExit) Module.onGameExit();
            else location.reload();
        });
        return;
    }

    // SDL ties SDL_GL_SetSwapInterval() to the browser's main loop timing; a renderer restart
    // (Video menu) may change it. Keep requestAnimationFrame.
    if (video.renderer_generation != render_gen)
    {
        render_gen = video.renderer_generation;
        emscripten_set_main_loop_timing(EM_TIMING_RAF, 1);
    }

    const double now = emscripten_get_now();
    const double ms  = 1000.0 / config.fps;

    // First frame, or behind by more than a frame (a slow device, a hidden tab): don't try to
    // catch up, which would run the game fast for a while. Just carry on from now.
    if (next == 0 || now - next > ms)
        next = now;

    if (now + 2.0 < next)
        return;                     // Not due yet (displays faster than the game's frame rate)
    next += ms;

    tick();
    video.prepare_frame();
    video.render_frame();

    if (config.video.fps_count)
    {
        fps_frames++;
        if (now - fps_start >= 1000.0)
        {
            fps_counter = fps_frames;
            fps_frames  = 0;
            fps_start   = now;
        }
    }
}
#endif

// ROM folder given on the command line (-r). Applied after config.xml is loaded, so it takes
// priority over <rompath> there. Not saved back to config.xml.
static std::string rom_path_override;

// Very (very) simple command line parser.
// Returns true if everything is ok to proceed with launching th engine.
static bool parse_command_line(int argc, char* argv[])
{
    for (int i = 0; i < argc; i++)
    {
        if ((strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "-rompath") == 0) && i+1 < argc)
        {
            rom_path_override = argv[++i];
            // The ROM loader appends file names directly, so the folder needs a trailing separator.
            const char last = rom_path_override.empty() ? 0 : rom_path_override.back();
            if (last != '/' && last != '\\')
                rom_path_override += '/';
        }
        else if (strcmp(argv[i], "-cfgfile") == 0 && i+1 < argc)
        {
            config.set_config_file(argv[i+1]);
        }
        else if (strcmp(argv[i], "-file") == 0 && i+1 < argc)
        {
            if (!trackloader.set_layout_track(argv[i+1]))
                return false;
        }
        else if (strcmp(argv[i], "-help") == 0 || strcmp(argv[i], "--help") == 0 ||
                 strcmp(argv[i], "-h")    == 0 || strcmp(argv[i], "/h")     == 0 ||
                 strcmp(argv[i], "-?")    == 0 || strcmp(argv[i], "/?")     == 0)
        {
            std::cout << "Usage: cannonball [options]\n\n" <<
                         "Options:\n" <<
                         "  -r <folder>        Folder containing the ROMs, e.g. -r ..\\roms\n" <<
                         "                     (also -rompath). Overrides <rompath> in config.xml.\n" <<
                         "  -cfgfile <file>    Use this config.xml instead of the one in the\n" <<
                         "                     current folder, e.g. -cfgfile C:\\games\\outrun.xml\n" <<
                         "  -file <file>       Load a track made with the LayOut editor\n" <<
                         "  -h, -help, /?      Show this help\n\n" <<
                         "Relative paths are taken from the current folder.\n" << std::endl;
            return false;
        }
    }
    return true;
}

#ifdef __ANDROID__
// ------------------------------------------------------------------------------------------------
// Android: all CannonBall paths (config.xml, res/, roms/, hiscores) are relative to the working
// directory. Use the app's external files folder, which the user can reach over USB / adb:
//   /storage/emulated/0/Android/data/<package>/files
// Default config.xml and res/ files are bundled as APK assets and copied there on first run,
// so they can be edited afterwards. ROMs are supplied by the user in roms/.
// ------------------------------------------------------------------------------------------------

static std::string android_data_dir;
static std::string android_last_report;   // How the previous session ended, if abnormally

// Copy an APK asset to the working directory, unless a copy already exists.
static void android_install_asset(const char* name)
{
    struct stat st;
    if (stat(name, &st) == 0)
        return;

    // A relative path makes SDL_RWFromFile read from the APK's assets.
    SDL_RWops* src = SDL_RWFromFile(name, "rb");
    if (src == NULL)
    {
        SDL_Log("Missing bundled asset %s: %s", name, SDL_GetError());
        return;
    }

    FILE* dst = fopen(name, "wb");
    if (dst != NULL)
    {
        char buffer[16384];
        size_t n;
        while ((n = SDL_RWread(src, buffer, 1, sizeof(buffer))) > 0)
            fwrite(buffer, 1, n, dst);
        fclose(dst);
    }
    else
    {
        SDL_Log("Unable to write %s", name);
    }
    SDL_RWclose(src);
}

static void android_prepare_data_dir()
{
    // Don't expose the phone's accelerometer as a joystick: it would look like a gamepad.
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");

    const char* dir = SDL_AndroidGetExternalStoragePath();
    if (dir == NULL)
        dir = SDL_AndroidGetInternalStoragePath();
    if (dir == NULL || chdir(dir) != 0)
    {
        SDL_Log("Unable to use Android data directory: %s", SDL_GetError());
        return;
    }
    android_data_dir = dir;
    android_last_report = crashlog::init();
    SDL_Log("CannonBall data directory: %s", dir);

    mkdir("res", 0755);
    mkdir("roms", 0755);

    android_install_asset("config.xml");
    android_install_asset("res/tilemap.bin");
    android_install_asset("res/tilepatch.bin");
    android_install_asset("res/gamecontrollerdb.txt");

    // ROMs bundled into the APK at build time (when the repository's roms/ folder had them).
    // roms/bundled.txt lists them; existing files are never overwritten.
    SDL_RWops* list = SDL_RWFromFile("roms/bundled.txt", "rb");
    if (list != NULL)
    {
        std::string names;
        char buffer[4096];
        size_t n;
        while ((n = SDL_RWread(list, buffer, 1, sizeof(buffer))) > 0)
            names.append(buffer, n);
        SDL_RWclose(list);

        size_t start = 0;
        while (start < names.size())
        {
            size_t end = names.find_first_of("\r\n", start);
            if (end == std::string::npos) end = names.size();
            const std::string name = names.substr(start, end - start);
            if (!name.empty())
                android_install_asset(("roms/" + name).c_str());
            start = end + 1;
        }
    }
}

static void android_show_missing_roms()
{
    std::string msg =
        "The OutRun Revision B ROMs were not found.\n\n"
        "Copy the ROM files (see roms.txt in the CannonBall repository) to:\n\n" +
        android_data_dir + "/roms\n\n"
        "for example with:\n"
        "adb push <rom files> " + android_data_dir + "/roms/";
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CannonBall", msg.c_str(), NULL);
}
#endif

int main(int argc, char* argv[])
{
#ifdef __ANDROID__
    android_prepare_data_dir();
#endif

    // Parse command line arguments (config file location, LayOut data)
    bool ok = parse_command_line(argc, argv);

    if (ok)
    {
        config.load(); // Load config.XML file
        if (!rom_path_override.empty())
            config.data.rom_path = rom_path_override;
        ok = roms.load_revb_roms(config.sound.fix_samples);
#ifdef __ANDROID__
        if (!ok)
            android_show_missing_roms();
#endif
    }
    if (!ok)
    {
        quit_func(1);
        return 0;
    }

    // Load gamecontrollerdb.txt mappings
    if (SDL_GameControllerAddMappingsFromFile((config.data.res_path + "gamecontrollerdb.txt").c_str()) == -1)
        std::cout << "Unable to load controller mapping" << std::endl;

    // Initialize timer and video systems
    // Force feedback is optional: some SDL builds (the browser's, for one) don't have it.
    if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC) == -1 &&
        SDL_Init(SDL_INIT_TIMER | SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) == -1)
    {
        std::cerr << "SDL Initialization Failed: " << SDL_GetError() << std::endl;
        return 1;
    }

#ifdef __ANDROID__
    crashlog::watch_app_events();
    if (!android_last_report.empty())
    {
        const std::string msg = android_last_report +
            "\n\nThis report is also saved as " + android_data_dir + "/last-crash.txt";
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "CannonBall", msg.c_str(), NULL);
    }
#endif

    // Load patched widescreen tilemaps
    if (!omusic.load_widescreen_map(config.data.res_path))
        std::cout << "Unable to load widescreen tilemaps" << std::endl;

    // Initialize SDL Video
    config.set_fps(config.video.fps);
    if (!video.init(&roms, &config.video))
        quit_func(1);

    // Initialize SDL Audio
    audio.init();

#ifdef __ANDROID__
    // On-screen controls on touchscreen devices; hidden while a gamepad is connected.
    touch_controls.set_enabled(SDL_GetNumTouchDevices() > 0);
#endif

    state = config.menu.enabled ? STATE_INIT_MENU : STATE_INIT_GAME;

    // Initalize SDL Controls
    input.init(config.controls.pad_id,
               config.controls.keyconfig, config.controls.padconfig, 
               config.controls.analog,    config.controls.axis, config.controls.invert, config.controls.asettings);

    if (config.controls.haptic) 
        config.controls.haptic = forcefeedback::init(config.controls.max_force, config.controls.min_force, config.controls.force_duration);
        
    // Populate menus
    menu = new Menu();
    menu->populate();
#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(web_frame, 0, 1);   // The browser calls web_frame(); doesn't return
#else
    main_loop();  // Loop until we quit the app
#endif

    // Never Reached
    return 0;
}
