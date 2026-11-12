/***************************************************************************
    On-Screen Touch Controls.

    A simple overlay for touchscreen devices (Android phones and tablets)
    when no gamepad is connected. It has two layouts:

    In game:    steering left/right, accelerator, brake, low/high gear,
                coin, start and menu.
    In menus:   a D-pad (up/down/left/right), select and back.

    Touches are fed into the existing digital controls (Input::keys).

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
    enum Layout { LAYOUT_GAME, LAYOUT_MENU };

    enum ControlId
    {
        // Game layout
        C_LEFT, C_RIGHT, C_GAS, C_BRAKE, C_LO, C_HI, C_COIN, C_START, C_MENU,
        // Menu layout
        C_M_UP, C_M_DOWN, C_M_LEFT, C_M_RIGHT, C_M_SELECT, C_M_BACK,
        C_COUNT
    };

    static constexpr float START_GAP = 0.03f;  // Gap between buttons, in screen heights

    enum Arrow { ARROW_NONE, ARROW_LEFT, ARROW_RIGHT, ARROW_UP, ARROW_DOWN };

    struct Control
    {
        float x, y, w, h;   // Normalised window coordinates (0..1)
        const char* label;  // Text label, or NULL for an arrow
        Arrow arrow;
        Layout layout;      // Layout the control belongs to
        bool shown;
    };

    struct Finger
    {
        SDL_FingerID id;
        int control;        // -1 when not on a control
    };

    static const int NUM_KEYS = 15;  // Size of Input::keys

    bool   enabled;
    int    screen_w, screen_h;
    Layout layout_mode;

    Control controls[C_COUNT];
    std::vector<Finger> fingers;

    bool pressed[C_COUNT];          // Current touch state per control
    uint8_t tapped[C_COUNT];        // Frames a new touch still counts as pressed after release
    bool drawn_pressed[C_COUNT];    // State the overlay image was drawn with
    bool applied[NUM_KEYS];         // State last written to Input::keys
    uint32_t held_since[C_COUNT];   // For auto-repeat of the menu up/down buttons
    bool gear_low_latch;            // For the cabinet "hold to shift" gear mode

    std::vector<uint8_t> image;
    int  image_w, image_h;
    bool image_dirty;

    void layout();
    void update_shown();
    int  hit_test(float x, float y) const;
    void update_pressed();
    bool down(int control) const;
    bool repeat(int control, uint32_t now) const;
    void rasterise();

    void fill_rounded(int x, int y, int w, int h, int r, uint32_t rgba);
    void stroke_rounded(int x, int y, int w, int h, int r, int t, uint32_t rgba);
    void fill_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgba);
    void draw_arrow(Arrow arrow, int x, int y, int w, int h, uint32_t rgba);
    void draw_text(const char* s, int cx, int cy, int scale, uint32_t rgba);
    void put(int x, int y, uint32_t rgba);
};

extern TouchControls touch_controls;
