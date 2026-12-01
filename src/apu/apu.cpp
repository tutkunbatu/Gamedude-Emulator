#include "apu.h"
#include <cmath>

const int CPU_HZ = 4194304;

static const uint8_t DUTY[4][8] = {
    { 0, 0, 0, 0, 0, 0, 0, 1 }, // 12.5%
    { 1, 0, 0, 0, 0, 0, 0, 1 }, // 25%
    { 1, 0, 0, 0, 0, 1, 1, 1 }, // 50%
    { 0, 1, 1, 1, 1, 1, 1, 0 }, // 75%
};

static const int NOISE_DIVISOR[8] = { 8, 16, 32, 48, 64, 80, 96, 112 };

// Bits that read back as 1 for FF10-FF2F, unused registers read 0xFF
static const uint8_t READ_MASK[0x20] = {
    0x80, 0x3F, 0x00, 0xFF, 0xBF,
    0xFF, 0x3F, 0x00, 0xFF, 0xBF,
    0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
    0xFF, 0xFF, 0x00, 0x00, 0xBF,
    0x00, 0x00, 0x70,
    0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
};

APU::APU() {
    // Register values after the boot ROM
    const uint8_t init[0x17] = {
        0x80, 0xBF, 0xF3, 0xFF, 0xBF,
        0xFF, 0x3F, 0x00, 0xFF, 0xBF,
        0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
        0xFF, 0xFF, 0x00, 0x00, 0xBF,
        0x77, 0xF3, 0xF1,
    };
    for (int i = 0; i < 0x17; ++i) regs[i] = init[i];

    // Channel 1 is left on after the boot sound
    ch[0].enabled = true;
    ch[0].dacOn = true;

    setSampleRate(44100.0);
}

void APU::setSampleRate(double rate) {
    // Anything outside this would stall or flood the sample loop
    if (!std::isfinite(rate) || rate < 8000.0 || rate > 192000.0) return;
    sampleRate = rate;
    chargeFactor = static_cast<float>(std::pow(0.999958, CPU_HZ / rate));
}

void APU::tick(int cycles) {
    if (power) {
        pendingCycles += cycles;

        // 512 Hz
        frameSeqTimer += cycles;
        if (frameSeqTimer >= 8192) {
            frameSeqTimer -= 8192;
            catchUp();
            stepFrameSequencer();
        }
    }

    // Keep making samples while off so the output stream doesn't stall
    sampleTimer -= cycles;
    if (sampleTimer <= 0) {
        catchUp();
        while (sampleTimer <= 0) {
            sampleTimer += CPU_HZ / sampleRate;
            outputSample();
        }
    }
}

// The channel timers are only run when something needs their state: a sample
// going out, a frame sequencer step or a register write. Doing it every
// M-cycle was over a quarter of the total emulation time.
void APU::catchUp() {
    if (pendingCycles > 0) {
        runChannels(pendingCycles);
        pendingCycles = 0;
    }
}

void APU::stepFrameSequencer() {
    switch (frameSeqStep) {
        case 0:
        case 4:
            clockLength();
            break;
        case 2:
        case 6:
            clockLength();
            clockSweep();
            break;
        case 7:
            clockEnvelope();
            break;
    }
    frameSeqStep = (frameSeqStep + 1) & 7;
}

void APU::clockLength() {
    for (Channel& c : ch) {
        if (c.lengthEnabled && c.length > 0) {
            if (--c.length == 0) c.enabled = false;
        }
    }
}

void APU::clockEnvelope() {
    for (int i : { 0, 1, 3 }) {
        Channel& c = ch[i];
        if (c.envPeriod == 0) continue;
        if (--c.envTimer <= 0) {
            c.envTimer = c.envPeriod;
            if (c.envUp && c.volume < 15) c.volume++;
            else if (!c.envUp && c.volume > 0) c.volume--;
        }
    }
}

int APU::sweepCalc() {
    int delta = sweepShadow >> (regs[0x00] & 7);
    int f;
    if (regs[0x00] & 0x08) {
        f = sweepShadow - delta;
        sweepNegated = true;
    } else {
        f = sweepShadow + delta;
    }
    if (f > 2047) ch[0].enabled = false;
    return f;
}

void APU::clockSweep() {
    if (--sweepTimer > 0) return;

    int period = (regs[0x00] >> 4) & 7;
    sweepTimer = period ? period : 8;

    if (sweepEnabled && period) {
        int f = sweepCalc();
        if (f <= 2047 && (regs[0x00] & 7)) {
            sweepShadow = f;
            ch[0].freq = f;
            // Checked a second time with the new value, but not written back
            sweepCalc();
        }
    }
}

void APU::runChannels(int cycles) {
    for (int i = 0; i < 2; ++i) {
        Channel& c = ch[i];
        c.timer -= cycles;
        while (c.timer <= 0) {
            c.timer += (2048 - c.freq) * 4;
            c.position = (c.position + 1) & 7;
        }
    }

    Channel& wave = ch[2];
    wave.timer -= cycles;
    while (wave.timer <= 0) {
        wave.timer += (2048 - wave.freq) * 2;
        wave.position = (wave.position + 1) & 31;
    }

    Channel& noise = ch[3];
    int shift = regs[0x12] >> 4;
    noise.timer -= cycles;
    while (noise.timer <= 0) {
        noise.timer += NOISE_DIVISOR[regs[0x12] & 7] << shift;
        // Shift 14 and 15 stop the LFSR
        if (shift < 14) {
            int bit = (lfsr ^ (lfsr >> 1)) & 1;
            lfsr = (lfsr >> 1) | (bit << 14);
            if (regs[0x12] & 0x08) lfsr = (lfsr & ~0x40) | (bit << 6); // 7 bit mode
        }
    }
}

// Digital output of a channel, 0-15
int APU::channelOutput(int i) const {
    const Channel& c = ch[i];
    if (!c.enabled) return 0;

    switch (i) {
        case 0:
        case 1: {
            int duty = regs[i == 0 ? 0x01 : 0x06] >> 6;
            return DUTY[duty][c.position] ? c.volume : 0;
        }
        case 2: {
            uint8_t byte = regs[0x20 + c.position / 2];
            int sample = (c.position & 1) ? (byte & 0x0F) : (byte >> 4);
            int code = (regs[0x0C] >> 5) & 3; // 0 mute, 1 100%, 2 50%, 3 25%
            return code ? sample >> (code - 1) : 0;
        }
        default:
            return (lfsr & 1) ? 0 : c.volume;
    }
}

void APU::outputSample() {
    float left = 0.0f;
    float right = 0.0f;
    bool anyDac = false;

    if (power) {
        uint8_t panning = regs[0x15];
        for (int i = 0; i < 4; ++i) {
            if (!ch[i].dacOn) continue;
            anyDac = true;
            // DAC maps 0-15 to -1..1
            float v = channelOutput(i) / 7.5f - 1.0f;
            if (panning & (0x10 << i)) left += v;
            if (panning & (0x01 << i)) right += v;
        }
        uint8_t volume = regs[0x14];
        left *= (((volume >> 4) & 7) + 1) / 8.0f;
        right *= ((volume & 7) + 1) / 8.0f;
    }

    // High pass filter like the capacitor on the real output, removes the
    // DC offset so channels starting and stopping don't click
    float outL = 0.0f;
    float outR = 0.0f;
    if (anyDac) {
        outL = left - capacitorL;
        capacitorL = left - outL * chargeFactor;
        outR = right - capacitorR;
        capacitorR = right - outR * chargeFactor;
    }

    samples.push_back(outL * 0.25f);
    samples.push_back(outR * 0.25f);
}

void APU::trigger(int i) {
    Channel& c = ch[i];
    c.enabled = c.dacOn;

    if (c.length == 0) {
        c.length = (i == 2) ? 256 : 64;
        // Same quirk as enabling length below
        if (c.lengthEnabled && (frameSeqStep & 1)) c.length--;
    }

    switch (i) {
        case 0:
        case 1:
            c.timer = (2048 - c.freq) * 4;
            break;
        case 2:
            c.timer = (2048 - c.freq) * 2;
            c.position = 0;
            break;
        case 3:
            c.timer = NOISE_DIVISOR[regs[0x12] & 7] << (regs[0x12] >> 4);
            lfsr = 0x7FFF;
            break;
    }

    if (i != 2) {
        static const int ENVELOPE_REG[4] = { 0x02, 0x07, 0, 0x11 };
        uint8_t env = regs[ENVELOPE_REG[i]];
        c.volume = env >> 4;
        c.envUp = env & 0x08;
        c.envPeriod = env & 0x07;
        c.envTimer = c.envPeriod ? c.envPeriod : 8;
    }

    if (i == 0) {
        int period = (regs[0x00] >> 4) & 7;
        int shift = regs[0x00] & 7;
        sweepShadow = c.freq;
        sweepTimer = period ? period : 8;
        sweepEnabled = period || shift;
        sweepNegated = false;
        if (shift) sweepCalc();
    }
}

// NRx4: frequency high bits, length enable and trigger
void APU::writeControl(int i, uint8_t val) {
    Channel& c = ch[i];
    if (i != 3) c.freq = (c.freq & 0xFF) | ((val & 0x07) << 8);

    // Enabling length when the next frame sequencer step won't clock it
    // still clocks it once
    bool wasEnabled = c.lengthEnabled;
    c.lengthEnabled = val & 0x40;
    if (!wasEnabled && c.lengthEnabled && (frameSeqStep & 1) && c.length > 0) {
        if (--c.length == 0) c.enabled = false;
    }

    if (val & 0x80) trigger(i);
}

void APU::powerOff() {
    // Clears every register except wave RAM. Length counters survive on DMG.
    for (int i = 0; i < 0x17; ++i) regs[i] = 0;
    for (Channel& c : ch) {
        int length = c.length;
        c = Channel();
        c.length = length;
    }
    sweepShadow = 0;
    sweepTimer = 0;
    sweepEnabled = false;
    sweepNegated = false;
}

uint8_t APU::readReg(uint16_t addr) const {
    int idx = addr - 0xFF10;
    if (addr >= 0xFF30) return regs[idx];

    if (addr == 0xFF26) {
        uint8_t val = 0x70 | (power ? 0x80 : 0);
        for (int i = 0; i < 4; ++i) {
            if (ch[i].enabled) val |= 1 << i;
        }
        return val;
    }
    return regs[idx] | READ_MASK[idx];
}

void APU::writeReg(uint16_t addr, uint8_t val) {
    int idx = addr - 0xFF10;
    catchUp();

    if (addr >= 0xFF30) {
        regs[idx] = val;
        return;
    }

    if (addr == 0xFF26) {
        bool on = val & 0x80;
        if (power && !on) powerOff();
        if (!power && on) frameSeqStep = 0;
        power = on;
        return;
    }

    if (!power) {
        // DMG still lets the length counters be written while powered off
        switch (addr) {
            case 0xFF11: ch[0].length = 64 - (val & 0x3F); break;
            case 0xFF16: ch[1].length = 64 - (val & 0x3F); break;
            case 0xFF1B: ch[2].length = 256 - val; break;
            case 0xFF20: ch[3].length = 64 - (val & 0x3F); break;
        }
        return;
    }

    regs[idx] = val;

    switch (addr) {
        case 0xFF10:
            // Leaving subtract mode after a subtract calculation disables the channel
            if (!(val & 0x08) && sweepNegated) ch[0].enabled = false;
            break;

        case 0xFF11: ch[0].length = 64 - (val & 0x3F); break;
        case 0xFF16: ch[1].length = 64 - (val & 0x3F); break;
        case 0xFF1B: ch[2].length = 256 - val; break;
        case 0xFF20: ch[3].length = 64 - (val & 0x3F); break;

        // Upper 5 bits of NRx2 all zero means the DAC is off
        case 0xFF12:
        case 0xFF17:
        case 0xFF21: {
            int i = (addr == 0xFF12) ? 0 : (addr == 0xFF17) ? 1 : 3;
            ch[i].dacOn = val & 0xF8;
            if (!ch[i].dacOn) ch[i].enabled = false;
            break;
        }
        case 0xFF1A:
            ch[2].dacOn = val & 0x80;
            if (!ch[2].dacOn) ch[2].enabled = false;
            break;

        case 0xFF13: ch[0].freq = (ch[0].freq & 0x700) | val; break;
        case 0xFF18: ch[1].freq = (ch[1].freq & 0x700) | val; break;
        case 0xFF1D: ch[2].freq = (ch[2].freq & 0x700) | val; break;

        case 0xFF14: writeControl(0, val); break;
        case 0xFF19: writeControl(1, val); break;
        case 0xFF1E: writeControl(2, val); break;
        case 0xFF23: writeControl(3, val); break;
    }
}

void APU::saveState(StateWriter& w) const {
    w.write(regs);
    for (const Channel& c : ch) {
        w.write(c.enabled);
        w.write(c.dacOn);
        w.write(c.length);
        w.write(c.lengthEnabled);
        w.write(c.freq);
        w.write(c.timer);
        w.write(c.position);
        w.write(c.volume);
        w.write(c.envPeriod);
        w.write(c.envTimer);
        w.write(c.envUp);
    }
    w.write(power);
    w.write(pendingCycles);
    w.write(frameSeqTimer);
    w.write(frameSeqStep);
    w.write(sweepShadow);
    w.write(sweepTimer);
    w.write(sweepEnabled);
    w.write(sweepNegated);
    w.write(lfsr);
    // Output side, so the samples after loading continue exactly the same way
    w.write(sampleTimer);
    w.write(capacitorL);
    w.write(capacitorR);
}

void APU::loadState(StateReader& r) {
    r.read(regs);
    for (Channel& c : ch) {
        r.read(c.enabled);
        r.read(c.dacOn);
        r.read(c.length);
        r.read(c.lengthEnabled);
        r.read(c.freq);
        r.read(c.timer);
        r.read(c.position);
        r.read(c.volume);
        r.read(c.envPeriod);
        r.read(c.envTimer);
        r.read(c.envUp);

        // position and volume index tables, a bad freq would stall the timers
        if (c.freq < 0 || c.freq > 2047 || c.position < 0 || c.position > 31 ||
            c.volume < 0 || c.volume > 15 || c.length < 0 || c.length > 256 ||
            c.envPeriod < 0 || c.envPeriod > 7 || c.timer < -8192 || c.timer > (112 << 15))
            r.fail();
    }
    r.read(power);
    r.read(pendingCycles);
    r.read(frameSeqTimer);
    r.read(frameSeqStep);
    r.read(sweepShadow);
    r.read(sweepTimer);
    r.read(sweepEnabled);
    r.read(sweepNegated);
    r.read(lfsr);
    r.read(sampleTimer);
    r.read(capacitorL);
    r.read(capacitorR);

    if (ch[0].position > 7 || ch[1].position > 7 || pendingCycles < 0 || pendingCycles > 0x10000 ||
        frameSeqStep < 0 || frameSeqStep > 7 || frameSeqTimer < 0 || frameSeqTimer >= 8192 ||
        !std::isfinite(sampleTimer) || sampleTimer > CPU_HZ ||
        !std::isfinite(capacitorL) || !std::isfinite(capacitorR))
        r.fail();
}