# Gamedude Emulator
A Gamedude (DMG) emulator written in C++17 with SDL2.

<p align="center">
  <img src="docs/images/pokemon_window.png" width="300" alt="Pokemon Red, Professor Oak">
  &nbsp;&nbsp;&nbsp;
  <img src="docs/images/tetris_window.png" width="300" alt="Tetris in game">
</p>

This project is about how a real machine works below the OS: how a CPU fetches and runs instructions, how hardware talks over memory mapped registers, how interrupts and timers actually fire. The emulator runs commercial games like Pokemon Red and Tetris at full speed with sound. It passes Blargg's CPU, timing and sound tests, dmg-acid2, and 83 of the 94 DMG tests in the Mooneye acceptance suite.

The window is a drawn console shell instead of a plain screen, and the buttons on it light up when you press the keys. In the shots above A is being pressed to move Professor Oak's text along, and the d-pad's right arm is held to move the falling Tetris piece.

The two games cover both ends of what a cartridge can be. Tetris is the simplest kind (32KB, no bank switching), so it's the first thing to check when something in the CPU or graphics changes. Pokemon Red has 1MB of ROM on an MBC3 chip, so it exercises bank switching and battery saves.

## Features
- Full CPU instruction set, timed per memory access (M-cycle) instead of per instruction
- OAM DMA that takes its real 160 cycles and ties up the bus it reads from
- VRAM and OAM locked from the CPU while the PPU is using them
- Scanline renderer with window, sprite priority and STAT/LYC interrupts
- 4 channel audio with sweep, envelopes, stereo panning and a high pass filter
- MBC1, MBC2, MBC3 (with real time clock) and MBC5 cartridges
- Battery saves, compatible with the .sav format other emulators use
- Save states, fast forward and screenshots
- Headless runner for test ROMs and benchmarks, the core doesn't depend on SDL
- Around 100x real time when running without a window

## How it works
### CPU
The CPU has the full instruction set including the CB prefixed ones (STOP is the exception, it's treated as a 2 byte NOP). The main thing that changed over time is how it keeps time. At first every instruction ran and then said "that took 12 cycles", and then everything else (graphics, timer, sound) was moved forward 12 cycles. That's simple but wrong in subtle ways, because on the real hardware the timer can tick in the middle of an instruction between two memory reads.

Now every memory read and write moves the rest of the hardware forward by one M-cycle (4 clock cycles) right when it happens, so the timing comes out naturally. It's M-cycle accurate, not T-cycle accurate: everything inside one 4 cycle step happens at once. Mooneye's instruction timing tests (`call_timing`, `ret_timing`, `push_timing` and the rest) check exactly which M-cycle each memory access lands on, and all of them pass.

It also handles the small details: EI enabling interrupts one instruction late (and a second EI not pushing that back), the HALT bug where the CPU reads the next byte twice, and interrupts that change which handler they jump to when pushing the return address overwrites IE.

### Memory and DMA
The CPU sees memory through the same restrictions as the real bus. While the PPU is drawing a line, VRAM reads give 0xFF and writes are dropped, and OAM is locked during both the sprite search and drawing.

OAM DMA (the copy games use to update all 40 sprites) takes 160 M-cycles after a short start delay, one byte per cycle. There are two buses on the real hardware, one for VRAM and one for everything on the cartridge plus WRAM. DMA ties up the bus it's reading from, so while it runs the CPU can still use the other bus, HRAM and I/O. Getting this right is what made most of the Mooneye timing tests pass, because they use DMA as a stopwatch to see exactly when an instruction touches memory.

### Graphics
The PPU draws the screen one line at a time. For every line it draws the background, then the window on top, then up to 10 sprites. Sprite priority is trickier than it looks: when sprites overlap the one with the lowest X position wins, and sprites can be set to hide behind the background, which needs the background's raw color numbers and not the final colors. The STAT interrupt is emulated as one combined signal that only fires when it goes from off to on, which a lot of games rely on for effects in the middle of the screen.

The core only outputs shade numbers (0 to 3), the frontend turns them into the green colors. That way the tests can compare screens without caring about colors.

### Sound
There are 4 channels: two square waves (one with a frequency sweep), a programmable wave channel and a noise channel made with a shift register. They're mixed into stereo and passed through a high pass filter, like the capacitor on the real console's output. Without it there's a DC offset and you hear a click every time a channel turns on or off.

The audio goes to SDL's audio thread through a lock free ring buffer. The emulator writes into it and SDL reads from it on its own thread, so all it needs is two atomic positions, no locks. The video and the sound card don't run at exactly the same speed, so the buffer slowly fills up or runs out. To fix this the emulator adjusts the sample rate by up to 0.5% depending on how full the buffer is, which you can't hear.

### Cartridges and saves
Bigger games swap parts of the ROM in and out by writing to special addresses (memory bank controllers). MBC1, MBC2, MBC3 and MBC5 are supported, which covers most of the library. MBC3 also has a real time clock for games like Pokemon Gold. It keeps running while the emulator is closed by storing a timestamp in the save file and catching up when the game is loaded again.

Saves go next to the ROM as `.sav` files. They're written to a temp file and then swapped in with one operation (`MoveFileEx` on Windows, `rename` on Linux), so the old save is only replaced once the new one is completely written.

Save states start with the CRC-32 of the ROM, so a state from a different game or a different version of the same game is rejected. When a state is loaded every value that's used as an index or a loop length gets range checked, and if anything is off the emulator goes back to where it was before the load.

## Testing
The emulator is checked against the same test ROMs other emulators use. They're in `tests/roms` and `tests/mooneye` and run with `ctest`. Blargg's tests print their result over the serial port or into cartridge RAM, Mooneye's put a known pattern in the CPU registers, and the headless runner reads whichever one the ROM uses.

<p align="center">
  <img src="docs/images/cpu_instrs.png" width="320" alt="cpu_instrs passed">
</p>

Blargg's `cpu_instrs` tests every CPU instruction and checks the results and flags. All 11 parts pass.

<p align="center">
  <img src="docs/images/dmg_acid2.png" width="320" alt="dmg-acid2 output">
</p>

dmg-acid2 tests the PPU by drawing a face where every part depends on a different rendering rule (sprite priority, window, tile addressing, 8x16 sprites...). If any of them is wrong the face comes out broken. The test compares the emulator's screen with a reference image from real hardware and they match pixel for pixel.

```
$ ctest -LE known_failing
100% tests passed, 0 tests failed out of 112
```

| Suite | Result |
|---|---|
| Blargg cpu_instrs | 11 / 11 |
| Blargg instr_timing, mem_timing, halt_bug | 5 / 5 |
| Blargg dmg_sound | 9 / 12 |
| dmg-acid2 | Matches reference |
| Mooneye acceptance + MBC tests (DMG) | 83 / 94 |
| EI + HALT (my own test ROM) | Passed |
| Save state round trips | 2 / 2 |

Tests that don't pass yet are still registered, with the `known_failing` label, so they're easy to run on their own (`ctest -L known_failing`) and nothing gets quietly left out:
- 9 Mooneye PPU timing tests. They need the length of mode 3 to change with sprites and scrolling, which a scanline renderer doesn't do.
- Mooneye `rapid_toggle` (a timer edge case) and the MBC1 multicart test.
- dmg_sound 09, 10 and 12, which read, retrigger and write wave RAM while channel 3 is playing.

### Mooneye progress
When I first ran the Mooneye suite 61 of the 94 tests passed. These are the changes that got it to 83:

| Change | Tests fixed |
|---|---|
| Second EI in a row no longer delays interrupts | `ei_sequence` |
| TIMA overflow split into the overflow cycle and the reload cycle | `tima_write_reloading`, `tma_write_reloading` |
| OAM DMA timed and only blocking its own bus | `oam_dma_start`, `oam_dma_timing`, `oam_dma_restart` and the 13 instruction timing tests |
| Serial transfers take their real time, clocked from the divider | `boot_sclk_align` |
| Joypad and divider start where the boot ROM leaves them | `boot_hwio`, `boot_div` |

### Other tests
`ei_halt.gb` is a small ROM I wrote for a case the other tests don't cover: EI right before a HALT while an interrupt is already waiting. The interrupt has to return to the HALT and run it again. Before the fix the HALT bug leaked into the interrupt handler and it ran its first instruction twice.

The save state test saves in the middle of a run, plays on, loads the state back and plays the same frames again. After that the whole serialized machine state and all the audio samples have to match the first run byte for byte. It found a real bug when I added it: a finished DMA transfer left its counter at 160, the load check only allowed up to 159, so any state saved after a game used DMA was rejected. One of the two state tests now runs a DMA test ROM so that can't come back.

## Performance
Without a window it runs at about 100x real time, 6000 frames of Pokemon Red in about a second on a Ryzen 9 7945HX.

```
$ ./gamedude_headless bench roms/pokemon_red.gb 6000
6000 frames in 1.00945 s
5943.85 fps, 99.5354x real time
```

It started at 66x. I measured where the time went by turning off one part at a time, and the sound was taking over a quarter of it because every channel was being updated on every single cycle. Now the channels only catch up when their output is actually needed (when a sample goes out, on a frame sequencer step or when a register is written). After that I cached the ROM bank offsets so reading ROM doesn't do a division every time, made the PPU decode a tile row once instead of once per pixel, and turned on link time optimization so the per cycle function calls get inlined.

| Change | Speed |
|---|---|
| Start | 66x |
| Lazy audio, bank offsets, tile rows | 86x |
| LTO | 100x |

Timed DMA, timed serial and the VRAM/OAM locks didn't change the speed.

In the window the emulator uses about 8% of one CPU core. The console skin is drawn once and reused until a button changes, and the frame limiter sleeps until about 1ms before the next frame and only spins for the rest.

## Project layout
```
src/            emulator core (cpu, memory, ppu, apu, timer, joypad, cartridge)
src/main.cpp    SDL frontend
src/audio/      audio output and the lock free ring buffer
src/ui/         console skin
tools/          headless runner for tests and benchmarks
tests/roms/     Blargg's tests, dmg-acid2, my EI+HALT test and reference screenshots
tests/mooneye/  Mooneye test suite (DMG tests only)
```

## Requirements
- C++17 compiler
- CMake 3.16+
- SDL2 (only for the windowed frontend)

## Building
### Windows (MSYS2 MinGW)
```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-cmake mingw-w64-x86_64-SDL2
cmake -S . -B build -G "MinGW Makefiles"
cmake --build build
```
The build copies `SDL2.dll` next to `gamedude.exe` and links the C++ runtime into the exe, so it runs straight from the build folder.

### Linux
```bash
sudo apt install build-essential cmake libsdl2-dev
cmake -S . -B build
cmake --build build
```
On Linux the window is drawn as a normal window, so the rounded corners show black instead of see-through. You can drag it from anywhere.

### Without SDL
```bash
cmake -S . -B build -DGAMEDUDE_BUILD_FRONTEND=OFF
cmake --build build
```
Builds only the core, the headless runner and the tests.

## Usage
```bash
./gamedude <rom.gb>
```

| Key | Button |
|---|---|
| Arrow keys | D-pad |
| Z | A |
| X | B |
| Enter | Start |
| Shift | Select |
| Tab (hold) | Fast forward |
| F5 / F8 | Save / load state |
| F12 | Screenshot |
| Esc | Quit |

Battery saves are written every 10 seconds while the game is changing them and again when you quit, but only if something changed. If a .sav file can't be used (for example it's too small) it's copied to .sav.bak first so it never gets overwritten. Screenshots are saved next to the ROM.

The headless runner can also be used on its own:
```bash
./gamedude_headless test <rom> [seconds]           # runs a test ROM and prints the result
./gamedude_headless compare <rom> <frames> <ref>   # compares the screen against a .pgm image
./gamedude_headless state <rom>                    # save state round trip
./gamedude_headless bench <rom> [frames]
```

## Not implemented
- Color (CGB) mode
- Pixel FIFO, mode 3 is a fixed length so effects in the middle of a line aren't exact
- STOP's low power mode
- The OAM corruption bug and wave RAM access while channel 3 is playing
- MBC1 multicart wiring
- Link cable

## Credits
- Test ROMs by Blargg, dmg-acid2 by Matt Currie
- Mooneye test suite by Joonas Javanainen (MIT, license in `tests/mooneye/LICENSE`)
