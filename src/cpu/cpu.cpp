#include "cpu.h"
#include "memory/mmu.h"
#include "memory/interrupts.h"

CPU::CPU(MMU& mmu, Interrupts& ints) : mmu(mmu), ints(ints) {}

uint8_t CPU::read(uint16_t addr) {
    mmu.tick();
    return mmu.read(addr);
}

void CPU::write(uint16_t addr, uint8_t val) {
    mmu.tick();
    mmu.write(addr, val);
}

void CPU::idle() {
    mmu.tick();
}

uint8_t CPU::fetch() {
    uint8_t val = read(regs.pc);
    // HALT bug: PC fails to increment once
    if (haltBug)
        haltBug = false;
    else
        regs.pc++;
    return val;
}

uint16_t CPU::fetch16() {
    uint16_t lo = fetch();
    uint16_t hi = fetch();
    return lo | (hi << 8);
}

void CPU::push(uint16_t val) {
    write(--regs.sp, val >> 8);
    write(--regs.sp, val & 0xFF);
}

uint16_t CPU::pop() {
    uint16_t lo = read(regs.sp++);
    uint16_t hi = read(regs.sp++);
    return lo | (hi << 8);
}

void CPU::step() {
    if (locked) {
        idle();
        return;
    }

    if (halted) {
        idle();
        // Any pending interrupt wakes the CPU, even with IME off
        if (ints.pending()) halted = false;
        return;
    }

    if (ime && ints.pending()) {
        serviceInterrupt();
        return;
    }

    execute(fetch());

    if (eiDelay > 0 && --eiDelay == 0) ime = true;
}

void CPU::serviceInterrupt() {
    // EI right before a HALT that hit the HALT bug: the interrupt returns to
    // the HALT and runs it again, the bug doesn't carry into the handler
    if (haltBug) {
        haltBug = false;
        regs.pc--;
    }

    ime = false;
    idle();
    idle();
    write(--regs.sp, regs.pc >> 8);

    // Pushing the high byte can overwrite IE, so the vector is picked after it
    uint8_t pending = ints.pending();
    write(--regs.sp, regs.pc & 0xFF);

    if (pending == 0) {
        regs.pc = 0x0000;
    } else {
        int bit = 0;
        while (!(pending & (1 << bit))) bit++;
        ints.flag &= ~(1 << bit);
        regs.pc = 0x40 + bit * 8;
    }
    idle();
}

uint8_t CPU::getReg(int idx) {
    switch (idx) {
        case 0: return regs.b;
        case 1: return regs.c;
        case 2: return regs.d;
        case 3: return regs.e;
        case 4: return regs.h;
        case 5: return regs.l;
        case 6: return read(regs.getHL());
        default: return regs.a;
    }
}

void CPU::setReg(int idx, uint8_t val) {
    switch (idx) {
        case 0: regs.b = val; break;
        case 1: regs.c = val; break;
        case 2: regs.d = val; break;
        case 3: regs.e = val; break;
        case 4: regs.h = val; break;
        case 5: regs.l = val; break;
        case 6: write(regs.getHL(), val); break;
        default: regs.a = val; break;
    }
}

uint16_t CPU::getPair(int idx) const {
    switch (idx) {
        case 0: return regs.getBC();
        case 1: return regs.getDE();
        case 2: return regs.getHL();
        default: return regs.sp;
    }
}

void CPU::setPair(int idx, uint16_t val) {
    switch (idx) {
        case 0: regs.setBC(val); break;
        case 1: regs.setDE(val); break;
        case 2: regs.setHL(val); break;
        default: regs.sp = val; break;
    }
}

bool CPU::condition(int cc) const {
    switch (cc) {
        case 0: return !(regs.f & FLAG_Z);
        case 1: return regs.f & FLAG_Z;
        case 2: return !(regs.f & FLAG_C);
        default: return regs.f & FLAG_C;
    }
}

void CPU::setFlags(bool z, bool n, bool h, bool c) {
    regs.f = (z ? FLAG_Z : 0) | (n ? FLAG_N : 0) | (h ? FLAG_H : 0) | (c ? FLAG_C : 0);
}

// ADD ADC SUB SBC AND XOR OR CP
void CPU::alu(int op, uint8_t val) {
    int a = regs.a;
    int carry = (regs.f & FLAG_C) ? 1 : 0;
    int res;

    switch (op) {
        case 0:
        case 1: {
            int c = (op == 1) ? carry : 0;
            res = a + val + c;
            setFlags((res & 0xFF) == 0, false, (a & 0xF) + (val & 0xF) + c > 0xF, res > 0xFF);
            regs.a = res;
            break;
        }
        case 2:
        case 3:
        case 7: {
            int c = (op == 3) ? carry : 0;
            res = a - val - c;
            setFlags((res & 0xFF) == 0, true, (a & 0xF) - (val & 0xF) - c < 0, res < 0);
            if (op != 7) regs.a = res; // CP only sets flags
            break;
        }
        case 4:
            regs.a &= val;
            setFlags(regs.a == 0, false, true, false);
            break;
        case 5:
            regs.a ^= val;
            setFlags(regs.a == 0, false, false, false);
            break;
        case 6:
            regs.a |= val;
            setFlags(regs.a == 0, false, false, false);
            break;
    }
}

uint8_t CPU::inc(uint8_t val) {
    uint8_t res = val + 1;
    setFlags(res == 0, false, (val & 0xF) == 0xF, regs.f & FLAG_C);
    return res;
}

uint8_t CPU::dec(uint8_t val) {
    uint8_t res = val - 1;
    setFlags(res == 0, true, (val & 0xF) == 0, regs.f & FLAG_C);
    return res;
}

// RLC RRC RL RR SLA SRA SWAP SRL
uint8_t CPU::shift(int op, uint8_t val) {
    int carryIn = (regs.f & FLAG_C) ? 1 : 0;
    bool carry = false;
    uint8_t res;

    switch (op) {
        case 0: carry = val & 0x80; res = (val << 1) | (val >> 7); break;
        case 1: carry = val & 0x01; res = (val >> 1) | (val << 7); break;
        case 2: carry = val & 0x80; res = (val << 1) | carryIn; break;
        case 3: carry = val & 0x01; res = (val >> 1) | (carryIn << 7); break;
        case 4: carry = val & 0x80; res = val << 1; break;
        case 5: carry = val & 0x01; res = (val >> 1) | (val & 0x80); break;
        case 6: res = (val << 4) | (val >> 4); break;
        default: carry = val & 0x01; res = val >> 1; break;
    }
    setFlags(res == 0, false, false, carry);
    return res;
}

void CPU::addHL(uint16_t val) {
    uint16_t hl = regs.getHL();
    int res = hl + val;
    setFlags(regs.f & FLAG_Z, false, (hl & 0xFFF) + (val & 0xFFF) > 0xFFF, res > 0xFFFF);
    regs.setHL(res);
    idle();
}

// SP + signed immediate, used by ADD SP,e and LD HL,SP+e.
// H and C come from the unsigned add of the low byte.
uint16_t CPU::addSP() {
    uint8_t e = fetch();
    uint16_t sp = regs.sp;
    setFlags(false, false, (sp & 0xF) + (e & 0xF) > 0xF, (sp & 0xFF) + e > 0xFF);
    return sp + static_cast<int8_t>(e);
}

void CPU::daa() {
    uint8_t a = regs.a;
    bool carry = regs.f & FLAG_C;

    if (!(regs.f & FLAG_N)) {
        if (carry || a > 0x99) {
            a += 0x60;
            carry = true;
        }
        if ((regs.f & FLAG_H) || (a & 0x0F) > 0x09) a += 0x06;
    } else {
        if (carry) a -= 0x60;
        if (regs.f & FLAG_H) a -= 0x06;
    }

    regs.a = a;
    setFlags(a == 0, regs.f & FLAG_N, false, carry);
}

void CPU::execute(uint8_t op) {
    // 0x40-0x7F: LD r, r' (0x76 is HALT)
    if (op >= 0x40 && op < 0x80) {
        if (op == 0x76) {
            // With IME off and an interrupt already pending HALT doesn't stop,
            // and the next byte gets read twice
            if (!ime && ints.pending())
                haltBug = true;
            else
                halted = true;
            return;
        }
        setReg((op >> 3) & 7, getReg(op & 7));
        return;
    }

    // 0x80-0xBF: ALU A, r
    if (op >= 0x80 && op < 0xC0) {
        alu((op >> 3) & 7, getReg(op & 7));
        return;
    }

    uint16_t addr;
    int r = (op >> 3) & 7;

    switch (op) {
    case 0x00: break; // NOP

    case 0x01: case 0x11: case 0x21: case 0x31: // LD rr, nn
        setPair(op >> 4, fetch16());
        break;

    case 0x02: write(regs.getBC(), regs.a); break;
    case 0x12: write(regs.getDE(), regs.a); break;
    case 0x22: write(regs.getHL(), regs.a); regs.setHL(regs.getHL() + 1); break;
    case 0x32: write(regs.getHL(), regs.a); regs.setHL(regs.getHL() - 1); break;
    case 0x0A: regs.a = read(regs.getBC()); break;
    case 0x1A: regs.a = read(regs.getDE()); break;
    case 0x2A: regs.a = read(regs.getHL()); regs.setHL(regs.getHL() + 1); break;
    case 0x3A: regs.a = read(regs.getHL()); regs.setHL(regs.getHL() - 1); break;

    case 0x03: case 0x13: case 0x23: case 0x33: // INC rr
        setPair(op >> 4, getPair(op >> 4) + 1);
        idle();
        break;
    case 0x0B: case 0x1B: case 0x2B: case 0x3B: // DEC rr
        setPair(op >> 4, getPair(op >> 4) - 1);
        idle();
        break;

    case 0x04: case 0x0C: case 0x14: case 0x1C: case 0x24: case 0x2C: case 0x34: case 0x3C:
        setReg(r, inc(getReg(r)));
        break;
    case 0x05: case 0x0D: case 0x15: case 0x1D: case 0x25: case 0x2D: case 0x35: case 0x3D:
        setReg(r, dec(getReg(r)));
        break;
    case 0x06: case 0x0E: case 0x16: case 0x1E: case 0x26: case 0x2E: case 0x36: case 0x3E:
        setReg(r, fetch());
        break;

    // RLCA RRCA RLA RRA, same as the CB versions but Z is always cleared
    case 0x07: case 0x0F: case 0x17: case 0x1F:
        regs.a = shift(r, regs.a);
        regs.f &= ~FLAG_Z;
        break;

    case 0x08: // LD (nn), SP
        addr = fetch16();
        write(addr, regs.sp & 0xFF);
        write(addr + 1, regs.sp >> 8);
        break;

    case 0x09: case 0x19: case 0x29: case 0x39: // ADD HL, rr
        addHL(getPair(op >> 4));
        break;

    case 0x10: fetch(); break; // STOP, treated as a 2 byte NOP

    case 0x18: case 0x20: case 0x28: case 0x30: case 0x38: { // JR
        int8_t e = static_cast<int8_t>(fetch());
        if (op == 0x18 || condition(r & 3)) {
            idle();
            regs.pc += e;
        }
        break;
    }

    case 0x27: daa(); break;
    case 0x2F: // CPL
        regs.a = ~regs.a;
        regs.f |= FLAG_N | FLAG_H;
        break;
    case 0x37: // SCF
        regs.f = (regs.f & FLAG_Z) | FLAG_C;
        break;
    case 0x3F: // CCF
        regs.f = (regs.f & (FLAG_Z | FLAG_C)) ^ FLAG_C;
        break;

    case 0xC0: case 0xC8: case 0xD0: case 0xD8: // RET cc
        idle();
        if (condition(r & 3)) {
            regs.pc = pop();
            idle();
        }
        break;
    case 0xC9: // RET
        regs.pc = pop();
        idle();
        break;
    case 0xD9: // RETI
        regs.pc = pop();
        idle();
        ime = true;
        break;

    case 0xC1: case 0xD1: case 0xE1: // POP rr
        setPair((op >> 4) & 3, pop());
        break;
    case 0xF1: regs.setAF(pop()); break;

    case 0xC5: case 0xD5: case 0xE5: // PUSH rr
        idle();
        push(getPair((op >> 4) & 3));
        break;
    case 0xF5:
        idle();
        push(regs.getAF());
        break;

    case 0xC2: case 0xCA: case 0xD2: case 0xDA: // JP cc, nn
        addr = fetch16();
        if (condition(r & 3)) {
            idle();
            regs.pc = addr;
        }
        break;
    case 0xC3:
        addr = fetch16();
        idle();
        regs.pc = addr;
        break;
    case 0xE9: regs.pc = regs.getHL(); break;

    case 0xC4: case 0xCC: case 0xD4: case 0xDC: case 0xCD: // CALL
        addr = fetch16();
        if (op == 0xCD || condition(r & 3)) {
            idle();
            push(regs.pc);
            regs.pc = addr;
        }
        break;

    case 0xC7: case 0xCF: case 0xD7: case 0xDF: case 0xE7: case 0xEF: case 0xF7: case 0xFF: // RST
        idle();
        push(regs.pc);
        regs.pc = op & 0x38;
        break;

    case 0xC6: case 0xCE: case 0xD6: case 0xDE: case 0xE6: case 0xEE: case 0xF6: case 0xFE:
        alu(r, fetch());
        break;

    case 0xCB: executeCB(); break;

    // High page I/O
    case 0xE0: write(0xFF00 | fetch(), regs.a); break;
    case 0xF0: regs.a = read(0xFF00 | fetch()); break;
    case 0xE2: write(0xFF00 | regs.c, regs.a); break;
    case 0xF2: regs.a = read(0xFF00 | regs.c); break;
    case 0xEA: write(fetch16(), regs.a); break;
    case 0xFA: regs.a = read(fetch16()); break;

    case 0xE8: // ADD SP, e
        regs.sp = addSP();
        idle();
        idle();
        break;
    case 0xF8: // LD HL, SP+e
        regs.setHL(addSP());
        idle();
        break;
    case 0xF9:
        regs.sp = regs.getHL();
        idle();
        break;

    case 0xF3: // DI
        ime = false;
        eiDelay = 0;
        break;
    case 0xFB: // EI
        // A second EI right after the first doesn't push the enable back
        if (!ime && eiDelay == 0) eiDelay = 2;
        break;

    default:
        // D3 DB DD E3 E4 EB EC ED F4 FC FD freeze the CPU
        locked = true;
        break;
    }
}

void CPU::executeCB() {
    uint8_t op = fetch();
    int r = op & 7;
    int bit = (op >> 3) & 7;
    uint8_t val = getReg(r);

    switch (op >> 6) {
        case 0:
            setReg(r, shift(bit, val));
            break;
        case 1: // BIT, no write back
            regs.f = (regs.f & FLAG_C) | FLAG_H | ((val >> bit) & 1 ? 0 : FLAG_Z);
            break;
        case 2:
            setReg(r, val & ~(1 << bit));
            break;
        case 3:
            setReg(r, val | (1 << bit));
            break;
    }
}

void CPU::saveState(StateWriter& w) const {
    const uint8_t r8[8] = { regs.a, regs.f, regs.b, regs.c, regs.d, regs.e, regs.h, regs.l };
    w.write(r8);
    w.write(regs.sp);
    w.write(regs.pc);
    w.write(ime);
    w.write(eiDelay);
    w.write(halted);
    w.write(haltBug);
    w.write(locked);
}

void CPU::loadState(StateReader& r) {
    uint8_t r8[8];
    r.read(r8);
    regs.a = r8[0];
    regs.f = r8[1] & 0xF0;
    regs.b = r8[2];
    regs.c = r8[3];
    regs.d = r8[4];
    regs.e = r8[5];
    regs.h = r8[6];
    regs.l = r8[7];
    r.read(regs.sp);
    r.read(regs.pc);
    r.read(ime);
    r.read(eiDelay);
    r.read(halted);
    r.read(haltBug);
    r.read(locked);
    if (eiDelay < 0 || eiDelay > 2) r.fail();
}