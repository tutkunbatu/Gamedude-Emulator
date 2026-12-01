#include "gamedude.h"
#include "fileutil.h"
#include <iostream>

const char STATE_MAGIC[4] = { 'G', 'D', 'S', 'T' };
const uint32_t STATE_VERSION = 2;

// A state is under 64KB plus the cartridge RAM (128KB at most)
const size_t MAX_STATE_SIZE = 0x40000;

Gamedude::Gamedude()
    : ppu(ints)
    , timer(ints)
    , joypad(ints)
    , mmu(cart, ppu, apu, timer, joypad, ints)
    , cpu(mmu, ints) {}

bool Gamedude::loadROM(const std::string& path) {
    // The rest of the hardware isn't reset, so one Gamedude runs one ROM
    if (cart.isLoaded()) {
        std::cerr << "Error: A ROM is already loaded, create a new Gamedude for another one\n";
        return false;
    }
    romPath = path;
    return cart.load(path);
}

void Gamedude::runFrame() {
    uint64_t start = mmu.getCycles();
    ppu.clearFrameReady();

    while (!ppu.isFrameReady()) {
        cpu.step();

        // With the LCD off there's no VBlank to wait for. The second limit is
        // just a backstop so this always returns, a frame never takes that long.
        uint64_t elapsed = mmu.getCycles() - start;
        if (!ppu.isLCDOn() && elapsed >= CYCLES_PER_FRAME) break;
        if (elapsed >= 2 * CYCLES_PER_FRAME) break;
    }
}

static std::string withExtension(const std::string& path, const std::string& ext) {
    size_t dot = path.find_last_of('.');
    size_t slash = path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return path + ext;
    return path.substr(0, dot) + ext;
}

bool Gamedude::loadBattery() {
    return cart.loadSave(withExtension(romPath, ".sav"));
}

bool Gamedude::saveBattery() {
    return cart.writeSave(withExtension(romPath, ".sav"));
}

void Gamedude::writeState(StateWriter& w) const {
    cpu.saveState(w);
    w.write(ints.flag);
    w.write(ints.enable);
    mmu.saveState(w);
    ppu.saveState(w);
    apu.saveState(w);
    timer.saveState(w);
    joypad.saveState(w);
    cart.saveState(w);
}

void Gamedude::readState(StateReader& r) {
    cpu.loadState(r);
    r.read(ints.flag);
    r.read(ints.enable);
    mmu.loadState(r);
    ppu.loadState(r);
    apu.loadState(r);
    timer.loadState(r);
    joypad.loadState(r);
    cart.loadState(r);
}

std::vector<uint8_t> Gamedude::serialize() const {
    StateWriter w;
    w.writeBytes(STATE_MAGIC, 4);
    w.write(STATE_VERSION);
    // CRC of the ROM so a state from another game (or another version of it) is rejected
    w.write(cart.getChecksum());
    writeState(w);
    return w.getData();
}

bool Gamedude::deserialize(const std::vector<uint8_t>& data) {
    StateReader r(data);
    char magic[4];
    uint32_t version = 0;
    uint32_t checksum = 0;
    r.readBytes(magic, 4);
    r.read(version);
    r.read(checksum);

    if (!r.isOk() || std::string(magic, 4) != std::string(STATE_MAGIC, 4) || version != STATE_VERSION) {
        std::cerr << "Error: Not a save state from this version\n";
        return false;
    }
    if (checksum != cart.getChecksum()) {
        std::cerr << "Error: Save state is for a different game\n";
        return false;
    }

    // Keep the current state so a bad file doesn't leave us half loaded.
    // Every component checks the values it read and fails the reader if
    // something is out of range.
    StateWriter backup;
    writeState(backup);

    readState(r);
    if (!r.isOk() || !r.atEnd()) {
        std::cerr << "Error: Save state is corrupted\n";
        StateReader restore(backup.getData());
        readState(restore);
        return false;
    }
    return true;
}

bool Gamedude::saveState(const std::string& path) const {
    return writeFileAtomic(path, serialize());
}

bool Gamedude::loadState(const std::string& path) {
    std::vector<uint8_t> data;
    if (!readFile(path, data, MAX_STATE_SIZE)) {
        std::cerr << "Error: Could not read " << path << "\n";
        return false;
    }
    return deserialize(data);
}