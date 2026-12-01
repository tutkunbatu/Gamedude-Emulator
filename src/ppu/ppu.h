#ifndef PPU_H
#define PPU_H

#include <array>
#include <cstdint>
#include "state.h"

struct Interrupts;

const int SCREEN_WIDTH = 160;
const int SCREEN_HEIGHT = 144;

class PPU {
public:
    PPU(Interrupts& ints);

    void tick(int cycles);

    // FF40-FF4B
    uint8_t readReg(uint16_t addr) const;
    void writeReg(uint16_t addr, uint8_t val);

    // What the CPU sees. While the PPU is drawing (mode 3) VRAM is locked, and
    // OAM is locked during both the OAM scan and drawing (modes 2 and 3).
    uint8_t cpuReadVRAM(uint16_t addr) const { return vramLocked() ? 0xFF : vram[addr & 0x1FFF]; }
    void cpuWriteVRAM(uint16_t addr, uint8_t val) { if (!vramLocked()) vram[addr & 0x1FFF] = val; }
    uint8_t cpuReadOAM(uint16_t addr) const { return oamLocked() ? 0xFF : oam[addr - 0xFE00]; }
    void cpuWriteOAM(uint16_t addr, uint8_t val) { if (!oamLocked()) oam[addr - 0xFE00] = val; }

    // OAM DMA and the debugger go around the locks
    uint8_t readVRAM(uint16_t addr) const { return vram[addr & 0x1FFF]; }
    uint8_t readOAM(uint16_t addr) const { return oam[addr - 0xFE00]; }
    void dmaWriteOAM(int index, uint8_t val) { oam[index] = val; }

    // One byte per pixel, shade 0 (lightest) to 3 (darkest)
    const uint8_t* getFramebuffer() const { return framebuffer.data(); }

    // Set when the PPU enters VBlank
    bool isFrameReady() const { return frameReady; }
    void clearFrameReady() { frameReady = false; }
    bool isLCDOn() const { return lcdc & 0x80; }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    bool vramLocked() const { return (lcdc & 0x80) && mode == 3; }
    bool oamLocked() const { return (lcdc & 0x80) && mode >= 2; }
    void setMode(int newMode);
    void updateStatLine();
    void renderLine();
    void renderBackground(uint8_t* line);
    void renderWindow(uint8_t* line);
    void renderSprites(uint8_t* line);
    uint16_t tileRowAddr(uint8_t tile, int y) const;

    Interrupts& ints;

    std::array<uint8_t, 0x2000> vram{};
    std::array<uint8_t, 0xA0> oam{};
    std::array<uint8_t, SCREEN_WIDTH * SCREEN_HEIGHT> framebuffer{};
    std::array<uint8_t, SCREEN_WIDTH> bgColor{}; // BG color numbers of the current line, sprites need these

    uint8_t lcdc = 0x91;
    uint8_t stat = 0x00; // only the interrupt enable bits 3-6 are stored
    uint8_t scy = 0, scx = 0;
    uint8_t ly = 0, lyc = 0;
    uint8_t bgp = 0xFC, obp0 = 0xFF, obp1 = 0xFF;
    uint8_t wy = 0, wx = 0;

    int mode = 2;
    int dots = 0;              // position within the current line, 0-455
    int windowLine = 0;        // the window has its own line counter
    bool windowTriggered = false;
    bool statLine = false;     // STAT interrupt fires on the rising edge of this
    bool frameReady = false;
};

#endif