#ifndef MMU_H
#define MMU_H

#include <array>
#include <cstdint>
#include <string>
#include "state.h"

class Cartridge;
class PPU;
class APU;
class Timer;
class Joypad;
struct Interrupts;

// Memory map
// 0000-7FFF  Cartridge ROM
// 8000-9FFF  VRAM
// A000-BFFF  Cartridge RAM
// C000-DFFF  WRAM
// E000-FDFF  Echo of C000-DDFF
// FE00-FE9F  OAM
// FF00-FF7F  I/O
// FF80-FFFE  HRAM
// FFFF       IE

class MMU {
public:
    MMU(Cartridge& cart, PPU& ppu, APU& apu, Timer& timer, Joypad& joypad, Interrupts& ints);

    // CPU accesses, these follow the same restrictions as the real bus
    // (no VRAM while drawing, and OAM DMA ties up the bus it reads from)
    uint8_t read(uint16_t addr) const;
    void write(uint16_t addr, uint8_t val);

    // Reads memory without any restrictions, for the debugger and tests
    uint8_t debugRead(uint16_t addr) const { return readBus(addr, false); }

    // Moves the rest of the hardware forward by one M-cycle (4 T-cycles)
    void tick();
    uint64_t getCycles() const { return cycles; }

    // Bytes the game sent over the link port, test ROMs print their results here
    const std::string& getSerialOutput() const { return serialOutput; }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    uint8_t readBus(uint16_t addr, bool cpu) const;
    uint8_t readIO(uint16_t addr) const;
    void writeIO(uint16_t addr, uint8_t val);
    void stepDMA();
    bool dmaBlocks(uint16_t addr) const;
    void stepSerial(uint16_t counterBefore);

    Cartridge& cart;
    PPU& ppu;
    APU& apu;
    Timer& timer;
    Joypad& joypad;
    Interrupts& ints;

    std::array<uint8_t, 0x2000> wram{};
    std::array<uint8_t, 0x7F> hram{};
    uint64_t cycles = 0;

    // OAM DMA copies one byte per M-cycle after a short start delay
    uint8_t dmaReg = 0xFF;
    bool dmaActive = false;
    int dmaIndex = 0;
    uint16_t dmaSource = 0;
    int dmaStartDelay = 0;
    uint16_t dmaNextSource = 0;

    // Serial port, internal clock only since nothing is plugged in
    uint8_t sb = 0x00;
    uint8_t sc = 0x7E;
    int serialBits = 0;  // bits left in the current transfer
    std::string serialOutput;
};

#endif