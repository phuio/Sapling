// 6502 / 65SC12 processor core. Every bus cycle is a real call to the bus, so
// the machine can advance its hardware (and stretch the clock) cycle by cycle.
#pragma once
#include "stateio.h"
#include <cstdint>

struct Bus {
    virtual ~Bus() = default;
    virtual uint8_t read(uint16_t addr) = 0;
    virtual void write(uint16_t addr, uint8_t value) = 0;
};

class CPU {
public:
    enum Flag : uint8_t { C = 1, Z = 2, I = 4, D = 8, B = 16, U = 32, V = 64, N = 128 };

    explicit CPU(Bus &b) : bus(b) {}

    uint8_t a = 0, x = 0, y = 0, s = 0xFD, p = U | I;
    uint16_t pc = 0;
    uint16_t opPc = 0;      // address of the instruction being executed
    bool cmos = false;      // false: NMOS 6502 with undocumented opcodes; true: 65SC12
    bool jammed = false;    // NMOS "KIL" opcode met

    void reset();
    void step();            // one instruction, or one interrupt entry
    void state(StateIO &io) { io(a, x, y, s, p, pc, opPc, jammed, irqLine, nmiLine, nmiLatch, pending); }
    void setIrq(bool on) { irqLine = on; }
    void setNmi(bool on) { if (on && !nmiLine) nmiLatch = true; nmiLine = on; }

private:
    Bus &bus;
    bool irqLine = false, nmiLine = false, nmiLatch = false, pending = false;

    // Interrupts are sampled at the start of each cycle, so what counts at the
    // end of an instruction is the state as of its penultimate cycle.
    void poll() { pending = nmiLatch || (irqLine && !(p & I)); }
    uint8_t rd(uint16_t ad) { poll(); return bus.read(ad); }
    void wr(uint16_t ad, uint8_t v) { poll(); bus.write(ad, v); }
    uint8_t fetch() { return rd(pc++); }
    void push(uint8_t v) { wr(0x100 | s--, v); }
    uint8_t pull() { return rd(0x100 | ++s); }
    void nz(uint8_t v) { p = (p & ~(N | Z)) | (v & N) | (v ? 0 : Z); }
    void flag(uint8_t f, bool on) { if (on) p |= f; else p &= ~f; }

    void interrupt(bool brk);
    uint16_t zp() { return fetch(); }
    uint16_t zpi(uint8_t idx);
    uint16_t abs();
    uint16_t absi(uint8_t idx, bool always);
    uint16_t izx();
    uint16_t izy(bool always);
    uint16_t izp();
    uint16_t index(uint16_t base, uint8_t idx, bool always);

    void adc(uint8_t v);
    void sbc(uint8_t v);
    void cmp(uint8_t r, uint8_t v) { flag(C, r >= v); nz(r - v); }
    void bit(uint8_t v) { p = (p & ~(N | V | Z)) | (v & 0xC0) | ((a & v) ? 0 : Z); }
    uint8_t asl(uint8_t v) { flag(C, v & 0x80); v <<= 1; nz(v); return v; }
    uint8_t lsr(uint8_t v) { flag(C, v & 1); v >>= 1; nz(v); return v; }
    uint8_t rol(uint8_t v) { uint8_t c = p & C; flag(C, v & 0x80); v = uint8_t(v << 1) | c; nz(v); return v; }
    uint8_t ror(uint8_t v) { uint8_t c = p & C; flag(C, v & 1); v = uint8_t(v >> 1) | (c << 7); nz(v); return v; }
    uint8_t inc(uint8_t v) { nz(++v); return v; }
    uint8_t dec(uint8_t v) { nz(--v); return v; }
    template <class F> uint8_t rmw(uint16_t ad, F f);
    void branch(bool take);
    void unstableStore(uint16_t base, uint8_t idx, uint8_t v);

    bool stepCmos(uint8_t op);   // opcodes that differ on the 65SC12
    void stepCommon(uint8_t op);
};
