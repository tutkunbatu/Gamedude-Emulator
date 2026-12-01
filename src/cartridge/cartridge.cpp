#include "cartridge.h"
#include "fileutil.h"
#include <algorithm>
#include <ctime>
#include <iostream>

const int CPU_HZ = 4194304;

bool Cartridge::load(const std::string& path) {
    // Start from a clean cartridge so nothing is left over from a previous ROM
    *this = Cartridge();

    // Smallest cartridge is 32KB, biggest is 8MB
    if (!readFile(path, rom, 0x800000)) {
        std::cerr << "Error: Could not read " << path << " (missing or bigger than 8MB)\n";
        rom.clear();
        return false;
    }
    if (rom.size() < 0x8000) {
        std::cerr << "Error: " << path << " is too small to be a ROM (" << rom.size() << " bytes)\n";
        rom.clear();
        return false;
    }
    checksum = crc32(rom.data(), rom.size());

    // Round up to whole 16KB banks so bank reads never go past the end
    rom.resize((rom.size() + 0x3FFF) & ~static_cast<size_t>(0x3FFF), 0xFF);
    romBanks = static_cast<int>(rom.size() / 0x4000);

    title.clear();
    for (int i = 0x134; i < 0x144 && rom[i] != 0; ++i) {
        if (rom[i] >= 0x20 && rom[i] < 0x7F) title += static_cast<char>(rom[i]);
    }

    // Same check the boot ROM does
    uint8_t sum = 0;
    for (int i = 0x134; i <= 0x14C; ++i) sum = sum - rom[i] - 1;
    if (sum != rom[0x14D]) std::cerr << "Warning: Header checksum doesn't match\n";

    if (!detectType(rom[0x147])) {
        std::cerr << "Warning: Unsupported cartridge type 0x" << std::hex << int(rom[0x147])
                  << std::dec << ", running it as ROM only\n";
    }

    size_t ramSize = 0;
    switch (rom[0x149]) {
        case 0x01: ramSize = 0x800; break;
        case 0x02: ramSize = 0x2000; break;
        case 0x03: ramSize = 0x8000; break;
        case 0x04: ramSize = 0x20000; break;
        case 0x05: ramSize = 0x10000; break;
    }
    // MBC2 has 512 x 4 bits built in and the header says 0
    if (type == MBCType::MBC2) ramSize = 512;
    ram.assign(ramSize, 0xFF);

    updateBanks();
    return true;
}

bool Cartridge::detectType(uint8_t code) {
    switch (code) {
        case 0x00: type = MBCType::ROM_ONLY; break;
        // ROM+RAM, no controller so the RAM is always on
        case 0x08: type = MBCType::ROM_ONLY; ramEnabled = true; break;
        case 0x09: type = MBCType::ROM_ONLY; ramEnabled = true; battery = true; break;
        case 0x01: case 0x02: type = MBCType::MBC1; break;
        case 0x03: type = MBCType::MBC1; battery = true; break;
        case 0x05: type = MBCType::MBC2; break;
        case 0x06: type = MBCType::MBC2; battery = true; break;
        case 0x0F: case 0x10: type = MBCType::MBC3; battery = true; hasRTC = true; break;
        case 0x11: case 0x12: type = MBCType::MBC3; break;
        case 0x13: type = MBCType::MBC3; battery = true; break;
        case 0x19: case 0x1A: case 0x1C: case 0x1D: type = MBCType::MBC5; break;
        case 0x1B: case 0x1E: type = MBCType::MBC5; battery = true; break;
        default:
            type = MBCType::ROM_ONLY;
            return false;
    }
    return true;
}

// Works out where the two ROM areas point after a bank switch,
// so read() is just an add instead of a modulo every time
void Cartridge::updateBanks() {
    int low = 0;
    int high;
    switch (type) {
        case MBCType::ROM_ONLY:
            high = 1;
            break;
        case MBCType::MBC1:
            // Mode 1 also banks the first area with the upper bits
            if (mode) low = bank2 << 5;
            high = (bank2 << 5) | romBank;
            break;
        default:
            high = romBank;
            break;
    }
    romOffsetLow = (low % romBanks) * 0x4000;
    romOffsetHigh = (high % romBanks) * 0x4000 - 0x4000;
}

uint8_t Cartridge::read(uint16_t addr) const {
    if (addr < 0x4000) return rom[romOffsetLow + addr];
    if (addr < 0x8000) return rom[romOffsetHigh + addr];
    return readRAM(addr);
}

void Cartridge::write(uint16_t addr, uint8_t val) {
    if (addr >= 0xA000) {
        writeRAM(addr, val);
        return;
    }

    switch (type) {
        case MBCType::ROM_ONLY:
            return;

        case MBCType::MBC1:
            if (addr < 0x2000) {
                ramEnabled = (val & 0x0F) == 0x0A;
            } else if (addr < 0x4000) {
                romBank = val & 0x1F;
                if (romBank == 0) romBank = 1;
            } else if (addr < 0x6000) {
                bank2 = val & 0x03;
            } else {
                mode = val & 0x01;
            }
            break;

        case MBCType::MBC2:
            // Bit 8 of the address picks between RAM enable and ROM bank
            if (addr < 0x4000) {
                if (addr & 0x100) {
                    romBank = val & 0x0F;
                    if (romBank == 0) romBank = 1;
                } else {
                    ramEnabled = (val & 0x0F) == 0x0A;
                }
            }
            break;

        case MBCType::MBC3:
            if (addr < 0x2000) {
                ramEnabled = (val & 0x0F) == 0x0A;
            } else if (addr < 0x4000) {
                romBank = val & 0x7F;
                if (romBank == 0) romBank = 1;
            } else if (addr < 0x6000) {
                ramBank = val;
            } else {
                // Writing 0 then 1 copies the clock into the latched registers
                if (latchReg == 0x00 && val == 0x01) {
                    for (int i = 0; i < 5; ++i) rtcLatched[i] = rtc[i];
                }
                latchReg = val;
            }
            break;

        case MBCType::MBC5:
            if (addr < 0x2000) {
                ramEnabled = (val & 0x0F) == 0x0A;
            } else if (addr < 0x3000) {
                romBank = (romBank & 0x100) | val;
            } else if (addr < 0x4000) {
                romBank = (romBank & 0xFF) | ((val & 0x01) << 8);
            } else if (addr < 0x6000) {
                ramBank = val & 0x0F;
            }
            break;
    }
    updateBanks();
}

size_t Cartridge::ramOffset(uint16_t addr) const {
    int bank = ramBank;
    if (type == MBCType::MBC1) bank = mode ? bank2 : 0;
    return (bank * 0x2000 + (addr - 0xA000)) % ram.size();
}

uint8_t Cartridge::readRAM(uint16_t addr) const {
    if (!ramEnabled) return 0xFF;

    if (type == MBCType::MBC2) {
        // Only the low nibble exists, upper bits read as 1
        return ram[addr & 0x1FF] | 0xF0;
    }

    if (type == MBCType::MBC3 && ramBank >= 0x08) {
        if (hasRTC && ramBank <= 0x0C) return rtcLatched[ramBank - 0x08];
        return 0xFF;
    }

    if (ram.empty()) return 0xFF;
    return ram[ramOffset(addr)];
}

void Cartridge::writeRAM(uint16_t addr, uint8_t val) {
    if (!ramEnabled) return;

    if (type == MBCType::MBC2) {
        ram[addr & 0x1FF] = val & 0x0F;
        saveDirty = true;
        return;
    }

    if (type == MBCType::MBC3 && ramBank >= 0x08) {
        if (!hasRTC || ramBank > 0x0C) return;
        static const uint8_t RTC_MASK[5] = { 0x3F, 0x3F, 0x1F, 0xFF, 0xC1 };
        int reg = ramBank - 0x08;
        rtc[reg] = val & RTC_MASK[reg];
        if (reg == 0) rtcCycles = 0; // writing seconds resets the sub-second counter
        saveDirty = true;
        return;
    }

    if (ram.empty()) return;
    ram[ramOffset(addr)] = val;
    saveDirty = true;
}

void Cartridge::tick(int cycles) {
    if (!hasRTC || (rtc[4] & 0x40)) return; // bit 6 of day high halts the clock

    rtcCycles += cycles;
    if (rtcCycles >= CPU_HZ) {
        rtcCycles -= CPU_HZ;
        advanceRTC(1);
    }
}

void Cartridge::advanceRTC(uint64_t seconds) {
    uint64_t t = rtc[0] + seconds;
    rtc[0] = t % 60;
    t = t / 60 + rtc[1];
    rtc[1] = t % 60;
    t = t / 60 + rtc[2];
    rtc[2] = t % 24;
    t = t / 24 + (((rtc[4] & 0x01) << 8) | rtc[3]);

    // Day counter is 9 bits, bit 7 of day high is the overflow flag
    if (t > 511) rtc[4] |= 0x80;
    t %= 512;
    rtc[3] = t & 0xFF;
    rtc[4] = (rtc[4] & 0xFE) | ((t >> 8) & 0x01);
}

static void put32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back((v >> (i * 8)) & 0xFF);
}

static uint64_t get64(const uint8_t* p, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= static_cast<uint64_t>(p[i]) << (i * 8);
    return v;
}

// .sav is the raw RAM. For carts with a clock the 48 byte block most other
// emulators use is added at the end: 5 registers, 5 latched registers
// (4 bytes each) and a 64 bit unix timestamp.
bool Cartridge::writeSave(const std::string& path) {
    // Nothing changed since the last write. The clock doesn't need it either,
    // it catches up from the timestamp when the save is loaded.
    if (!battery || !saveDirty || (ram.empty() && !hasRTC)) return true;

    std::vector<uint8_t> out(ram.begin(), ram.end());
    if (hasRTC) {
        for (int i = 0; i < 5; ++i) put32(out, rtc[i]);
        for (int i = 0; i < 5; ++i) put32(out, rtcLatched[i]);
        uint64_t now = static_cast<uint64_t>(std::time(nullptr));
        put32(out, now & 0xFFFFFFFF);
        put32(out, now >> 32);
    }

    if (!writeFileAtomic(path, out)) return false;
    saveDirty = false;
    return true;
}

bool Cartridge::loadSave(const std::string& path) {
    if (!battery) return true;

    // Biggest real save is 128KB plus the clock block, 1MB is plenty
    std::vector<uint8_t> data;
    if (!readFile(path, data, 0x100000)) return false; // no save yet

    if (data.size() < ram.size()) {
        // Keep a copy, otherwise the next save would write over it
        std::string backup = path + ".bak";
        if (writeFileAtomic(backup, data))
            std::cerr << "Warning: " << path << " is smaller than the cartridge RAM, ignoring it (copied to "
                      << backup << ")\n";
        else
            std::cerr << "Warning: " << path << " is smaller than the cartridge RAM and couldn't be backed up\n";
        return false;
    }
    std::copy(data.begin(), data.begin() + ram.size(), ram.begin());

    // Some emulators write a 32 bit timestamp, so 44 bytes is accepted too
    size_t extra = data.size() - ram.size();
    if (hasRTC && extra >= 44) {
        const uint8_t* p = data.data() + ram.size();
        for (int i = 0; i < 5; ++i) rtc[i] = p[i * 4];
        for (int i = 0; i < 5; ++i) rtcLatched[i] = p[20 + i * 4];
        uint64_t saved = get64(p + 40, extra >= 48 ? 8 : 4);

        // Catch the clock up with the time that passed while we were closed
        uint64_t now = static_cast<uint64_t>(std::time(nullptr));
        if (now > saved && !(rtc[4] & 0x40)) advanceRTC(now - saved);
    }
    return true;
}

void Cartridge::saveState(StateWriter& w) const {
    uint32_t ramSize = static_cast<uint32_t>(ram.size());
    w.write(ramSize);
    w.writeBytes(ram.data(), ram.size());
    w.write(ramEnabled);
    w.write(romBank);
    w.write(bank2);
    w.write(ramBank);
    w.write(mode);
    w.write(rtc);
    w.write(rtcLatched);
    w.write(latchReg);
    w.write(rtcCycles);
}

void Cartridge::loadState(StateReader& r) {
    uint32_t ramSize;
    r.read(ramSize);
    if (ramSize != ram.size()) {
        r.fail();
        return;
    }
    r.readBytes(ram.data(), ram.size());
    r.read(ramEnabled);
    r.read(romBank);
    r.read(bank2);
    r.read(ramBank);
    r.read(mode);
    r.read(rtc);
    r.read(rtcLatched);
    r.read(latchReg);
    r.read(rtcCycles);
    if (rtcCycles < 0 || rtcCycles >= CPU_HZ) r.fail();
    updateBanks();
    saveDirty = true;
}