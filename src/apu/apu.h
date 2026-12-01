#ifndef APU_H
#define APU_H

#include <array>
#include <cstdint>
#include <vector>
#include "state.h"

class APU {
public:
    APU();

    void tick(int cycles);

    // FF10-FF3F
    uint8_t readReg(uint16_t addr) const;
    void writeReg(uint16_t addr, uint8_t val);

    // The frontend nudges this a bit to keep its audio buffer from running dry or overflowing
    void setSampleRate(double rate);

    // Interleaved stereo (left, right) generated since the last clear
    const std::vector<float>& getSamples() const { return samples; }
    void clearSamples() { samples.clear(); }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    struct Channel {
        bool enabled = false;
        bool dacOn = false;
        int length = 0;
        bool lengthEnabled = false;
        int freq = 0;      // 11 bit frequency from NRx3/NRx4
        int timer = 0;     // T-cycles until the next waveform step
        int position = 0;  // duty step for pulse, sample index for wave
        int volume = 0;
        int envPeriod = 0;
        int envTimer = 0;
        bool envUp = false;
    };

    void catchUp();
    void powerOff();
    void writeControl(int i, uint8_t val);
    void trigger(int i);
    void stepFrameSequencer();
    void clockLength();
    void clockEnvelope();
    void clockSweep();
    int sweepCalc();
    void runChannels(int cycles);
    int channelOutput(int i) const;
    void outputSample();

    std::array<uint8_t, 0x30> regs{}; // raw register values, wave RAM starts at 0x20
    Channel ch[4];
    bool power = true;
    int pendingCycles = 0; // cycles the channels haven't been run for yet
    int frameSeqTimer = 0;
    int frameSeqStep = 0;

    // Channel 1 sweep
    int sweepShadow = 0;
    int sweepTimer = 0;
    bool sweepEnabled = false;
    bool sweepNegated = false;

    uint16_t lfsr = 0x7FFF;

    double sampleRate = 44100.0;
    double sampleTimer = 0.0;
    float chargeFactor = 0.0f;
    float capacitorL = 0.0f;
    float capacitorR = 0.0f;
    std::vector<float> samples;
};

#endif