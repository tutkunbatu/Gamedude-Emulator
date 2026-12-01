// Runs the emulator without a window. Used by the tests and for benchmarking.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "gamedude.h"

static void usage() {
    std::cerr << "Usage:\n"
              << "  gamedude_headless test <rom> [max seconds]\n"
              << "  gamedude_headless compare <rom> <frames> <reference.pgm>\n"
              << "  gamedude_headless screenshot <rom> <frames> <out.pgm>\n"
              << "  gamedude_headless bench <rom> [frames]\n";
}

// Blargg's newer tests write their result to cartridge RAM:
// A001-A003 = DE B0 61 once it's valid, A000 = 0x80 while running, then the
// result code (0 = passed), and the text starts at A004
static bool readMemoryResult(Gamedude& gd, int& code, std::string& text) {
    if (gd.peek(0xA001) != 0xDE || gd.peek(0xA002) != 0xB0 || gd.peek(0xA003) != 0x61)
        return false;

    uint8_t status = gd.peek(0xA000);
    if (status == 0x80) return false;

    code = status;
    text.clear();
    for (uint16_t addr = 0xA004; addr < 0xB000; ++addr) {
        uint8_t c = gd.peek(addr);
        if (c == 0) break;
        text += static_cast<char>(c);
    }
    return true;
}

// Mooneye's tests finish by loading B C D E H L with 3 5 8 13 21 34 for a
// pass, or 0x42 in all of them for a fail
static int mooneyeResult(const Gamedude& gd) {
    const Registers& r = gd.getCPU().getRegisters();
    if (r.b == 3 && r.c == 5 && r.d == 8 && r.e == 13 && r.h == 21 && r.l == 34) return 0;
    if (r.b == 0x42 && r.c == 0x42 && r.d == 0x42 && r.e == 0x42 && r.h == 0x42 && r.l == 0x42) return 1;
    return -1;
}

static int runTest(const std::string& romPath, int maxSeconds) {
    Gamedude gd;
    if (!gd.loadROM(romPath)) return 2;

    int maxFrames = maxSeconds * 60;
    for (int frame = 0; frame < maxFrames; ++frame) {
        gd.runFrame();
        gd.getAPU().clearSamples();

        // Older tests only print over serial
        const std::string& serial = gd.getSerialOutput();
        if (serial.find("Passed") != std::string::npos) {
            std::cout << serial << "\n";
            return 0;
        }
        if (serial.find("Failed") != std::string::npos) {
            // Let it finish printing which instructions failed
            for (int i = 0; i < 30; ++i) gd.runFrame();
            std::cout << gd.getSerialOutput() << "\n";
            return 1;
        }

        int code;
        std::string text;
        if (frame % 10 == 0 && readMemoryResult(gd, code, text)) {
            std::cout << text << "\n";
            return code == 0 ? 0 : 1;
        }

        int mooneye = mooneyeResult(gd);
        if (mooneye >= 0) {
            std::cout << (mooneye == 0 ? "Passed\n" : "Failed\n");
            return mooneye;
        }

        if (gd.getCPU().isLocked()) {
            std::cout << "CPU locked up (illegal opcode)\n" << gd.getSerialOutput() << "\n";
            return 1;
        }
    }

    std::cout << "Timed out after " << maxSeconds << " seconds\n" << gd.getSerialOutput() << "\n";
    return 1;
}

static bool readPGM(const std::string& path, std::string& pixels) {
    std::ifstream file(path, std::ios::binary);
    std::string magic;
    int w, h, maxVal;
    if (!(file >> magic >> w >> h >> maxVal) || magic != "P5" || w != SCREEN_WIDTH || h != SCREEN_HEIGHT)
        return false;
    file.get(); // single whitespace before the data
    pixels.resize(w * h);
    return static_cast<bool>(file.read(&pixels[0], pixels.size()));
}

// Values are shades 0-3, same as the framebuffer
static bool writePGM(const std::string& path, const uint8_t* fb) {
    std::ofstream file(path, std::ios::binary);
    file << "P5\n" << SCREEN_WIDTH << " " << SCREEN_HEIGHT << "\n3\n";
    file.write(reinterpret_cast<const char*>(fb), SCREEN_WIDTH * SCREEN_HEIGHT);
    return static_cast<bool>(file);
}

static int runCompare(const std::string& romPath, int frames, const std::string& refPath) {
    Gamedude gd;
    if (!gd.loadROM(romPath)) return 2;

    std::string ref;
    if (!readPGM(refPath, ref)) {
        std::cerr << "Error: Could not read reference image " << refPath << "\n";
        return 2;
    }

    for (int i = 0; i < frames; ++i) {
        gd.runFrame();
        gd.getAPU().clearSamples();
    }

    const uint8_t* fb = gd.getFramebuffer();
    int wrong = 0;
    for (int i = 0; i < SCREEN_WIDTH * SCREEN_HEIGHT; ++i) {
        if (fb[i] != static_cast<uint8_t>(ref[i])) wrong++;
    }

    if (wrong == 0) {
        std::cout << "Screen matches reference\n";
        return 0;
    }
    std::cout << wrong << " pixels differ from the reference\n";
    // Written to the current folder (the build folder under ctest), not next to the ROM
    std::string name = romPath.substr(romPath.find_last_of("/\\") + 1);
    writePGM(name + ".actual.pgm", fb);
    std::cout << "Wrote " << name << ".actual.pgm\n";
    return 1;
}

static int runScreenshot(const std::string& romPath, int frames, const std::string& outPath) {
    Gamedude gd;
    if (!gd.loadROM(romPath)) return 2;
    for (int i = 0; i < frames; ++i) {
        gd.runFrame();
        gd.getAPU().clearSamples();
    }
    return writePGM(outPath, gd.getFramebuffer()) ? 0 : 1;
}

static int runBench(const std::string& romPath, int frames) {
    Gamedude gd;
    if (!gd.loadROM(romPath)) return 2;

    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; ++i) {
        gd.runFrame();
        gd.getAPU().clearSamples();
    }
    auto end = std::chrono::steady_clock::now();

    double seconds = std::chrono::duration<double>(end - start).count();
    double fps = frames / seconds;
    double emulated = static_cast<double>(gd.getCycles()) / CPU_FREQUENCY;
    std::cout << frames << " frames in " << seconds << " s\n"
              << fps << " fps, " << emulated / seconds << "x real time\n";
    return 0;
}

// Saves a state, plays on, loads it back and plays the same frames again.
// After the replay the whole machine state has to be byte for byte the same as
// the first time, so anything that isn't saved and matters shows up here.
static int runStateTest(const std::string& romPath) {
    Gamedude gd;
    if (!gd.loadROM(romPath)) return 2;

    for (int i = 0; i < 120; ++i) {
        gd.runFrame();
        gd.getAPU().clearSamples();
    }

    // Through a file once so saving and loading from disk get tested too.
    // It goes in the current folder (the build folder under ctest).
    std::string name = romPath.substr(romPath.find_last_of("/\\") + 1);
    std::string path = name + ".test.state";
    if (!gd.saveState(path)) return 1;

    std::vector<float> firstAudio;
    for (int i = 0; i < 120; ++i) {
        gd.runFrame();
        const std::vector<float>& s = gd.getAPU().getSamples();
        firstAudio.insert(firstAudio.end(), s.begin(), s.end());
        gd.getAPU().clearSamples();
    }
    std::vector<uint8_t> firstState = gd.serialize();

    bool loaded = gd.loadState(path);
    std::remove(path.c_str());
    if (!loaded) return 1;

    std::vector<float> secondAudio;
    for (int i = 0; i < 120; ++i) {
        gd.runFrame();
        const std::vector<float>& s = gd.getAPU().getSamples();
        secondAudio.insert(secondAudio.end(), s.begin(), s.end());
        gd.getAPU().clearSamples();
    }

    if (gd.serialize() != firstState) {
        std::cout << "Machine state differs after replaying from the save state\n";
        return 1;
    }
    if (secondAudio != firstAudio) {
        std::cout << "Audio differs after replaying from the save state\n";
        return 1;
    }

    std::cout << "120 frames replayed identically (full state and audio)\n";
    return 0;
}

// Parses a whole positive number, anything else is an error
static bool parseCount(const char* text, int& out) {
    char* end = nullptr;
    long v = std::strtol(text, &end, 10);
    if (end == text || *end != '\0' || v <= 0 || v > 1000000) {
        std::cerr << "Error: \"" << text << "\" isn't a valid count\n";
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        usage();
        return 2;
    }

    std::string cmd = argv[1];
    std::string rom = argv[2];

    int count = 0;
    if (cmd == "test") {
        if (argc > 3 && !parseCount(argv[3], count)) return 2;
        return runTest(rom, argc > 3 ? count : 60);
    }
    if (cmd == "state") return runStateTest(rom);
    if (cmd == "bench") {
        if (argc > 3 && !parseCount(argv[3], count)) return 2;
        return runBench(rom, argc > 3 ? count : 6000);
    }
    if (cmd == "compare" && argc > 4) {
        if (!parseCount(argv[3], count)) return 2;
        return runCompare(rom, count, argv[4]);
    }
    if (cmd == "screenshot" && argc > 4) {
        if (!parseCount(argv[3], count)) return 2;
        return runScreenshot(rom, count, argv[4]);
    }

    usage();
    return 2;
}