#ifndef JOYPAD_H
#define JOYPAD_H

#include <cstdint>
#include "state.h"

struct Interrupts;

// Bit positions in the button byte, low nibble is the d-pad and high nibble the buttons
enum class Button : uint8_t {
    Right = 0, Left = 1, Up = 2, Down = 3,
    A = 4, B = 5, Select = 6, Start = 7,
};

class Joypad {
public:
    Joypad(Interrupts& ints) : ints(ints) {}

    uint8_t read() const;
    void write(uint8_t val);

    void press(Button btn);
    void release(Button btn);
    void releaseAll();

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    void checkInterrupt(uint8_t linesBefore);

    Interrupts& ints;
    uint8_t select = 0x00; // both rows selected after the boot ROM, reads 0xCF
    uint8_t buttons = 0xFF; // 0 = pressed
};

#endif