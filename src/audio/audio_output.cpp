#include "audio_output.h"
#include <iostream>

// About 93 ms of stereo audio at 44.1kHz
const size_t BUFFER_FLOATS = 8192;

AudioOutput::~AudioOutput() {
    close();
}

bool AudioOutput::open(int requestedRate) {
    // The callback thread has to be stopped before the buffer is touched
    close();

    buffer.assign(BUFFER_FLOATS, 0.0f);
    mask = BUFFER_FLOATS - 1;
    readPos = 0;
    writePos = 0;

    SDL_AudioSpec want{};
    SDL_AudioSpec got{};
    want.freq = requestedRate;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = callback;
    want.userdata = this;

    // Let SDL pick the rate the device wants but convert the format for us,
    // the APU is told the real rate afterwards
    device = SDL_OpenAudioDevice(nullptr, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (device == 0) {
        std::cerr << "Error: SDL_OpenAudioDevice failed: " << SDL_GetError() << "\n";
        return false;
    }

    sampleRate = got.freq;
    SDL_PauseAudioDevice(device, 0);
    return true;
}

void AudioOutput::close() {
    if (device) {
        SDL_CloseAudioDevice(device);
        device = 0;
    }
}

void AudioOutput::push(const float* data, size_t count) {
    size_t w = writePos.load(std::memory_order_relaxed);
    size_t r = readPos.load(std::memory_order_acquire);
    size_t space = buffer.size() - (w - r);

    // Keep left/right pairs together
    count &= ~static_cast<size_t>(1);
    if (count > space) count = space & ~static_cast<size_t>(1);

    for (size_t i = 0; i < count; ++i)
        buffer[(w + i) & mask] = data[i];

    writePos.store(w + count, std::memory_order_release);
}

void AudioOutput::pull(float* out, size_t count) {
    size_t r = readPos.load(std::memory_order_relaxed);
    size_t w = writePos.load(std::memory_order_acquire);
    size_t available = w - r;
    size_t n = count < available ? count : available;

    for (size_t i = 0; i < n; ++i)
        out[i] = buffer[(r + i) & mask];

    if (n >= 2) {
        lastLeft = out[n - 2];
        lastRight = out[n - 1];
    }

    // Underrun: hold the last sample instead of dropping to 0, it pops less
    for (size_t i = n; i + 1 < count; i += 2) {
        out[i] = lastLeft;
        out[i + 1] = lastRight;
    }

    readPos.store(r + n, std::memory_order_release);
}

void AudioOutput::callback(void* userdata, Uint8* stream, int len) {
    AudioOutput* self = static_cast<AudioOutput*>(userdata);
    self->pull(reinterpret_cast<float*>(stream), len / sizeof(float));
}

double AudioOutput::getFillLevel() const {
    size_t w = writePos.load(std::memory_order_acquire);
    size_t r = readPos.load(std::memory_order_acquire);
    return static_cast<double>(w - r) / buffer.size();
}