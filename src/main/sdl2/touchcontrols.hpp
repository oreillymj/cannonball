/***************************************************************************
    On-Screen Touch Controls.

    A simple overlay for touchscreen devices (Android phones and tablets)
    when no gamepad is connected: steering left/right, accelerator, brake,
    low/high gear, coin, start and menu.

    Touches are fed into the existing digital controls (Input::keys), so the
    menus can also be driven by touch: steer to move, accelerator to select.

    The overlay is rasterised into an RGBA image that the renderer draws over
    the game (see rendergles.cpp).
***************************************************************************/

#pragma once

#include <SDL.h>
#include <cstdint>
#include <vector>

class TouchControls
{
public:
    TouchControls();

    // Enable the overlay (e.g. only when a touchscreen is present).
    void set_enabled(bool enabled);

    // True when the overlay should be drawn and used:
    // enabled and no gamepad connected.
    bool visible() const;

    // Feed SDL touch events (SDL_FINGERDOWN / SDL_FINGERMOTION / SDL_FINGERUP).
    void handle_event(const SDL_Event* event);

    // Release all touches (e.g. when the app loses focus).
    void release_all();

    // Push the current touch state into the global Input. Call once per tick.
    void apply();

    // Renderer interface: set the screen size in pixels, then fetch the RGBA overlay.
    // get_overlay() returns true when the image changed since the last call.
    void set_screen_size(int width, int height);
    bool get_overlay(const uint8_t** rgba, int* width, int* height);

private:
    enum ControlId
    {
        C_LEFT, C_RIGHT, C_GAS, C_BRAKE, C_LO, C_HI, C_COIN, C_START, C_MENU,
        C_COUNT
    };

    struct Control
    {
        float x, y, w, h;   // Normalised window coordinates (0..1)
        const char* label;  // NULL for arrow buttons
        bool shown;
    };

    struct Finger
    {
        SDL_FingerID id;
        int control;        // -1 when not on a control
    };

    bool enabled;
    int  screen_w, screen_h;

    Control controls[C_COUNT];
    std::vector<Finger> fingers;

    bool pressed[C_COUNT];          // Current touch state per control
    bool drawn_pressed[C_COUNT];    // State the overlay image was drawn with
    bool applied[C_COUNT];          // State last written to Input
    bool gear_low_latch;            // For the cabinet "hold to shift" gear mode
    int  drawn_gear_mode;

    std::vector<uint8_t> image;
    int  image_w, image_h;
    bool image_dirty;

    void layout();
    int  hit_test(float x, float y) const;
    void update_pressed();
    void set_key(int control, int key, bool state);
    void rasterise();

    void fill_rounded(int x, int y, int w, int h, int r, uint32_t rgba);
    void stroke_rounded(int x, int y, int w, int h, int r, int t, uint32_t rgba);
    void fill_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgba);
    void draw_text(const char* s, int cx, int cy, int scale, uint32_t rgba);
    void put(int x, int y, uint32_t rgba);
};

extern TouchControls touch_controls;
