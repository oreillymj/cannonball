/***************************************************************************
    SDL Audio Code.
    
    This is the SDL specific audio code.
    If porting to a non-SDL platform, you would need to replace this class.
    
    It runs the sound program and the PCM and YM chips on the audio thread,
    mixes them and outputs the result. See audio.cpp.

    Originally based upon code from the Atari800 emulator project.
    Copyright (c) 1998-2008 Atari800 development team
***************************************************************************/

#pragma once

#include "globals.hpp"
#include <SDL.h>

#ifdef COMPILE_SOUND_CODE

struct wav_t {
    uint8_t loaded;
    int16_t *data;
    uint32_t pos;
    uint32_t length;
};

class Audio
{
public:
    Audio();
    ~Audio();

    void init();
    void start_audio();
    void stop_audio();
    void load_wav(const char* filename);
    void clear_wav();

    // Sound generation time per sound tick since the last call (microseconds)
    void get_stats(int* avg_us, int* peak_us);

    // Called by the SDL audio callback (audio thread): fill 'frames' stereo frames.
    void fill(int16_t* out, int frames);

    // Stereo. Could be changed, requires some recoding.
    static const uint32_t CHANNELS = 2;

private:
	// Enable/Disable Sound
	bool sound_enabled;

    // Samples per callback. Sound is generated on demand in the callback, so this only sets
    // the output latency (1024 at 48kHz = 21ms per buffer).
    static const uint32_t SAMPLES  = 1024;

    // One generated sound tick (1/125s), stereo interleaved, and how much of it has been sent.
    // Audio thread only.
    int16_t* slice;
    int      slice_frames;
    int      slice_pos;
    double   slice_acc;     // Fractional frames carried between ticks
    void     generate_slice();

    // Generation timing (audio thread; read with the device locked)
    uint64_t gen_us_total;
    uint32_t gen_us_peak;
    uint32_t gen_count;

    wav_t wavfile;

    // SDL2 audio device
    SDL_AudioDeviceID dev;
};
#else
class Audio
{
public:
    // Enable/Disable Sound
    bool sound_enabled = false;

    Audio() {}
    ~Audio() {}

    void init() {}
    void start_audio() {}
    void stop_audio() {}
    void get_stats(int* avg_us, int* peak_us) { *avg_us = *peak_us = 0; }
    void load_wav(const char* filename);
    void clear_wav() {}
};
#endif
