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
    enabled  = false;
    screen_w = 16;
    screen_h = 9;
    image_w  = image_h = 0;
    image_dirty = true;
    gear_low_latch = false;
    drawn_gear_mode = -1;

    memset(pressed, 0, sizeof(pressed));
    memset(drawn_pressed, 0, sizeof(drawn_pressed));
    memset(applied, 0, sizeof(applied));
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
// Layout. Sizes are based on the screen height so the buttons stay square and thumb sized:
//
//   [COIN] [START]                                   [MENU]
//
//                                           [ LO  ] [ HI  ]
//   [ <  ] [  > ]                           [BRAKE] [ GAS ]
// ------------------------------------------------------------------------------------------------
void TouchControls::layout()
{
    const float aspect = (float) screen_w / (float) screen_h;

    // Units relative to screen height, converted to normalised x with the aspect ratio.
    const float m  = 0.04f;    // Margin
    const float g  = 0.03f;    // Gap
    const float b  = 0.27f;    // Big button size
    const float gh = 0.16f;    // Gear button height
    const float sw = 0.20f;    // Small button width
    const float sh = 0.11f;    // Small button height

    #define SETC(id, X, Y, W, H, L) \
        controls[id].x = (X) / aspect; controls[id].y = (Y); \
        controls[id].w = (W) / aspect; controls[id].h = (H); \
        controls[id].label = (L); controls[id].shown = true;

    const float right = aspect;   // Right edge in height units
    const float by    = 1.0f - m - b;

    SETC(C_LEFT,  m,                  by,            b,  b,  NULL);
    SETC(C_RIGHT, m + b + g,          by,            b,  b,  NULL);
    SETC(C_GAS,   right - m - b,      by,            b,  b,  "GAS");
    SETC(C_BRAKE, right - m - 2*b - g, by,           b,  b,  "BRAKE");
    SETC(C_HI,    right - m - b,      by - g - gh,   b,  gh, "HI");
    SETC(C_LO,    right - m - 2*b - g, by - g - gh,  b,  gh, "LO");
    SETC(C_COIN,  m,                  m,             sw, sh, "COIN");
    SETC(C_START, m + sw + g,         m,             sw, sh, "START");
    SETC(C_MENU,  right - m - sw,     m,             sw, sh, "MENU");

    #undef SETC

    image_dirty = true;
}

int TouchControls::hit_test(float x, float y) const
{
    // Slightly enlarge the hit areas so near misses still register.
    const float pad_y = 0.02f;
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
    update_pressed();
}

void TouchControls::update_pressed()
{
    memset(pressed, 0, sizeof(pressed));
    for (size_t i = 0; i < fingers.size(); i++)
        if (fingers[i].control >= 0)
            pressed[fingers[i].control] = true;

    if (memcmp(pressed, drawn_pressed, sizeof(pressed)) != 0)
        image_dirty = true;
}

// ------------------------------------------------------------------------------------------------
// Feed the touch state into Input. Keys are only written when the touch state changes, so a
// keyboard used at the same time keeps working.
// ------------------------------------------------------------------------------------------------
void TouchControls::set_key(int control, int key, bool state)
{
    if (applied[control] != state)
    {
        input.keys[key] = state;
        applied[control] = state;
    }
}

void TouchControls::apply()
{
    const bool active = visible();
    if (!active && !fingers.empty())
        release_all();

    // Gear buttons are hidden when using automatic gears.
    const int gear_mode = config.controls.gear;
    const bool show_gears = gear_mode != config.controls.GEAR_AUTO;
    if (controls[C_LO].shown != show_gears || gear_mode != drawn_gear_mode)
    {
        controls[C_LO].shown = controls[C_HI].shown = show_gears;
        drawn_gear_mode = gear_mode;
        image_dirty = true;
    }

    set_key(C_LEFT,  Input::LEFT,  active && pressed[C_LEFT]);
    set_key(C_RIGHT, Input::RIGHT, active && pressed[C_RIGHT]);
    set_key(C_GAS,   Input::ACCEL, active && pressed[C_GAS]);
    set_key(C_BRAKE, Input::BRAKE, active && pressed[C_BRAKE]);
    set_key(C_COIN,  Input::COIN,  active && pressed[C_COIN]);
    set_key(C_START, Input::START, active && pressed[C_START]);
    set_key(C_MENU,  Input::MENU,  active && pressed[C_MENU]);

    // Gears: LO / HI select a gear directly, whatever the configured gear mode.
    // Only during gameplay, as Gear 1 also selects menu items.
    const bool in_game = cannonball::state == cannonball::STATE_GAME;
    const bool lo = active && in_game && show_gears && pressed[C_LO];
    const bool hi = active && in_game && show_gears && pressed[C_HI];

    if (gear_mode == config.controls.GEAR_SEPARATE)
    {
        // Gear 1 = low, Gear 2 = high
        set_key(C_LO, Input::GEAR1, lo);
        set_key(C_HI, Input::GEAR2, hi);
    }
    else if (gear_mode == config.controls.GEAR_PRESS)
    {
        // Cabinet shifter: low gear while Gear 1 is held.
        if (lo) gear_low_latch = true;
        if (hi) gear_low_latch = false;
        set_key(C_LO, Input::GEAR1, active && in_game && gear_low_latch);
    }
    else if (gear_mode == config.controls.GEAR_BUTTON)
    {
        // Toggle mode: press Gear 1 only when the requested gear differs from the current
        // one (oinputs.gear: false = low, true = high). Released again once it has changed.
        const bool toggle = (lo && oinputs.gear) || (hi && !oinputs.gear);
        set_key(C_LO, Input::GEAR1, toggle);
    }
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
            // Steering arrow
            const float cx = x + w * 0.5f, cy = y + h * 0.5f;
            const float s  = std::min(w, h) * 0.22f;
            if (i == C_LEFT)
                fill_triangle(cx - s, cy, cx + s * 0.7f, cy - s, cx + s * 0.7f, cy + s, COL_LABEL);
            else
                fill_triangle(cx + s, cy, cx - s * 0.7f, cy - s, cx - s * 0.7f, cy + s, COL_LABEL);
        }
    }
}
