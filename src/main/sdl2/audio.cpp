/***************************************************************************
    SDL Audio Code.
    
    This is the SDL specific audio code.
    If porting to a non-SDL platform, you would need to replace this class.
    
    It takes the output from the PCM and YM chips, mixes them and then
    outputs appropriately.
    
    In order to achieve seamless audio, when audio is enabled the framerate
    is adjusted to essentially sync the video to the audio output.
    
    This is based upon code from the Atari800 emulator project.
    Copyright (c) 1998-2008 Atari800 development team
***************************************************************************/

#include <iostream>
#include <cstring>
#include <vector>
#include <cmath>
#include <SDL.h>

#include "sdl2/audio.hpp"
#include "frontend/config.hpp" // fps
#include "engine/audio/osoundint.hpp"

#ifdef COMPILE_SOUND_CODE

/* ----------------------------------------------------------------------------
   SDL Sound Implementation & Callback Function
   ----------------------------------------------------------------------------*/

// Note that these variables are accessed by two separate threads.
uint8_t* dsp_buffer;
static int dsp_buffer_bytes;
static int dsp_write_pos;
static int dsp_read_pos;
static int callbacktick;     // tick at which callback occured
static int bytes_per_sample; // Number of bytes per sample entry (usually 4 bytes if stereo and 16-bit sound)
static bool refilling;       // Ran dry: hold the last sample until the buffer has refilled

// Buffered audio to keep beyond one callback. It starts at SND_DELAY milliseconds and grows by
// MARGIN_STEP_MS each time the buffer runs dry, up to MARGIN_MAX_MS. A device that keeps up
// (a phone) keeps the low latency. One that sometimes misses frames (a Fire TV Stick) gets the
// cushion it needs: each slow frame adds less than a frame's worth of sound, so a few in a row
// empty a small buffer. The learned margin is kept when the audio restarts.
static const int MARGIN_STEP_MS = 20;
static const int MARGIN_MAX_MS  = 120;
static int margin_ms = 0;
static volatile int margin_bytes;
static int callbacks_run;    // Since the audio (re)started. The device always drains the buffer
static int startup_callbacks;// once as it starts (in the first quarter second), which doesn't
                             // mean the game is too slow.

// Drift correction (see Audio::tick)
static const double DRIFT_BYTES_PER_SAMPLE = 1024.0; // Level error per sample added / removed a frame
static const double DRIFT_MAX = 0.01;     // At most 1% faster or slower
static double smooth_gap;                 // Buffered bytes, averaged over recent frames
static double rs_pos;                     // Resampler: input position, relative to this frame
static int16_t rs_prev[2];                // Resampler: last input sample of the previous frame
static std::vector<int16_t> drift_buffer;

// SDL Audio Callback Function
extern void fill_audio(void *udata, Uint8 *stream, int len);

// ----------------------------------------------------------------------------

Audio::Audio()
{
	sound_enabled = false;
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

        // SDL Audio Properties
        SDL_AudioSpec desired, obtained;

        desired.freq     = config.sound.rate;
        desired.format   = AUDIO_S16SYS;
        desired.channels = CHANNELS;
        desired.samples  = SAMPLES;
        desired.callback = fill_audio;
        desired.userdata = NULL;
	
	    // SDL2 block
	    dev = SDL_OpenAudioDevice(NULL, 0, &desired, &obtained, /*SDL_AUDIO_ALLOW_FORMAT_CHANGE*/0);
	    if (dev == 0)
	    {
            std::cout << "Error opening audio device: " << SDL_GetError() << std::endl;
            return;
        }

        if (desired.samples != obtained.samples) 
        {
            std::cout << "Error initalizing audio: number of samples not supported." << std::endl
                      << "Please compare desired vs obtained. Look at what audio driver SDL2 is using." << std::endl;
	        return;
	    }

        bytes_per_sample = CHANNELS * (BITS / 8);
        if (margin_ms == 0)
            margin_ms = SND_DELAY;
        margin_bytes     = ((config.sound.rate * margin_ms) / 1000) * bytes_per_sample;
        startup_callbacks = config.sound.rate / 4 / SAMPLES;

        // Start Audio
        sound_enabled = true;

        // how many fragments in the dsp buffer
        const int DSP_BUFFER_FRAGS = 5;
        int max_margin_samps = (config.sound.rate * MARGIN_MAX_MS) / 1000;
        int dsp_buffer_samps = SAMPLES * DSP_BUFFER_FRAGS + max_margin_samps;
        dsp_buffer_bytes = CHANNELS * dsp_buffer_samps * (BITS / 8);
        dsp_buffer = new uint8_t[dsp_buffer_bytes];

        // Create Buffer For Mixing
        uint16_t buffer_size = (config.sound.rate / config.fps) * CHANNELS;
        mix_buffer = new uint16_t[buffer_size];

        clear_buffers();
        clear_wav();

        SDL_PauseAudioDevice(dev,0);
    }
}

void Audio::clear_buffers()
{
    dsp_read_pos  = 0;
    dsp_write_pos = margin_bytes + SAMPLES * bytes_per_sample;
    avg_gap = 0.0;
    gap_est = 0;

    for (int i = 0; i < dsp_buffer_bytes; i++)
        dsp_buffer[i] = 0;

    uint16_t buffer_size = (config.sound.rate / config.fps) * CHANNELS;
    for (int i = 0; i < buffer_size; i++)
        mix_buffer[i] = 0;

    callbacktick = 0;
    refilling = false;
    callbacks_run = 0;
    smooth_gap = dsp_write_pos;
    rs_pos = -1.0;
    rs_prev[0] = rs_prev[1] = 0;
}

void Audio::stop_audio()
{
    if (sound_enabled)
    {
        sound_enabled = false;

        SDL_PauseAudioDevice(dev,1);
        SDL_CloseAudioDevice(dev);

        delete[] dsp_buffer;
        delete[] mix_buffer;
    }
}

void Audio::pause_audio()
{
    if (sound_enabled)
    {
        SDL_PauseAudioDevice(dev,1);
    }
}

void Audio::resume_audio()
{
    if (sound_enabled)
    {
        clear_buffers();
        SDL_PauseAudioDevice(dev,0);
    }
}

// Called every frame to update the audio.
//
// dsp_buffer and its positions are shared with fill_audio(), which SDL runs on its audio
// thread while holding the device lock. They must only be changed while holding that lock:
// SDL_LockAudioDevice(dev). (SDL_LockAudio() only locks the legacy device 1, which is never
// the device SDL_OpenAudioDevice() returns, so it did nothing here. The game thread could then
// rebase the positions in the middle of a callback, leaving the read position ahead of the
// write position: the next callback copied a negative length and wrote past SDL's buffer.)
//
// Drift correction: each frame adds 1/60th of a second of sound, so the amount buffered only
// stays level if frames come at exactly 60Hz. With V-Sync they come at the display's rate,
// which is never exactly that: on a 60.2Hz display the buffer fills until the game has to
// wait for room every frame (adding lag and judder); on a 59.9Hz display it runs dry. So each
// frame's sound is resampled a little faster or slower to steer the level to its target: more
// the further off it is, up to 1%. It settles at the rate the display needs (about 0.5% on a
// phone measured at 60.2Hz), a pitch change too small to hear. Resampling interpolates between
// samples and carries over from frame to frame, so it adds no clicks; dropping or repeating
// whole samples did, which could be heard on sharp sounds such as speech and tyre squeals.
// (With timer-based pacing, adjust_speed() keeps the level in range by changing the frame rate
// instead, and the target here is the middle of its range, so this rarely acts.)
void Audio::tick()
{
    int bytes_written = 0;
    int newpos;
    double bytes_per_ms;

    if (!sound_enabled) return;

    // Update audio streams from PCM & YM Devices
    osoundint.pcm->stream_update();
    osoundint.ym->stream_update();

    // Get the audio buffers we've just output
    int16_t *pcm_buffer = osoundint.pcm->get_buffer();
    int16_t *ym_buffer  = osoundint.ym->get_buffer();
    int16_t *wav_buffer = wavfile.data;

    int samples_written = osoundint.pcm->buffer_size;

    // And mix them into the mix_buffer
    for (int i = 0; i < samples_written; i++)
    {
        int32_t mix_data = wav_buffer[wavfile.pos] + pcm_buffer[i] + ym_buffer[i];

        // Clip mix data
        if (mix_data > INT16_MAX) mix_data = INT16_MAX;
        else if (mix_data < INT16_MIN) mix_data = INT16_MIN;

        mix_buffer[i] = mix_data;

        // Loop wav files
        if (++wavfile.pos >= wavfile.length)
            wavfile.pos = 0;
    }

    // Cast mix_buffer to a byte array, to align it with internal SDL format 
    uint8_t* mbuf8 = (uint8_t*) mix_buffer;

    // produce samples from the sound emulation
    bytes_per_ms = (bytes_per_sample) * (config.sound.rate/1000.0);
    bytes_written = (BITS == 8 ? samples_written : samples_written*2);
    
    SDL_LockAudioDevice(dev);

    // this is the gap as of the most recent callback
    int gap = dsp_write_pos - dsp_read_pos;
    // an estimation of the current gap, adding time since then
    double drift = 0.0;
    if (callbacktick != 0)
    {
        gap_est = (int) (gap - (bytes_per_ms)*(SDL_GetTicks() - callbacktick));

        // Drift correction (see above): samples to add (+) or remove (-) this frame
        smooth_gap += 0.05 * (gap_est - smooth_gap);
        const double target = margin_bytes + (SND_SPREAD * config.sound.rate / 2000) * bytes_per_sample;
        drift = (target - smooth_gap) / DRIFT_BYTES_PER_SAMPLE;
    }

    {
        const int frames = samples_written / CHANNELS;
        const double limit = frames * DRIFT_MAX;
        if (drift >  limit) drift =  limit;
        if (drift < -limit) drift = -limit;

        // Linear interpolation. Input position -1 is the last sample of the previous frame, so
        // the output is continuous. With no correction this is an exact copy, one sample late.
        const double step = frames / (frames + drift);
        drift_buffer.resize((size_t) (frames + limit + 2) * CHANNELS);
        const int16_t* in  = (int16_t*) mix_buffer;
        int16_t* out = &drift_buffer[0];
        const size_t max_out = drift_buffer.size() / CHANNELS;
        size_t n = 0;
        double pos = rs_pos;
        while (pos < frames - 1 && n < max_out)
        {
            const int    i    = (int) floor(pos);
            const double frac = pos - i;
            for (int c = 0; c < (int) CHANNELS; c++)
            {
                const int a = i < 0 ? rs_prev[c] : in[i * CHANNELS + c];
                const int b = in[(i + 1) * CHANNELS + c];
                out[n * CHANNELS + c] = (int16_t) (a + (b - a) * frac);
            }
            n++;
            pos += step;
        }
        rs_pos = pos - frames;
        for (int c = 0; c < (int) CHANNELS; c++)
            rs_prev[c] = in[(frames - 1) * CHANNELS + c];

        mbuf8 = (uint8_t*) out;
        bytes_written = (int) (n * CHANNELS * (BITS / 8));
    }

    // if there isn't enough room...
    while (gap + bytes_written > dsp_buffer_bytes) 
    {
        // then we allow the callback to run..
        SDL_UnlockAudioDevice(dev);
        // and delay until it runs and allows space.
        SDL_Delay(1);
        SDL_LockAudioDevice(dev);
        //printf("sound buffer overflow:%d %d\n",gap, dsp_buffer_bytes);
        gap = dsp_write_pos - dsp_read_pos;
    }
    // now we copy the data into the buffer and adjust the positions
    newpos = dsp_write_pos + bytes_written;
    if (newpos/dsp_buffer_bytes == dsp_write_pos/dsp_buffer_bytes) 
    {
        // no wrap
        memcpy(dsp_buffer+(dsp_write_pos%dsp_buffer_bytes), mbuf8, bytes_written);
    }
    else 
    {
        // wraps
        int first_part_size = dsp_buffer_bytes - (dsp_write_pos%dsp_buffer_bytes);
        memcpy(dsp_buffer+(dsp_write_pos%dsp_buffer_bytes), mbuf8, first_part_size);
        memcpy(dsp_buffer, mbuf8+first_part_size, bytes_written-first_part_size);
    }
    dsp_write_pos = newpos;

    // Sound callback has not yet been called
    if (callbacktick == 0)
        dsp_read_pos += bytes_written;

    while (dsp_read_pos > dsp_buffer_bytes) 
    {
        dsp_write_pos -= dsp_buffer_bytes;
        dsp_read_pos -= dsp_buffer_bytes;
    }
    SDL_UnlockAudioDevice(dev);
}

// Adjust the speed of the emulator, based on audio streaming performance.
// This ensures that we avoid pops and crackles (in theory). 
double Audio::adjust_speed()
{
    if (!sound_enabled)
        return 1.0;

    double alpha = 2.0 / (1.0+40.0);
    int gap_too_small;
    int gap_too_large;
    static bool inited = false;

    if (!inited) 
    {
        inited = true;
        avg_gap = gap_est;
    }
    else 
    {
        avg_gap = avg_gap + alpha * (gap_est - avg_gap);
    }

    gap_too_small = margin_bytes;
    gap_too_large = margin_bytes + (SND_SPREAD * config.sound.rate * bytes_per_sample)/1000;
    
    if (avg_gap < gap_too_small) 
    {
        double speed = 0.9;
        return speed;
    }
    if (avg_gap > gap_too_large)
    {
        double speed = 1.1;
        return speed;
    }
    return 1.0;
}

// Empty Wav Buffer
static int16_t EMPTY_BUFFER[] = {0, 0, 0, 0};

void Audio::load_wav(const char* filename)
{
    if (sound_enabled)
    {
        clear_wav();

        // Load Wav File
        SDL_AudioSpec wave;
    
        uint8_t *data;
        uint32_t length;

        pause_audio();

        if( SDL_LoadWAV(filename, &wave, &data, &length) == NULL)
        {
            wavfile.loaded = 0;
            resume_audio();
            std::cout << "Could not load wav: " << filename << std::endl;
            return;
        }
        
        SDL_LockAudioDevice(dev);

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

            wavfile.data = (int16_t*) cvt.buf;
            wavfile.length = cvt.len_cvt / 2;
            wavfile.pos = 0;
            wavfile.loaded = 1;
        }
        // No Conversion Needed
        else
        {
            SDL_FreeWAV(data);
            wavfile.data = (int16_t*) data_vol;
            wavfile.length = length / 2;
            wavfile.pos = 0;
            wavfile.loaded = 2;
        }

        resume_audio();
        SDL_UnlockAudioDevice(dev);
    }
}

void Audio::clear_wav()
{
    if (wavfile.loaded)
    {
        if (wavfile.loaded == 1)
            free(wavfile.data);
        else
            delete[] wavfile.data;        
    }

    wavfile.length = 1;
    wavfile.data   = EMPTY_BUFFER;
    wavfile.pos    = 0;
    wavfile.loaded = false;
}

// SDL Audio Callback Function
//
// Called when the audio device is ready for more data.
//
// stream:  A pointer to the audio buffer to be filled
// len:     The length (in bytes) of the audio buffer

void fill_audio(void *udata, Uint8 *stream, int len)
{
    int gap;
    int newpos;
    int underflow_amount = 0;
#define MAX_SAMPLE_SIZE 4
    static char last_bytes[MAX_SAMPLE_SIZE];

    gap = dsp_write_pos - dsp_read_pos;
    if (gap < 0)        // Never expected; play silence-like repeats rather than read garbage
        gap = 0;

    // After running dry, wait until the buffer holds a full callback plus the normal margin
    // before playing again. Otherwise the buffer stays almost empty and every small delay in
    // the game loop is heard as a gap. That happens when the audio restarts (changing the
    // frame rate, for example): the device pulls several callbacks at once to fill its own
    // buffer. With V-Sync the game can't run faster to catch up, so without this the sound
    // can stay choppy for seconds, or for good on a display slightly slower than 60Hz.
    if (refilling)
    {
        if (gap < len + margin_bytes)
        {
            for (int i = 0; i + bytes_per_sample <= len; i += bytes_per_sample)
                memcpy(stream + i, last_bytes, bytes_per_sample);
            callbacktick = SDL_GetTicks();
            return;
        }
        refilling = false;
    }

    if (gap < len) 
    {
        // Ran dry: refill before playing on, and keep a bigger cushion from now on
        refilling = true;
        if (margin_ms < MARGIN_MAX_MS && callbacks_run > startup_callbacks)
        {
            margin_ms += MARGIN_STEP_MS;
            margin_bytes = ((config.sound.rate * margin_ms) / 1000) * bytes_per_sample;
            SDL_Log("Audio ran dry: buffering %dms from now on", margin_ms);
        }
        underflow_amount = len - gap;
        len = gap;
    }
    newpos = dsp_read_pos + len;

    // No Wrap
    if (newpos/dsp_buffer_bytes == dsp_read_pos/dsp_buffer_bytes) 
    {
        memcpy(stream, dsp_buffer + (dsp_read_pos%dsp_buffer_bytes), len);
    }
    // Wrap
    else 
    {
        int first_part_size = dsp_buffer_bytes - (dsp_read_pos%dsp_buffer_bytes);
        memcpy(stream,  dsp_buffer + (dsp_read_pos%dsp_buffer_bytes), first_part_size);
        memcpy(stream + first_part_size, dsp_buffer, len - first_part_size);
    }
    // Save the last sample as we may need it to fill underflow
    if (gap >= bytes_per_sample) 
    {
        memcpy(last_bytes, stream + len - bytes_per_sample, bytes_per_sample);
    }
    // Just repeat the last good sample if underflow
    if (underflow_amount > 0 ) 
    {
        int i;
        for (i = 0; i < underflow_amount/bytes_per_sample; i++) 
        {
            memcpy(stream + len +i*bytes_per_sample, last_bytes, bytes_per_sample);
        }
    }
    dsp_read_pos = newpos;

    callbacks_run++;
    // Record the tick at which the callback occured.
    callbacktick = SDL_GetTicks();
}

#endif
