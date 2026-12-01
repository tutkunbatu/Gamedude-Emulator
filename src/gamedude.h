#ifndef GAMEDUDE_H
#define GAMEDUDE_H

#include <string>
#include <vector>
#include "memory/interrupts.h"
#include "cartridge/cartridge.h"
#include "ppu/ppu.h"
#include "apu/apu.h"
#include "timer/timer.h"
#include "joypad/joypad.h"
#include "memory/mmu.h"
#include "cpu/cpu.h"

const int CPU_FREQUENCY = 4194304;
const int CYCLES_PER_FRAME = 70224; // 154 lines * 456 dots

class Gamedude {
public:
    Gamedude();

    // The parts hold references to each other, a copy would still point at the original
    Gamedude(const Gamedude&) = delete;
    Gamedude& operator=(const Gamedude&) = delete;
    Gamedude(Gamedude&&) = delete;
    Gamedude& operator=(Gamedude&&) = delete;

    // Only once per Gamedude
    bool loadROM(const std::string& path);

    // Runs until the next VBlank, or one frame worth of cycles if the LCD is off
    void runFrame();

    void buttonDown(Button btn) { joypad.press(btn); }
    void buttonUp(Button btn) { joypad.release(btn); }
    void releaseAllButtons() { joypad.releaseAll(); }

    // Battery RAM goes to <rom name>.sav
    bool loadBattery();
    bool saveBattery();

    bool saveState(const std::string& path) const;
    bool loadState(const std::string& path);

    // Same as above but in memory
    std::vector<uint8_t> serialize() const;
    bool deserialize(const std::vector<uint8_t>& data);

    const uint8_t* getFramebuffer() const { return ppu.getFramebuffer(); }
    APU& getAPU() { return apu; }
    Cartridge& getCartridge() { return cart; }
    const CPU& getCPU() const { return cpu; }
    const std::string& getSerialOutput() const { return mmu.getSerialOutput(); }
    uint64_t getCycles() const { return mmu.getCycles(); }
    // Reads memory without spending any cycles
    uint8_t peek(uint16_t addr) const { return mmu.debugRead(addr); }

private:
    void writeState(StateWriter& w) const;
    void readState(StateReader& r);

    std::string romPath;

    // Order matters, everything below takes references to the ones above it
    Interrupts ints;
    Cartridge cart;
    PPU ppu;
    APU apu;
    Timer timer;
    Joypad joypad;
    MMU mmu;
    CPU cpu;
};

#endif