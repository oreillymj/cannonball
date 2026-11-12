/***************************************************************************
    On-Screen Touch Controls.

    See touchcontrols.hpp.
***************************************************************************/

#include <algorithm>
#include <cmath>
#include <cstring>

#include "sdl2/touchcontrols.hpp"
#include "sdl2/input.hpp"
#include "engine/oinputs.hpp"
#include "frontend/config.hpp"
#include "main.hpp"

TouchControls touch_controls;

// Overlay colours (R, G, B, A packed as 0xRRGGBBAA)
static const uint32_t COL_FILL      = 0x00000060;
static const uint32_t COL_FILL_DOWN = 0xFFFFFF80;
static const uint32_t COL_EDGE      = 0xFFFFFFB0;
static const uint32_t COL_LABEL     = 0xFFFFFFE8;

// The overlay is rasterised at half the screen resolution and scaled up.
static const int OVERLAY_DIVISOR = 2;

// Menu up/down auto-repeat while held (milliseconds)
static const uint32_t REPEAT_DELAY = 400;
static const uint32_t REPEAT_RATE  = 110;

// Minimum number of frames a touch counts as pressed (see apply)
static const uint8_t TAP_FRAMES = 2;

// ------------------------------------------------------------------------------------------------
// 5x7 bitmap font for the button labels. Each row is 5 bits, bit 4 = leftmost pixel.
// ------------------------------------------------------------------------------------------------
struct Glyph { char c; uint8_t rows[7]; };

static const Glyph FONT[] =
{
    { 'A', { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E } },
    { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } },
    { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } },
    { 'N', { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
    { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } },
    { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } },
};

static const uint8_t* find_glyph(char c)
{
    for (size_t i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++)
        if (FONT[i].c == c) return FONT[i].rows;
    return NULL;
}

// ------------------------------------------------------------------------------------------------

TouchControls::TouchControls()
{
    enabled     = false;
    screen_w    = 16;
    screen_h    = 9;
    layout_mode = LAYOUT_MENU;
    image_w     = image_h = 0;
    image_dirty = true;
    gear_low_latch = false;

    memset(pressed, 0, sizeof(pressed));
    memset(tapped, 0, sizeof(tapped));
    memset(drawn_pressed, 0, sizeof(drawn_pressed));
    memset(applied, 0, sizeof(applied));
    memset(held_since, 0, sizeof(held_since));
    memset(controls, 0, sizeof(controls));
    layout();
}

void TouchControls::set_enabled(bool e)
{
    enabled = e;
    if (!enabled)
        release_all();
}

bool TouchControls::visible() const
{
    return enabled && !input.gamepad;
}

void TouchControls::set_screen_size(int width, int height)
{
    if (width <= 0 || height <= 0) return;
    screen_w = width;
    screen_h = height;
    layout();
}

// ------------------------------------------------------------------------------------------------
// Layouts. Sizes are based on the screen height so the buttons stay square and thumb sized.
//
// In game:                                       In menus:
//
//   [COIN] [START]               [MENU]       (COIN hidden with free play;
//                                                START takes its place)                [ ^ ]
//                          [ LO  ] [ HI  ]                             [BACK] [SELECT]
//   [ <  ] [  > ]          [BRAKE] [ GAS ]          [ < ] [ v ] [ > ]
// ------------------------------------------------------------------------------------------------
void TouchControls::layout()
{
    const float aspect = (float) screen_w / (float) screen_h;

    // Units relative to screen height, converted to normalised x with the aspect ratio.
    const float m  = 0.04f;    // Margin
    const float g  = START_GAP; // Gap
    const float b  = 0.27f;    // Big button size
    const float gh = 0.16f;    // Gear button height
    const float sw = 0.20f;    // Small button width
    const float sh = 0.11f;    // Small button height
    const float d  = 0.20f;    // Menu D-pad button size
    const float dg = 0.025f;   // Menu D-pad gap

    const float right = aspect;   // Right edge in height units
    const float by    = 1.0f - m - b;
    const float dy    = 1.0f - m - d;

    #define SETC(id, L, X, Y, W, H, TEXT, ARROW) \
        controls[id].x = (X) / aspect; controls[id].y = (Y); \
        controls[id].w = (W) / aspect; controls[id].h = (H); \
        controls[id].label = (TEXT); controls[id].arrow = (ARROW); \
        controls[id].layout = (L);

    // Game
    SETC(C_LEFT,  LAYOUT_GAME, m,                   by,          b,  b,  NULL,    ARROW_LEFT);
    SETC(C_RIGHT, LAYOUT_GAME, m + b + g,           by,          b,  b,  NULL,    ARROW_RIGHT);
    SETC(C_GAS,   LAYOUT_GAME, right - m - b,       by,          b,  b,  "GAS",   ARROW_NONE);
    SETC(C_BRAKE, LAYOUT_GAME, right - m - 2*b - g, by,          b,  b,  "BRAKE", ARROW_NONE);
    SETC(C_HI,    LAYOUT_GAME, right - m - b,       by - g - gh, b,  gh, "HI",    ARROW_NONE);
    SETC(C_LO,    LAYOUT_GAME, right - m - 2*b - g, by - g - gh, b,  gh, "LO",    ARROW_NONE);
    SETC(C_COIN,  LAYOUT_GAME, m,                   m,           sw, sh, "COIN",  ARROW_NONE);
    SETC(C_START, LAYOUT_GAME, m + sw + g,          m,           sw, sh, "START", ARROW_NONE);
    SETC(C_MENU,  LAYOUT_GAME, right - m - sw,      m,           sw, sh, "MENU",  ARROW_NONE);

    // Menus
    SETC(C_M_LEFT,   LAYOUT_MENU, m,                   dy,          d, d, NULL,     ARROW_LEFT);
    SETC(C_M_DOWN,   LAYOUT_MENU, m + d + dg,          dy,          d, d, NULL,     ARROW_DOWN);
    SETC(C_M_RIGHT,  LAYOUT_MENU, m + 2 * (d + dg),    dy,          d, d, NULL,     ARROW_RIGHT);
    SETC(C_M_UP,     LAYOUT_MENU, m + d + dg,          dy - d - dg, d, d, NULL,     ARROW_UP);
    SETC(C_M_SELECT, LAYOUT_MENU, right - m - b,       by,          b, b, "SELECT", ARROW_NONE);
    SETC(C_M_BACK,   LAYOUT_MENU, right - m - 2*b - g, by,          b, b, "BACK",   ARROW_NONE);

    #undef SETC

    update_shown();
    image_dirty = true;
}

// Show the controls of the current layout. Gear buttons are hidden with automatic gears.
// COIN is hidden with free play, where the game ignores coins (START alone starts a game),
// and START moves into its place.
void TouchControls::update_shown()
{
    const bool auto_gears = config.controls.gear == config.controls.GEAR_AUTO;
    const bool freeplay   = config.engine.freeplay;

    const float start_x = freeplay ? controls[C_COIN].x
                                   : controls[C_COIN].x + controls[C_COIN].w + START_GAP * screen_h / screen_w;
    if (controls[C_START].x != start_x)
    {
        controls[C_START].x = start_x;
        image_dirty = true;
    }

    for (int i = 0; i < C_COUNT; i++)
    {
        bool shown = controls[i].layout == layout_mode;
        if ((i == C_LO || i == C_HI) && auto_gears)
            shown = false;
        if (i == C_COIN && freeplay)
            shown = false;

        if (controls[i].shown != shown)
        {
            controls[i].shown = shown;
            image_dirty = true;
        }
    }
}

int TouchControls::hit_test(float x, float y) const
{
    // Slightly enlarge the hit areas so near misses still register.
    const float pad_y = 0.015f;
    const float pad_x = pad_y * screen_h / screen_w;

    for (int i = 0; i < C_COUNT; i++)
    {
        const Control& c = controls[i];
        if (!c.shown) continue;
        if (x >= c.x - pad_x && x <= c.x + c.w + pad_x &&
            y >= c.y - pad_y && y <= c.y + c.h + pad_y)
            return i;
    }
    return -1;
}

// ------------------------------------------------------------------------------------------------
// Touch handling. A finger can slide between controls (e.g. from left to right steering).
// ------------------------------------------------------------------------------------------------
void TouchControls::handle_event(const SDL_Event* event)
{
    if (!visible()) return;

    const SDL_TouchFingerEvent& tf = event->tfinger;

    std::vector<Finger>::iterator it = fingers.begin();
    for (; it != fingers.end(); ++it)
        if (it->id == tf.fingerId) break;

    switch (event->type)
    {
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        {
            const int control = hit_test(tf.x, tf.y);
            if (it == fingers.end())
            {
                if (event->type == SDL_FINGERMOTION) break;   // Not tracking this finger
                Finger f;
                f.id = tf.fingerId;
                f.control = control;
                fingers.push_back(f);
            }
            else
            {
                it->control = control;
            }
            break;
        }

        case SDL_FINGERUP:
            if (it != fingers.end())
                fingers.erase(it);
            break;
    }

    update_pressed();
}

void TouchControls::release_all()
{
    fingers.clear();
    memset(tapped, 0, sizeof(tapped));
    update_pressed();
}

void TouchControls::update_pressed()
{
    bool now[C_COUNT];
    memset(now, 0, sizeof(now));
    for (size_t i = 0; i < fingers.size(); i++)
        if (fingers[i].control >= 0)
            now[fingers[i].control] = true;

    const uint32_t ticks = SDL_GetTicks();
    for (int i = 0; i < C_COUNT; i++)
        if (now[i] && !pressed[i])
        {
            held_since[i] = ticks;
            tapped[i]     = TAP_FRAMES;
        }

    memcpy(pressed, now, sizeof(pressed));

    if (memcmp(pressed, drawn_pressed, sizeof(pressed)) != 0)
        image_dirty = true;
}

// Held button with auto-repeat: on for the first REPEAT_DELAY, then pulses on and off,
// so menus that react to new presses keep stepping.
bool TouchControls::repeat(int control, uint32_t now) const
{
    if (!pressed[control]) return tapped[control] > 0;
    const uint32_t held = now - held_since[control];
    if (held < REPEAT_DELAY) return true;
    return ((held - REPEAT_DELAY) / REPEAT_RATE) % 2 == 1;
}

// ------------------------------------------------------------------------------------------------
// Feed the touch state into Input. Keys are only written when the touch state changes, so a
// keyboard used at the same time keeps working.
//
// A quick tap can start and end between two frames, and the game only reads its controls every
// other frame at 60fps. So a new touch counts as pressed for at least TAP_FRAMES frames, even if
// the finger has already lifted; otherwise quick taps are lost.
// ------------------------------------------------------------------------------------------------
bool TouchControls::down(int control) const
{
    return pressed[control] || tapped[control] > 0;
}

void TouchControls::apply()
{
    // Game layout while playing (including attract mode); menu layout everywhere else.
    const bool in_game = cannonball::state == cannonball::STATE_GAME ||
                         cannonball::state == cannonball::STATE_INIT_GAME;
    const Layout wanted = in_game ? LAYOUT_GAME : LAYOUT_MENU;
    if (wanted != layout_mode)
    {
        layout_mode = wanted;
        release_all();      // Fingers were on the other layout's buttons
    }
    update_shown();

    const bool active = visible();
    if (!active && !fingers.empty())
        release_all();

    bool want[NUM_KEYS];
    memset(want, 0, sizeof(want));

    if (active && layout_mode == LAYOUT_GAME)
    {
        want[Input::LEFT]  = down(C_LEFT);
        want[Input::RIGHT] = down(C_RIGHT);
        want[Input::ACCEL] = down(C_GAS);
        want[Input::BRAKE] = down(C_BRAKE);
        want[Input::COIN]  = down(C_COIN);
        want[Input::START] = down(C_START);
        want[Input::MENU]  = down(C_MENU);

        // Gears: LO / HI select a gear directly, whatever the configured gear mode.
        const int  gear_mode = config.controls.gear;
        const bool lo = controls[C_LO].shown && down(C_LO);
        const bool hi = controls[C_HI].shown && down(C_HI);

        if (gear_mode == config.controls.GEAR_SEPARATE)
        {
            // Gear 1 = low, Gear 2 = high
            want[Input::GEAR1] = lo;
            want[Input::GEAR2] = hi;
        }
        else if (gear_mode == config.controls.GEAR_PRESS)
        {
            // Cabinet shifter: low gear while Gear 1 is held.
            if (lo) gear_low_latch = true;
            if (hi) gear_low_latch = false;
            want[Input::GEAR1] = gear_low_latch;
        }
        else if (gear_mode == config.controls.GEAR_BUTTON)
        {
            // Toggle mode: press Gear 1 only when the requested gear differs from the current
            // one (oinputs.gear: false = low, true = high). Released once it has changed.
            want[Input::GEAR1] = (lo && oinputs.gear) || (hi && !oinputs.gear);
        }
    }
    else if (active && layout_mode == LAYOUT_MENU)
    {
        const uint32_t now = SDL_GetTicks();
        want[Input::UP]    = repeat(C_M_UP, now);
        want[Input::DOWN]  = repeat(C_M_DOWN, now);
        want[Input::LEFT]  = down(C_M_LEFT);      // Time trial course select
        want[Input::RIGHT] = down(C_M_RIGHT);
        want[Input::START] = down(C_M_SELECT);
        want[Input::MENU]  = down(C_M_BACK);      // Back one level
    }

    for (int k = 0; k < NUM_KEYS; k++)
    {
        if (want[k] != applied[k])
        {
            input.keys[k] = want[k];
            applied[k]    = want[k];
        }
    }
    for (int i = 0; i < C_COUNT; i++)
        if (tapped[i] > 0)
            tapped[i]--;
}

// ------------------------------------------------------------------------------------------------
// Rendering
// ------------------------------------------------------------------------------------------------
bool TouchControls::get_overlay(const uint8_t** rgba, int* width, int* height)
{
    const int w = std::max(1, screen_w / OVERLAY_DIVISOR);
    const int h = std::max(1, screen_h / OVERLAY_DIVISOR);
    if (w != image_w || h != image_h)
    {
        image_w = w;
        image_h = h;
        image.assign((size_t) w * h * 4, 0);
        image_dirty = true;
    }

    const bool changed = image_dirty;
    if (image_dirty)
    {
        rasterise();
        memcpy(drawn_pressed, pressed, sizeof(pressed));
        image_dirty = false;
    }

    *rgba   = &image[0];
    *width  = image_w;
    *height = image_h;
    return changed;
}

void TouchControls::put(int x, int y, uint32_t c)
{
    if (x < 0 || y < 0 || x >= image_w || y >= image_h) return;
    uint8_t* p = &image[((size_t) y * image_w + x) * 4];
    p[0] = (c >> 24) & 0xFF;
    p[1] = (c >> 16) & 0xFF;
    p[2] = (c >> 8)  & 0xFF;
    p[3] = c & 0xFF;
}

static bool inside_rounded(int px, int py, int x, int y, int w, int h, int r)
{
    if (px < x || py < y || px >= x + w || py >= y + h) return false;
    const int cx = px < x + r ? x + r : (px >= x + w - r ? x + w - r - 1 : px);
    const int cy = py < y + r ? y + r : (py >= y + h - r ? y + h - r - 1 : py);
    const int dx = px - cx, dy = py - cy;
    return dx * dx + dy * dy <= r * r;
}

void TouchControls::fill_rounded(int x, int y, int w, int h, int r, uint32_t c)
{
    for (int py = y; py < y + h; py++)
        for (int px = x; px < x + w; px++)
            if (inside_rounded(px, py, x, y, w, h, r))
                put(px, py, c);
}

void TouchControls::stroke_rounded(int x, int y, int w, int h, int r, int t, uint32_t c)
{
    const int ri = std::max(0, r - t);
    for (int py = y; py < y + h; py++)
        for (int px = x; px < x + w; px++)
            if (inside_rounded(px, py, x, y, w, h, r) &&
                !inside_rounded(px, py, x + t, y + t, w - 2 * t, h - 2 * t, ri))
                put(px, py, c);
}

void TouchControls::fill_triangle(float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
    const int minx = (int) std::floor(std::min(x0, std::min(x1, x2)));
    const int maxx = (int) std::ceil (std::max(x0, std::max(x1, x2)));
    const int miny = (int) std::floor(std::min(y0, std::min(y1, y2)));
    const int maxy = (int) std::ceil (std::max(y0, std::max(y1, y2)));

    for (int py = miny; py <= maxy; py++)
    {
        for (int px = minx; px <= maxx; px++)
        {
            const float fx = px + 0.5f, fy = py + 0.5f;
            const float e0 = (x1 - x0) * (fy - y0) - (y1 - y0) * (fx - x0);
            const float e1 = (x2 - x1) * (fy - y1) - (y2 - y1) * (fx - x1);
            const float e2 = (x0 - x2) * (fy - y2) - (y0 - y2) * (fx - x2);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0))
                put(px, py, c);
        }
    }
}

void TouchControls::draw_arrow(Arrow arrow, int x, int y, int w, int h, uint32_t c)
{
    const float cx = x + w * 0.5f, cy = y + h * 0.5f;
    const float s  = std::min(w, h) * 0.22f;

    switch (arrow)
    {
        case ARROW_LEFT:  fill_triangle(cx - s, cy, cx + s * 0.7f, cy - s, cx + s * 0.7f, cy + s, c); break;
        case ARROW_RIGHT: fill_triangle(cx + s, cy, cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, c); break;
        case ARROW_UP:    fill_triangle(cx, cy - s, cx - s, cy + s * 0.7f, cx + s, cy + s * 0.7f, c); break;
        case ARROW_DOWN:  fill_triangle(cx, cy + s, cx - s, cy - s * 0.7f, cx + s, cy - s * 0.7f, c); break;
        default: break;
    }
}

void TouchControls::draw_text(const char* s, int cx, int cy, int scale, uint32_t c)
{
    const int len = (int) strlen(s);
    const int adv = 6 * scale;                       // 5 pixels + 1 spacing
    int x = cx - (len * adv - scale) / 2;
    const int y = cy - (7 * scale) / 2;

    for (int i = 0; i < len; i++, x += adv)
    {
        const uint8_t* rows = find_glyph(s[i]);
        if (rows == NULL) continue;
        for (int ry = 0; ry < 7; ry++)
            for (int rx = 0; rx < 5; rx++)
                if (rows[ry] & (0x10 >> rx))
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            put(x + rx * scale + sx, y + ry * scale + sy, c);
    }
}

void TouchControls::rasterise()
{
    std::fill(image.begin(), image.end(), 0);

    for (int i = 0; i < C_COUNT; i++)
    {
        const Control& c = controls[i];
        if (!c.shown) continue;

        const int x = (int) (c.x * image_w);
        const int y = (int) (c.y * image_h);
        const int w = (int) (c.w * image_w);
        const int h = (int) (c.h * image_h);
        const int r = std::min(w, h) / 5;
        const int t = std::max(2, std::min(w, h) / 40);

        fill_rounded(x, y, w, h, r, pressed[i] ? COL_FILL_DOWN : COL_FILL);
        stroke_rounded(x, y, w, h, r, t, COL_EDGE);

        if (c.label)
        {
            // Fit the label to the button: at most ~30% of its height and 80% of its width.
            const int len = (int) strlen(c.label);
            int scale = std::max(1, (int) (h * 0.30f / 7));
            while (scale > 1 && len * 6 * scale > w * 0.8f) scale--;
            draw_text(c.label, x + w / 2, y + h / 2, scale, COL_LABEL);
        }
        else
        {
            draw_arrow(c.arrow, x, y, w, h, COL_LABEL);
        }
    }
}
