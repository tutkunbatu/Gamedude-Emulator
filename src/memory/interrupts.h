#ifndef INTERRUPTS_H
#define INTERRUPTS_H

#include <cstdint>

// Bits in IE (FFFF) and IF (FF0F), lower bit = higher priority
enum : uint8_t {
    INT_VBLANK = 0x01,
    INT_STAT   = 0x02,
    INT_TIMER  = 0x04,
    INT_SERIAL = 0x08,
    INT_JOYPAD = 0x10,
};

struct Interrupts {
    uint8_t flag = 0xE1;
    uint8_t enable = 0x00;

    void request(uint8_t bit) { flag |= bit; }
    uint8_t pending() const { return flag & enable & 0x1F; }
};

#endif