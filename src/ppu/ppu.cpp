#include "ppu.h"
#include "memory/interrupts.h"
#include <algorithm>

// Mode lengths in dots. Mode 3 really varies with sprites and scrolling,
// a fixed 172 is close enough for a scanline renderer.
const int OAM_SCAN_END = 80;
const int DRAWING_END = 80 + 172;
const int LINE_DOTS = 456;

PPU::PPU(Interrupts& ints) : ints(ints) {}

void PPU::tick(int cycles) {
    if (!(lcdc & 0x80)) return;

    dots += cycles;

    switch (mode) {
        case 2:
            if (dots >= OAM_SCAN_END) setMode(3);
            break;

        case 3:
            if (dots >= DRAWING_END) {
                renderLine();
                setMode(0);
            }
            break;

        case 0:
            if (dots >= LINE_DOTS) {
                dots -= LINE_DOTS;
                ly++;
                if (ly == SCREEN_HEIGHT) {
                    setMode(1);
                    ints.request(INT_VBLANK);
                    frameReady = true;
                } else {
                    setMode(2);
                }
            }
            break;

        case 1:
            if (dots >= LINE_DOTS) {
                dots -= LINE_DOTS;
                ly++;
                if (ly == 154) {
                    ly = 0;
                    windowLine = 0;
                    windowTriggered = false;
                    setMode(2);
                } else {
                    updateStatLine();
                }
            }
            break;
    }
}

void PPU::setMode(int newMode) {
    mode = newMode;
    updateStatLine();
}

// All STAT sources are ORed into one line, so a new source while
// another is already active doesn't fire a second interrupt
void PPU::updateStatLine() {
    // With the LCD off the line stays low
    bool line = (lcdc & 0x80) &&
                ((ly == lyc && (stat & 0x40)) ||
                 (mode == 0 && (stat & 0x08)) ||
                 (mode == 1 && (stat & 0x10)) ||
                 (mode == 2 && (stat & 0x20)));

    if (line && !statLine) ints.request(INT_STAT);
    statLine = line;
}

// BG and window tiles use LCDC bit 4 to pick between the two addressing modes
uint16_t PPU::tileRowAddr(uint8_t tile, int y) const {
    if (lcdc & 0x10) return tile * 16 + y * 2;
    return 0x1000 + static_cast<int8_t>(tile) * 16 + y * 2; // signed, tile 0 is at 0x9000
}

void PPU::renderLine() {
    uint8_t* line = &framebuffer[ly * SCREEN_WIDTH];

    if (ly == wy) windowTriggered = true;

    if (lcdc & 0x01) {
        renderBackground(line);
        if (lcdc & 0x20) renderWindow(line);
    } else {
        // On DMG this bit turns off both the background and the window
        std::fill(line, line + SCREEN_WIDTH, 0);
        bgColor.fill(0);
    }

    if (lcdc & 0x02) renderSprites(line);
}

void PPU::renderBackground(uint8_t* line) {
    uint16_t mapBase = (lcdc & 0x08) ? 0x1C00 : 0x1800;
    uint8_t y = ly + scy;
    const uint8_t* mapRow = &vram[mapBase + (y / 8) * 32];

    int tileX = -1;
    uint8_t lo = 0, hi = 0;

    for (int x = 0; x < SCREEN_WIDTH; ++x) {
        uint8_t px = x + scx;

        // Only fetch tile data when we move into the next tile
        if ((px >> 3) != tileX) {
            tileX = px >> 3;
            uint16_t addr = tileRowAddr(mapRow[tileX], y & 7);
            lo = vram[addr];
            hi = vram[addr + 1];
        }

        int bit = 7 - (px & 7);
        uint8_t color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
        bgColor[x] = color;
        line[x] = (bgp >> (color * 2)) & 3;
    }
}

void PPU::renderWindow(uint8_t* line) {
    if (!windowTriggered || wx > 166) return;

    uint16_t mapBase = (lcdc & 0x40) ? 0x1C00 : 0x1800;
    const uint8_t* mapRow = &vram[mapBase + (windowLine / 8) * 32];
    int startX = wx - 7;

    int tileX = -1;
    uint8_t lo = 0, hi = 0;

    for (int x = std::max(startX, 0); x < SCREEN_WIDTH; ++x) {
        int wxPos = x - startX;

        if ((wxPos >> 3) != tileX) {
            tileX = wxPos >> 3;
            uint16_t addr = tileRowAddr(mapRow[tileX], windowLine & 7);
            lo = vram[addr];
            hi = vram[addr + 1];
        }

        int bit = 7 - (wxPos & 7);
        uint8_t color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
        bgColor[x] = color;
        line[x] = (bgp >> (color * 2)) & 3;
    }

    // Only lines where the window was actually drawn move its counter
    windowLine++;
}

void PPU::renderSprites(uint8_t* line) {
    int height = (lcdc & 0x04) ? 16 : 8;

    // Hardware picks the first 10 sprites in OAM that are on this line
    int found[10];
    int count = 0;
    for (int i = 0; i < 40 && count < 10; ++i) {
        int y = oam[i * 4] - 16;
        if (ly >= y && ly < y + height) found[count++] = i;
    }

    // Lower X wins on DMG, ties go to the lower OAM index. An insertion sort
    // keeps equal X values in OAM order and is plenty for 10 items.
    for (int i = 1; i < count; ++i) {
        int cur = found[i];
        int j = i - 1;
        while (j >= 0 && oam[found[j] * 4 + 1] > oam[cur * 4 + 1]) {
            found[j + 1] = found[j];
            --j;
        }
        found[j + 1] = cur;
    }

    // The first visible sprite pixel decides, even if it ends up behind the BG
    bool taken[SCREEN_WIDTH] = {};

    for (int n = 0; n < count; ++n) {
        const uint8_t* s = &oam[found[n] * 4];
        int sy = s[0] - 16;
        int sx = s[1] - 8;
        uint8_t tile = s[2];
        uint8_t attr = s[3];

        int row = ly - sy;
        if (attr & 0x40) row = height - 1 - row;
        if (height == 16) tile &= 0xFE;

        // Sprites always use the 0x8000 addressing
        uint16_t addr = tile * 16 + row * 2;
        uint8_t lo = vram[addr];
        uint8_t hi = vram[addr + 1];
        uint8_t palette = (attr & 0x10) ? obp1 : obp0;

        for (int px = 0; px < 8; ++px) {
            int x = sx + px;
            if (x < 0 || x >= SCREEN_WIDTH || taken[x]) continue;

            int bit = (attr & 0x20) ? px : 7 - px;
            uint8_t color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
            if (color == 0) continue; // transparent

            taken[x] = true;
            if ((attr & 0x80) && bgColor[x] != 0) continue;
            line[x] = (palette >> (color * 2)) & 3;
        }
    }
}

uint8_t PPU::readReg(uint16_t addr) const {
    switch (addr) {
        case 0xFF40: return lcdc;
        case 0xFF41: {
            uint8_t val = 0x80 | stat | (ly == lyc ? 0x04 : 0);
            if (lcdc & 0x80) val |= mode;
            return val;
        }
        case 0xFF42: return scy;
        case 0xFF43: return scx;
        case 0xFF44: return ly;
        case 0xFF45: return lyc;
        case 0xFF47: return bgp;
        case 0xFF48: return obp0;
        case 0xFF49: return obp1;
        case 0xFF4A: return wy;
        case 0xFF4B: return wx;
        default: return 0xFF;
    }
}

void PPU::writeReg(uint16_t addr, uint8_t val) {
    switch (addr) {
        case 0xFF40: {
            bool wasOn = lcdc & 0x80;
            lcdc = val;
            if (wasOn && !(val & 0x80)) {
                // LCD off: LY sits at 0 and the screen goes blank
                ly = 0;
                dots = 0;
                mode = 0;
                statLine = false;
                framebuffer.fill(0);
            } else if (!wasOn && (val & 0x80)) {
                // Starts again from the top of the frame
                ly = 0;
                dots = 0;
                windowLine = 0;
                windowTriggered = false;
                setMode(2);
            }
            break;
        }
        case 0xFF41:
            stat = val & 0x78;
            updateStatLine();
            break;
        case 0xFF42: scy = val; break;
        case 0xFF43: scx = val; break;
        case 0xFF44: break; // read only
        case 0xFF45:
            lyc = val;
            updateStatLine();
            break;
        case 0xFF47: bgp = val; break;
        case 0xFF48: obp0 = val; break;
        case 0xFF49: obp1 = val; break;
        case 0xFF4A: wy = val; break;
        case 0xFF4B: wx = val; break;
    }
}

void PPU::saveState(StateWriter& w) const {
    w.write(vram);
    w.write(oam);
    w.write(framebuffer);
    w.write(lcdc);
    w.write(stat);
    w.write(scy);
    w.write(scx);
    w.write(ly);
    w.write(lyc);
    w.write(bgp);
    w.write(obp0);
    w.write(obp1);
    w.write(wy);
    w.write(wx);
    w.write(mode);
    w.write(dots);
    w.write(windowLine);
    w.write(windowTriggered);
    w.write(statLine);
}

void PPU::loadState(StateReader& r) {
    r.read(vram);
    r.read(oam);
    r.read(framebuffer);
    r.read(lcdc);
    r.read(stat);
    r.read(scy);
    r.read(scx);
    r.read(ly);
    r.read(lyc);
    r.read(bgp);
    r.read(obp0);
    r.read(obp1);
    r.read(wy);
    r.read(wx);
    r.read(mode);
    r.read(dots);
    r.read(windowLine);
    r.read(windowTriggered);
    r.read(statLine);

    // Values the renderer uses as indexes have to be in range
    if (mode < 0 || mode > 3 || ly > 153 || dots < 0 || dots >= LINE_DOTS ||
        windowLine < 0 || windowLine > 255)
        r.fail();
    for (uint8_t shade : framebuffer) {
        if (shade > 3) {
            r.fail();
            break;
        }
    }
}