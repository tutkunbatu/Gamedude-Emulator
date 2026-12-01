#include "mmu.h"
#include "interrupts.h"
#include "cartridge/cartridge.h"
#include "ppu/ppu.h"
#include "apu/apu.h"
#include "timer/timer.h"
#include "joypad/joypad.h"

MMU::MMU(Cartridge& cart, PPU& ppu, APU& apu, Timer& timer, Joypad& joypad, Interrupts& ints)
    : cart(cart), ppu(ppu), apu(apu), timer(timer), joypad(joypad), ints(ints) {}

void MMU::tick() {
    uint16_t counterBefore = timer.getCounter();

    cycles += 4;
    timer.tick(4);
    ppu.tick(4);
    apu.tick(4);
    cart.tick(4);
    stepDMA();
    stepSerial(counterBefore);
}

// FF46 write, then two M-cycles before the first byte goes over, then one byte
// per M-cycle. Writing FF46 again while it runs restarts it, the old transfer
// keeps going until the new one starts. Checked against Mooneye's oam_dma tests.
void MMU::stepDMA() {
    if (dmaActive) {
        ppu.dmaWriteOAM(dmaIndex, readBus(dmaSource + dmaIndex, false));
        if (++dmaIndex == 0xA0) dmaActive = false;
    }

    if (dmaStartDelay > 0 && --dmaStartDelay == 0) {
        dmaActive = true;
        dmaIndex = 0;
        dmaSource = dmaNextSource;
    }
}

// There are two buses, one for VRAM and an external one for ROM, cartridge RAM
// and WRAM. DMA ties up the bus it reads from, OAM is always off limits, and
// HRAM and I/O are always fine.
bool MMU::dmaBlocks(uint16_t addr) const {
    if (!dmaActive) return false;
    if (addr >= 0xFE00) return addr < 0xFF00;

    bool sourceIsVram = dmaSource >= 0x8000 && dmaSource < 0xA000;
    bool addrIsVram = addr >= 0x8000 && addr < 0xA000;
    return sourceIsVram == addrIsVram;
}

// Internal clock is 8192 Hz, a bit moves on every falling edge of counter bit 8
void MMU::stepSerial(uint16_t counterBefore) {
    if (serialBits == 0) return;

    // The +4 puts the edge one M-cycle earlier than DIV's own. Found by testing,
    // it's what lines up with Mooneye's boot_sclk_align and boot_div together.
    if (((counterBefore + 4) & 0x100) && !((timer.getCounter() + 4) & 0x100)) {
        sb = (sb << 1) | 1; // nothing is connected so 1s come in
        if (--serialBits == 0) {
            sc &= 0x7F;
            ints.request(INT_SERIAL);
        }
    }
}

uint8_t MMU::read(uint16_t addr) const {
    if (dmaBlocks(addr)) return 0xFF;
    return readBus(addr, true);
}

uint8_t MMU::readBus(uint16_t addr, bool cpu) const {
    // Top 3 bits pick the 8KB region
    switch (addr >> 13) {
        case 0: case 1: case 2: case 3:
            return cart.read(addr);
        case 4:
            return cpu ? ppu.cpuReadVRAM(addr) : ppu.readVRAM(addr);
        case 5:
            return cart.read(addr);
        case 6:
            return wram[addr & 0x1FFF];
    }

    if (addr < 0xFE00) return wram[addr & 0x1FFF]; // echo
    if (addr < 0xFEA0) return cpu ? ppu.cpuReadOAM(addr) : ppu.readOAM(addr);
    if (addr < 0xFF00) return 0x00; // unusable area reads 0 on DMG
    if (addr < 0xFF80) return readIO(addr);
    if (addr < 0xFFFF) return hram[addr - 0xFF80];
    return ints.enable;
}

void MMU::write(uint16_t addr, uint8_t val) {
    if (dmaBlocks(addr)) return;

    switch (addr >> 13) {
        case 0: case 1: case 2: case 3:
            cart.write(addr, val);
            return;
        case 4:
            ppu.cpuWriteVRAM(addr, val);
            return;
        case 5:
            cart.write(addr, val);
            return;
        case 6:
            wram[addr & 0x1FFF] = val;
            return;
    }

    if (addr < 0xFE00) wram[addr & 0x1FFF] = val;
    else if (addr < 0xFEA0) ppu.cpuWriteOAM(addr, val);
    else if (addr < 0xFF00) return;
    else if (addr < 0xFF80) writeIO(addr, val);
    else if (addr < 0xFFFF) hram[addr - 0xFF80] = val;
    else ints.enable = val;
}

uint8_t MMU::readIO(uint16_t addr) const {
    switch (addr) {
        case 0xFF00: return joypad.read();
        case 0xFF01: return sb;
        case 0xFF02: return sc | 0x7E;
        case 0xFF0F: return ints.flag | 0xE0;
        case 0xFF46: return dmaReg;
    }
    if (addr >= 0xFF04 && addr <= 0xFF07) return timer.read(addr);
    if (addr >= 0xFF10 && addr <= 0xFF3F) return apu.readReg(addr);
    if (addr >= 0xFF40 && addr <= 0xFF4B) return ppu.readReg(addr);
    return 0xFF;
}

void MMU::writeIO(uint16_t addr, uint8_t val) {
    switch (addr) {
        case 0xFF00: joypad.write(val); return;
        case 0xFF01: sb = val; return;
        case 0xFF02:
            sc = val;
            if ((val & 0x81) == 0x81) {
                // Internal clock transfer. The byte is logged right away so test
                // ROMs that print over serial show their text.
                if (serialOutput.size() > 4096) serialOutput.erase(0, 2048);
                serialOutput += static_cast<char>(sb);
                serialBits = 8;
            } else {
                // External clock never ticks with nothing plugged in
                serialBits = 0;
            }
            return;
        case 0xFF0F: ints.flag = val; return;
        case 0xFF46: {
            dmaReg = val;
            uint16_t src = val << 8;
            if (src >= 0xE000) src -= 0x2000;
            dmaNextSource = src;
            dmaStartDelay = 2;
            return;
        }
    }
    if (addr >= 0xFF04 && addr <= 0xFF07) timer.write(addr, val);
    else if (addr >= 0xFF10 && addr <= 0xFF3F) apu.writeReg(addr, val);
    else if (addr >= 0xFF40 && addr <= 0xFF4B) ppu.writeReg(addr, val);
}

void MMU::saveState(StateWriter& w) const {
    w.write(wram);
    w.write(hram);
    w.write(cycles);
    w.write(dmaReg);
    w.write(dmaActive);
    w.write(dmaIndex);
    w.write(dmaSource);
    w.write(dmaStartDelay);
    w.write(dmaNextSource);
    w.write(sb);
    w.write(sc);
    w.write(serialBits);
}

void MMU::loadState(StateReader& r) {
    r.read(wram);
    r.read(hram);
    r.read(cycles);
    r.read(dmaReg);
    r.read(dmaActive);
    r.read(dmaIndex);
    r.read(dmaSource);
    r.read(dmaStartDelay);
    r.read(dmaNextSource);
    r.read(sb);
    r.read(sc);
    r.read(serialBits);

    // dmaIndex is 0xA0 once a transfer has finished
    if (dmaIndex < 0 || dmaIndex > 0xA0 || dmaStartDelay < 0 || dmaStartDelay > 2 ||
        dmaSource > 0xDF00 || dmaNextSource > 0xDF00 || serialBits < 0 || serialBits > 8)
        r.fail();
}