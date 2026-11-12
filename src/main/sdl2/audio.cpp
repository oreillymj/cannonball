/***************************************************************************
    SDL Audio Code.

    This is the SDL specific audio code.
    If porting to a non-SDL platform, you would need to replace this class.

    It runs the sound program and the PCM and YM chips, mixes them and
    outputs the result.

    Threading: the sound is generated on SDL's audio thread, inside the
    callback, whenever the device needs more. That keeps it independent of
    the game's frame rate: a slow video frame (a busy GPU, a heavy scene)
    can no longer starve the audio, and V-Sync on a display that isn't
    exactly 60Hz no longer drifts it. This matches the arcade machine, where
    the sound program ran on its own Z80 at its own 125Hz tick. The game
    thread only queues sound commands (engine/audio/osoundint.hpp).
    Approach from CannonBall-SE (https://github.com/J1mbo/cannonball-se),
    which moved its sound generation to a separate thread.

    Originally based upon code from the Atari800 emulator project.
    Copyright (c) 1998-2008 Atari800 development team
***************************************************************************/

#include <iostream>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <SDL.h>

#include "sdl2/audio.hpp"
#include "frontend/config.hpp"
#include "engine/audio/osoundint.hpp"

#ifdef COMPILE_SOUND_CODE

// SDL Audio Callback Function
static void fill_audio(void *udata, Uint8 *stream, int len);

// ----------------------------------------------------------------------------

Audio::Audio()
{
	sound_enabled = false;
    dev           = 0;
    slice         = NULL;
    slice_frames  = slice_pos = 0;
    slice_acc     = 0.0;
    gen_us_total  = 0;
    gen_us_peak   = 0;
    gen_count     = 0;
    wavfile.loaded = 0;
    clear_wav();
}

Audio::~Audio()
{

}

void Audio::init()
{
    if (config.sound.enabled)
        start_audio();
}

void Audio::start_audio()
{
    if (!sound_enabled)
    {
        // Since many GNU/Linux distros are infected with PulseAudio, SDL2 could chose PA as first
	    // driver option before ALSA, and PA doesn't obbey our sample number requests, resulting
	    // in audio gaps, if we're on a GNU/Linux we force ALSA.
	    // Else we accept whatever SDL2 wants to give us or what the user specifies on SDL_AUDIODRIVER
	    // enviroment variable.
	    std::string platform = SDL_GetPlatform();

	    if (platform=="Linux")
        {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO)!= 0)
                std::cout << "Error initalizing audio subsystem: " << SDL_GetError() << std::endl;

	        if (SDL_AudioInit("alsa") != 0)
            {
		        std::cout << "Error initalizing audio using ALSA: " << SDL_GetError() << std::endl;
		        return;
	        }

	    }
	    else
        {
	        if(SDL_Init(SDL_INIT_AUDIO) == -1)
	        {
		        std::cout << "Error initalizing audio: " << SDL_GetError() << std::endl;
		        return;
	        }
	    }

        // One sound tick of stereo samples, plus one frame for the fractional part (see
        // generate_slice). Allocated before the device can call back.
        const int max_frames = config.sound.rate / OSoundInt::TICK_HZ + 1;
        slice        = new int16_t[max_frames * CHANNELS];
        slice_frames = slice_pos = 0;
        slice_acc    = 0.0;

        // SDL Audio Properties
        SDL_AudioSpec desired, obtained;

        desired.freq     = config.sound.rate;
        desired.format   = AUDIO_S16SYS;
        desired.channels = CHANNELS;
        desired.samples  = SAMPLES;
        desired.callback = fill_audio;
        desired.userdata = this;

	    // SDL2 block
	    dev = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, /*SDL_AUDIO_ALLOW_FORMAT_CHANGE*/0);
	    if (dev == 0)
	    {
            std::cout << "Error opening audio device: " << SDL_GetError() << std::endl;
            delete[] slice;
            slice = NULL;
            return;
        }

        // The callback generates whatever size SDL asks for, so a different buffer size only
        // changes the latency.
        if (desired.samples != obtained.samples)
            SDL_Log("Audio: asked for %d samples per callback, got %d", desired.samples, obtained.samples);

        // Start Audio
        sound_enabled = true;
        clear_wav();

        SDL_PauseAudioDevice(dev,0);
    }
}

void Audio::stop_audio()
{
    if (sound_enabled)
    {
        sound_enabled = false;

        SDL_PauseAudioDevice(dev,1);
        SDL_CloseAudioDevice(dev);   // waits for a running callback to finish
        dev = 0;

        delete[] slice;
        slice = NULL;
        clear_wav();
    }
}

// Generate one sound tick (1/125s): run the sound program once, then have both chips produce
// that tick's samples, and mix them (with any custom music) into 'slice'. Audio thread only.
void Audio::generate_slice()
{
    const Uint64 start = SDL_GetPerformanceCounter();

    // rate / 125 is not a whole number at every rate (44100 / 125 = 352.8), so alternate sizes
    // to keep the sound program's tempo exact.
    slice_acc += (double) config.sound.rate / OSoundInt::TICK_HZ;
    const int frames = (int) slice_acc;
    slice_acc -= frames;

    {
        std::lock_guard<std::recursive_mutex> lock(osoundint.mutex);

        if (osoundint.pcm == NULL || osoundint.ym == NULL)
        {
            // The game hasn't set the sound up yet
            memset(slice, 0, frames * CHANNELS * sizeof(int16_t));
        }
        else
        {
            osoundint.tick_audio();

            osoundint.pcm->set_frame_size(frames);
            osoundint.ym->set_frame_size(frames);
            osoundint.pcm->stream_update();
            osoundint.ym->stream_update();

            const int16_t* pcm_buffer = osoundint.pcm->get_buffer();
            const int16_t* ym_buffer  = osoundint.ym->get_buffer();
            const int samples = frames * CHANNELS;

            for (int i = 0; i < samples; i++)
            {
                int32_t mix_data = wavfile.data[wavfile.pos] + pcm_buffer[i] + ym_buffer[i];

                // Clip mix data
                if (mix_data > INT16_MAX) mix_data = INT16_MAX;
                else if (mix_data < INT16_MIN) mix_data = INT16_MIN;

                slice[i] = (int16_t) mix_data;

                // Loop wav files
                if (++wavfile.pos >= wavfile.length)
                    wavfile.pos = 0;
            }
        }
    }

    slice_frames = frames;
    slice_pos    = 0;

    // Timing, for the on-screen statistics
    const uint32_t us = (uint32_t) ((SDL_GetPerformanceCounter() - start) * 1000000 / SDL_GetPerformanceFrequency());
    gen_us_total += us;
    gen_count++;
    if (us > gen_us_peak) gen_us_peak = us;
}

// SDL Audio Callback Function. Runs on SDL's audio thread, with the device locked.
//
// stream:  A pointer to the audio buffer to be filled
// len:     The length (in bytes) of the audio buffer
static void fill_audio(void *udata, Uint8 *stream, int len)
{
    Audio* audio = (Audio*) udata;
    audio->fill((int16_t*) stream, len / (int) (Audio::CHANNELS * sizeof(int16_t)));
}

void Audio::fill(int16_t* out, int frames)
{
    while (frames > 0)
    {
        if (slice_pos >= slice_frames)
            generate_slice();

        const int n = std::min(frames, slice_frames - slice_pos);
        memcpy(out, slice + slice_pos * CHANNELS, n * CHANNELS * sizeof(int16_t));
        out       += n * CHANNELS;
        slice_pos += n;
        frames    -= n;
    }
}

// Sound generation time since the last call: average and worst per sound tick, in microseconds.
// A sound tick is 8ms of audio, so a few hundred microseconds is a few percent of one core.
void Audio::get_stats(int* avg_us, int* peak_us)
{
    if (dev) SDL_LockAudioDevice(dev);
    *avg_us  = gen_count ? (int) (gen_us_total / gen_count) : 0;
    *peak_us = (int) gen_us_peak;
    gen_us_total = gen_us_peak = 0;
    gen_count = 0;
    if (dev) SDL_UnlockAudioDevice(dev);
}

// Empty Wav Buffer
static int16_t EMPTY_BUFFER[] = {0, 0, 0, 0};

void Audio::load_wav(const char* filename)
{
    if (sound_enabled)
    {
        clear_wav();

        // Load and convert the file first: the sound keeps playing meanwhile.
        SDL_AudioSpec wave;

        uint8_t *data;
        uint32_t length;

        if( SDL_LoadWAV(filename, &wave, &data, &length) == NULL)
        {
            std::cout << "Could not load wav: " << filename << std::endl;
            return;
        }

        int16_t* wav_data;
        uint32_t wav_length;
        uint8_t  loaded;

        // Halve Volume Of Wav File
        uint8_t* data_vol = new uint8_t[length];
        SDL_MixAudioFormat(data_vol, data, wave.format, length, SDL_MIX_MAXVOLUME / 2);

        // WAV File Needs Conversion To Target Format
        if (wave.format != AUDIO_S16 || wave.channels != 2 || wave.freq != config.sound.rate)
        {
            SDL_AudioCVT cvt;
            SDL_BuildAudioCVT(&cvt, wave.format, wave.channels, wave.freq,
                                    AUDIO_S16,   CHANNELS,      config.sound.rate);

            cvt.buf = (uint8_t*) malloc(length*cvt.len_mult);
            memcpy(cvt.buf, data_vol, length);
            cvt.len = length;
            SDL_ConvertAudio(&cvt);
            SDL_FreeWAV(data);
            delete[] data_vol;

            wav_data   = (int16_t*) cvt.buf;
            wav_length = cvt.len_cvt / 2;
            loaded     = 1;
        }
        // No Conversion Needed
        else
        {
            SDL_FreeWAV(data);
            wav_data   = (int16_t*) data_vol;
            wav_length = length / 2;
            loaded     = 2;
        }

        // Then swap it in, with the audio thread held off.
        SDL_LockAudioDevice(dev);
        wavfile.data   = wav_data;
        wavfile.length = wav_length;
        wavfile.pos    = 0;
        wavfile.loaded = loaded;
        SDL_UnlockAudioDevice(dev);
    }
}

void Audio::clear_wav()
{
    // The audio thread reads wavfile while mixing: detach it first, then free it.
    if (dev) SDL_LockAudioDevice(dev);
    const uint8_t loaded = wavfile.loaded;
    int16_t* data        = wavfile.data;
    wavfile.length = 1;
    wavfile.data   = EMPTY_BUFFER;
    wavfile.pos    = 0;
    wavfile.loaded = 0;
    if (dev) SDL_UnlockAudioDevice(dev);

    if (loaded == 1)
        free(data);
    else if (loaded == 2)
        delete[] data;
}

#endif
