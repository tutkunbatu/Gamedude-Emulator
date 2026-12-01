#include "timer.h"
#include "memory/interrupts.h"

// Counter bit that clocks TIMA for each TAC speed (4096, 262144, 65536, 16384 Hz)
static const uint16_t TAC_MASK[4] = { 1 << 9, 1 << 3, 1 << 5, 1 << 7 };

// TIMA goes up on the falling edge of (enable AND selected counter bit).
// Modeling it this way also gets the glitches where writing DIV or TAC ticks it.
bool Timer::timerSignal() const {
    return (tac & 0x04) && (counter & TAC_MASK[tac & 0x03]);
}

void Timer::incrementTIMA() {
    if (++tima == 0) overflowed = true;
}

// Steps 4 cycles at a time, the lowest bit we look at is bit 3 so nothing is missed.
// After TIMA overflows it reads 0 for one M-cycle, then TMA gets loaded in the next one.
void Timer::tick(int cycles) {
    for (int i = 0; i < cycles; i += 4) {
        reloading = false;
        if (overflowed) {
            overflowed = false;
            reloading = true;
            tima = tma;
            ints.request(INT_TIMER);
        }

        bool before = timerSignal();
        counter += 4;
        if (before && !timerSignal()) incrementTIMA();
    }
}

uint8_t Timer::read(uint16_t addr) const {
    switch (addr) {
        case 0xFF04: return counter >> 8;
        case 0xFF05: return tima;
        case 0xFF06: return tma;
        default: return tac | 0xF8;
    }
}

void Timer::write(uint16_t addr, uint8_t val) {
    bool before = timerSignal();

    switch (addr) {
        case 0xFF04:
            counter = 0;
            break;
        case 0xFF05:
            // In the cycle after the overflow a write cancels the reload,
            // in the reload cycle itself the write is lost
            if (!reloading) {
                tima = val;
                overflowed = false;
            }
            break;
        case 0xFF06:
            // Writing TMA while it's being loaded goes into TIMA too
            tma = val;
            if (reloading) tima = val;
            break;
        case 0xFF07:
            tac = val & 0x07;
            break;
    }

    if (before && !timerSignal()) incrementTIMA();
}

void Timer::saveState(StateWriter& w) const {
    w.write(counter);
    w.write(tima);
    w.write(tma);
    w.write(tac);
    w.write(overflowed);
    w.write(reloading);
}

void Timer::loadState(StateReader& r) {
    r.read(counter);
    r.read(tima);
    r.read(tma);
    r.read(tac);
    r.read(overflowed);
    r.read(reloading);
    if (tac > 0x07) r.fail();
}