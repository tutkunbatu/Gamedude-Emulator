#ifndef AUDIO_OUTPUT_H
#define AUDIO_OUTPUT_H

#include <SDL2/SDL.h>
#include <atomic>
#include <cstddef>
#include <vector>

// The ring buffer only works without locks if the positions are lock free atomics
static_assert(std::atomic<size_t>::is_always_lock_free, "size_t atomics need to be lock free");

// Sends samples to SDL's audio thread through a lock free ring buffer.
// Only one thread pushes (the emulator) and only one pulls (SDL), so
// two atomic positions are all the synchronization needed.
class AudioOutput {
public:
    ~AudioOutput();

    bool open(int requestedRate);
    void close();

    // Interleaved stereo floats, whatever doesn't fit is dropped
    void push(const float* data, size_t count);

    int getSampleRate() const { return sampleRate; }
    // 0 = empty, 1 = full
    double getFillLevel() const;

private:
    static void callback(void* userdata, Uint8* stream, int len);
    void pull(float* out, size_t count);

    SDL_AudioDeviceID device = 0;
    int sampleRate = 44100;

    // Size is a power of two so wrapping is a mask. The positions only ever
    // count up, the difference between them is how much is buffered.
    std::vector<float> buffer;
    size_t mask = 0;
    std::atomic<size_t> readPos{0};
    std::atomic<size_t> writePos{0};
    float lastLeft = 0.0f;
    float lastRight = 0.0f;
};

#endif