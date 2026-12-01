#ifndef TIMER_H
#define TIMER_H

#include <cstdint>
#include "state.h"

struct Interrupts;

class Timer {
public:
    Timer(Interrupts& ints) : ints(ints) {}

    void tick(int cycles);

    // FF04-FF07
    uint8_t read(uint16_t addr) const;
    void write(uint16_t addr, uint8_t val);

    // The internal 16 bit counter, the serial clock runs off it too
    uint16_t getCounter() const { return counter; }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    bool timerSignal() const;
    void incrementTIMA();

    Interrupts& ints;
    // DIV is the upper byte. 0xABC8 is where the boot ROM leaves it, one M-cycle
    // before the first fetch since time moves before each access here.
    uint16_t counter = 0xABC8;
    uint8_t tima = 0x00;
    uint8_t tma = 0x00;
    uint8_t tac = 0x00;
    bool overflowed = false; // TIMA overflowed and reads 0, TMA goes in next M-cycle
    bool reloading = false;  // this M-cycle is the one TMA was loaded in
};

#endif