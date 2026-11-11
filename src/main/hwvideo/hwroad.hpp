#pragma once

#include "stdint.hpp"

class HWRoad
{
public:
    HWRoad();
    ~HWRoad();

    void init(const uint8_t*, const bool hires);
    void write16(uint32_t adr, const uint16_t data);
    void write16(uint32_t* adr, const uint16_t data);
    void write32(uint32_t* adr, const uint32_t data);
    uint16_t read_road_control();
    void write_road_control(const uint8_t);
    // fg_rows is the mask from foreground_rows(): lines the road foreground repaints
    // in full this frame, so the background pass can skip them.
    void (HWRoad::*render_background)(uint16_t*, const uint8_t* fg_rows);
    void (HWRoad::*render_foreground)(uint16_t*);

    // Fills out[S16_HEIGHT] (one entry per lo-res line): 1 if render_foreground will
    // overwrite every pixel of that line this frame (both hi-res rows in hi-res mode).
    // Anything drawn there before the road foreground (sky fill, tile layers) is never
    // seen. Pass enabled = false when render_foreground won't be called.
    void foreground_rows(uint8_t* out, bool enabled) const;
  
private:
    uint8_t road_control;
    uint16_t color_offset1;
    uint16_t color_offset2;
    uint16_t color_offset3;
    int32_t x_offset;

    static const uint16_t ROAD_RAM_SIZE = 0x1000;
    static const uint16_t rom_size = 0x8000;

    // Decoded road graphics
    uint8_t roads[0x40200];

    // Two halves of RAM. Writes go to ram, rendering reads ramBuff, and
    // read_road_control() swaps the two pointers rather than the contents.
    uint16_t ram_store[2][ROAD_RAM_SIZE / 2];
    uint16_t* ram     = ram_store[0];
    uint16_t* ramBuff = ram_store[1];

    void decode_road(const uint8_t*);
    void render_background_lores(uint16_t*, const uint8_t* fg_rows);
    void render_foreground_lores(uint16_t*);
    void render_background_hires(uint16_t*, const uint8_t* fg_rows);
    void render_foreground_hires(uint16_t*);
};

extern HWRoad hwroad;