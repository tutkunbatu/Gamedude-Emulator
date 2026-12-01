#ifndef CARTRIDGE_H
#define CARTRIDGE_H

#include <cstdint>
#include <string>
#include <vector>
#include "state.h"

enum class MBCType {
    ROM_ONLY,
    MBC1,
    MBC2,
    MBC3,
    MBC5,
};

class Cartridge {
public:
    bool load(const std::string& path);

    uint8_t read(uint16_t addr) const;
    void write(uint16_t addr, uint8_t val);

    // Only does something for MBC3 carts with a clock
    void tick(int cycles);

    // Battery backed RAM (.sav files)
    bool loadSave(const std::string& path);
    bool writeSave(const std::string& path);
    bool isSaveDirty() const { return saveDirty; }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

    const std::string& getTitle() const { return title; }
    uint32_t getChecksum() const { return checksum; }
    bool isLoaded() const { return !rom.empty(); }
    MBCType getType() const { return type; }
    bool hasBattery() const { return battery; }

private:
    bool detectType(uint8_t code);
    void updateBanks();
    size_t ramOffset(uint16_t addr) const;
    uint8_t readRAM(uint16_t addr) const;
    void writeRAM(uint16_t addr, uint8_t val);
    void advanceRTC(uint64_t seconds);

    std::vector<uint8_t> rom;
    std::vector<uint8_t> ram;
    std::string title;
    uint32_t checksum = 0; // CRC-32 of the whole ROM
    MBCType type = MBCType::ROM_ONLY;
    bool battery = false;
    bool hasRTC = false;
    int romBanks = 2;
    size_t romOffsetLow = 0;  // added to the address for 0000-3FFF
    size_t romOffsetHigh = 0; // and for 4000-7FFF

    bool ramEnabled = false;
    uint16_t romBank = 1; // MBC1 uses only the low 5 bits, MBC5 uses 9
    uint8_t bank2 = 0;    // MBC1 upper 2 bits, used for ROM or RAM depending on mode
    uint8_t ramBank = 0;  // MBC3 values 08-0C select a clock register instead
    bool mode = false;    // MBC1 banking mode

    // MBC3 clock: seconds, minutes, hours, day low, day high/flags
    uint8_t rtc[5] = {};
    uint8_t rtcLatched[5] = {};
    uint8_t latchReg = 0xFF;
    int rtcCycles = 0;

    bool saveDirty = false;
};

#endif