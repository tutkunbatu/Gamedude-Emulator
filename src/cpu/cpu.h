#ifndef CPU_H
#define CPU_H

#include <cstdint>
#include "state.h"

class MMU;
struct Interrupts;

// Flag bits in F
const uint8_t FLAG_Z = 0x80;
const uint8_t FLAG_N = 0x40;
const uint8_t FLAG_H = 0x20;
const uint8_t FLAG_C = 0x10;

// Values the DMG boot ROM leaves behind when it jumps to 0x100
struct Registers {
    uint8_t a = 0x01, f = 0xB0;
    uint8_t b = 0x00, c = 0x13;
    uint8_t d = 0x00, e = 0xD8;
    uint8_t h = 0x01, l = 0x4D;
    uint16_t sp = 0xFFFE;
    uint16_t pc = 0x0100;

    uint16_t getAF() const { return (a << 8) | f; }
    uint16_t getBC() const { return (b << 8) | c; }
    uint16_t getDE() const { return (d << 8) | e; }
    uint16_t getHL() const { return (h << 8) | l; }

    void setAF(uint16_t v) { a = v >> 8; f = v & 0xF0; } // low nibble of F is always 0
    void setBC(uint16_t v) { b = v >> 8; c = v & 0xFF; }
    void setDE(uint16_t v) { d = v >> 8; e = v & 0xFF; }
    void setHL(uint16_t v) { h = v >> 8; l = v & 0xFF; }
};

class CPU {
public:
    CPU(MMU& mmu, Interrupts& ints);

    // Runs one instruction (or one interrupt dispatch / halted cycle).
    // Time is advanced on the bus as each memory access happens.
    void step();

    const Registers& getRegisters() const { return regs; }
    bool isHalted() const { return halted; }
    bool isLocked() const { return locked; }

    void saveState(StateWriter& w) const;
    void loadState(StateReader& r);

private:
    // Every bus access takes one M-cycle (4 T-cycles)
    uint8_t read(uint16_t addr);
    void write(uint16_t addr, uint8_t val);
    void idle();

    uint8_t fetch();
    uint16_t fetch16();
    void push(uint16_t val);
    uint16_t pop();

    void serviceInterrupt();
    void execute(uint8_t op);
    void executeCB();

    // Register encoding used by the opcodes: B C D E H L (HL) A
    uint8_t getReg(int idx);
    void setReg(int idx, uint8_t val);
    // BC DE HL SP
    uint16_t getPair(int idx) const;
    void setPair(int idx, uint16_t val);
    // NZ Z NC C
    bool condition(int cc) const;

    void setFlags(bool z, bool n, bool h, bool c);
    void alu(int op, uint8_t val);
    uint8_t inc(uint8_t val);
    uint8_t dec(uint8_t val);
    uint8_t shift(int op, uint8_t val);
    void addHL(uint16_t val);
    uint16_t addSP();
    void daa();

    MMU& mmu;
    Interrupts& ints;
    Registers regs;

    bool ime = false;
    int eiDelay = 0;     // EI takes effect after the next instruction
    bool halted = false;
    bool haltBug = false;
    bool locked = false; // illegal opcode hangs the real CPU
};

#endif