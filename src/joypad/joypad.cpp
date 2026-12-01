#include "joypad.h"
#include "memory/interrupts.h"

uint8_t Joypad::read() const {
    uint8_t result = 0xCF | select;

    // Both rows can be selected at once, then they get ANDed together
    if (!(select & 0x10)) result &= 0xF0 | (buttons & 0x0F);
    if (!(select & 0x20)) result &= 0xF0 | (buttons >> 4);

    return result;
}

// The interrupt fires when one of the 4 input lines the game can see goes
// from 1 to 0. That can happen from a press or from selecting a row that
// already has a button held, but not from pressing a button in a row that
// isn't selected.
void Joypad::checkInterrupt(uint8_t linesBefore) {
    uint8_t linesNow = read() & 0x0F;
    if (linesBefore & ~linesNow & 0x0F) ints.request(INT_JOYPAD);
}

void Joypad::write(uint8_t val) {
    uint8_t before = read() & 0x0F;
    select = val & 0x30;
    checkInterrupt(before);
}

void Joypad::press(Button btn) {
    uint8_t before = read() & 0x0F;
    buttons &= ~(1 << static_cast<int>(btn));
    checkInterrupt(before);
}

void Joypad::release(Button btn) {
    buttons |= 1 << static_cast<int>(btn);
}

void Joypad::releaseAll() {
    buttons = 0xFF;
}

void Joypad::saveState(StateWriter& w) const {
    // Buttons aren't saved, they come from the keyboard
    w.write(select);
}

void Joypad::loadState(StateReader& r) {
    r.read(select);
    select &= 0x30;
}