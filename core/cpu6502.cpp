#include "cpu6502.h"

void CPU::reset() {
    jammed = false;
    nmiLatch = false;
    rd(pc); rd(pc);
    rd(0x100 | s--); rd(0x100 | s--); rd(0x100 | s--);
    p |= I | U;
    if (cmos) p &= ~D;
    pc = rd(0xFFFC);
    pc |= rd(0xFFFD) << 8;
    pending = false;
}

void CPU::interrupt(bool brk) {
    if (!brk) { rd(pc); rd(pc); }
    push(pc >> 8);
    push(pc & 0xFF);
    push((p & ~B) | U | (brk ? B : 0));
    // An NMI arriving this late steals the vector of a BRK or IRQ.
    uint16_t vec = nmiLatch ? 0xFFFA : 0xFFFE;
    if (nmiLatch) nmiLatch = false;
    p |= I;
    if (cmos) p &= ~D;
    pc = rd(vec);
    pc |= rd(vec + 1) << 8;
    pending = false;
}

void CPU::step() {
    if (jammed) { rd(0xFFFF); pending = false; return; }
    if (pending) { opPc = pc; interrupt(false); return; }
    opPc = pc;
    uint8_t op = fetch();
    if (cmos && stepCmos(op)) return;
    stepCommon(op);
}

// ---- addressing -----------------------------------------------------------

uint16_t CPU::zpi(uint8_t idx) {
    uint8_t z = fetch();
    rd(cmos ? uint16_t(pc - 1) : z);
    return uint8_t(z + idx);
}

uint16_t CPU::abs() {
    uint16_t lo = fetch();
    return lo | (fetch() << 8);
}

uint16_t CPU::index(uint16_t base, uint8_t idx, bool always) {
    uint16_t ea = base + idx;
    bool cross = (ea ^ base) & 0xFF00;
    if (cross || always) {
        if (cmos) rd(cross ? uint16_t(pc - 1) : ea);
        else rd((base & 0xFF00) | (ea & 0xFF));
    }
    return ea;
}

uint16_t CPU::absi(uint8_t idx, bool always) { return index(abs(), idx, always); }

uint16_t CPU::izx() {
    uint8_t z = fetch();
    rd(cmos ? uint16_t(pc - 1) : z);
    z += x;
    uint16_t lo = rd(z);
    return lo | (rd(uint8_t(z + 1)) << 8);
}

uint16_t CPU::izp() {
    uint8_t z = fetch();
    uint16_t lo = rd(z);
    return lo | (rd(uint8_t(z + 1)) << 8);
}

uint16_t CPU::izy(bool always) {
    uint16_t base = izp(), ea = base + y;
    // On the 65SC12 a store's spare cycle doesn't touch the target unless a page is crossed.
    if (cmos && always && !((ea ^ base) & 0xFF00)) { rd(pc - 1); return ea; }
    return index(base, y, always);
}

// ---- arithmetic -----------------------------------------------------------

void CPU::adc(uint8_t v) {
    int c = p & C;
    int bin = a + v + c;
    if (!(p & D)) {
        flag(V, ~(a ^ v) & (a ^ bin) & 0x80);
        flag(C, bin > 0xFF);
        nz(a = bin);
        return;
    }
    int lo = (a & 15) + (v & 15) + c;
    if (lo > 9) lo = ((lo + 6) & 15) + 16;
    int r = (a & 0xF0) + (v & 0xF0) + lo;
    flag(V, ~(a ^ v) & (a ^ r) & 0x80);
    if (!cmos) p = (p & ~(N | Z)) | (r & N) | ((bin & 0xFF) ? 0 : Z);
    if (r >= 0xA0) r += 0x60;
    flag(C, r >= 0x100);
    a = r;
    if (cmos) { nz(a); rd(pc); }
}

void CPU::sbc(uint8_t v) {
    int borrow = (p & C) ? 0 : 1;
    int bin = a - v - borrow;
    uint8_t olda = a;
    flag(V, (olda ^ v) & (olda ^ bin) & 0x80);
    flag(C, bin >= 0);
    nz(bin);
    if (!(p & D)) { a = bin; return; }
    int lo = (olda & 15) - (v & 15) - borrow;
    if (cmos) {
        int r = bin;
        if (bin < 0) r -= 0x60;
        if (lo < 0) r -= 6;
        a = r;
        nz(a);
        rd(pc);
    } else {
        if (lo < 0) lo = ((lo - 6) & 15) - 16;
        int r = (olda & 0xF0) - (v & 0xF0) + lo;
        if (r < 0) r -= 0x60;
        a = r;
    }
}

template <class F> uint8_t CPU::rmw(uint16_t ad, F f) {
    uint8_t v = rd(ad);
    if (cmos) rd(ad); else wr(ad, v);
    v = f(v);
    wr(ad, v);
    return v;
}

void CPU::branch(bool take) {
    int8_t off = fetch();
    if (!take) return;
    bool was = pending;             // a taken branch doesn't poll in its extra cycle
    rd(pc);
    uint16_t dest = pc + off;
    if ((dest ^ pc) & 0xFF00) rd(cmos ? pc : uint16_t((pc & 0xFF00) | (dest & 0xFF)));
    else pending = was;
    pc = dest;
}

// SHA/SHX/SHY/TAS: the value is ANDed with the high byte of the address + 1.
void CPU::unstableStore(uint16_t base, uint8_t idx, uint8_t v) {
    uint16_t ea = base + idx;
    rd((base & 0xFF00) | (ea & 0xFF));
    v &= (base >> 8) + 1;
    if ((ea ^ base) & 0xFF00) ea = (ea & 0xFF) | (v << 8);
    wr(ea, v);
}

// ---- 65SC12 differences ---------------------------------------------------

bool CPU::stepCmos(uint8_t op) {
    uint16_t ad;
    switch (op) {
    case 0x04: rmw(zp(), [this](uint8_t v) { flag(Z, !(v & a)); return uint8_t(v | a); }); return true;   // TSB
    case 0x0C: rmw(abs(), [this](uint8_t v) { flag(Z, !(v & a)); return uint8_t(v | a); }); return true;
    case 0x14: rmw(zp(), [this](uint8_t v) { flag(Z, !(v & a)); return uint8_t(v & ~a); }); return true;  // TRB
    case 0x1C: rmw(abs(), [this](uint8_t v) { flag(Z, !(v & a)); return uint8_t(v & ~a); }); return true;
    case 0x12: nz(a |= rd(izp())); return true;
    case 0x32: nz(a &= rd(izp())); return true;
    case 0x52: nz(a ^= rd(izp())); return true;
    case 0x72: adc(rd(izp())); return true;
    case 0x92: wr(izp(), a); return true;
    case 0xB2: nz(a = rd(izp())); return true;
    case 0xD2: cmp(a, rd(izp())); return true;
    case 0xF2: sbc(rd(izp())); return true;
    case 0x1A: rd(pc); a = inc(a); return true;
    case 0x3A: rd(pc); a = dec(a); return true;
    case 0x34: bit(rd(zpi(x))); return true;
    case 0x3C: bit(rd(absi(x, false))); return true;
    case 0x89: flag(Z, !(a & fetch())); return true;
    case 0x5A: rd(pc); push(y); return true;
    case 0xDA: rd(pc); push(x); return true;
    case 0x7A: rd(pc); rd(0x100 | s); nz(y = pull()); return true;
    case 0xFA: rd(pc); rd(0x100 | s); nz(x = pull()); return true;
    case 0x64: wr(zp(), 0); return true;
    case 0x74: wr(zpi(x), 0); return true;
    case 0x9C: wr(abs(), 0); return true;
    case 0x9E: wr(absi(x, true), 0); return true;
    case 0x80: branch(true); return true;
    case 0x6C: { ad = abs(); rd(pc - 1); uint16_t lo = rd(ad); pc = lo | (rd(ad + 1) << 8); return true; }
    case 0x7C: { ad = abs(); rd(pc - 1); ad += x; uint16_t lo = rd(ad); pc = lo | (rd(ad + 1) << 8); return true; }
    // Shifts on abs,X save a cycle when no page is crossed.
    case 0x1E: rmw(absi(x, false), [this](uint8_t v) { return asl(v); }); return true;
    case 0x3E: rmw(absi(x, false), [this](uint8_t v) { return rol(v); }); return true;
    case 0x5E: rmw(absi(x, false), [this](uint8_t v) { return lsr(v); }); return true;
    case 0x7E: rmw(absi(x, false), [this](uint8_t v) { return ror(v); }); return true;
    case 0x02: case 0x22: case 0x42: case 0x62: case 0x82: case 0xC2: case 0xE2: fetch(); return true;
    case 0x44: rd(zp()); return true;
    case 0x54: case 0xD4: case 0xF4: rd(zpi(x)); return true;
    case 0x5C: abs(); for (int i = 0; i < 5; i++) rd(0xFFFF); return true;
    case 0xDC: case 0xFC: rd(abs()); return true;
    }
    int col = op & 0x0F;
    return col == 3 || col == 7 || col == 11 || col == 15;    // one-cycle, one-byte NOPs
}

// ---- NMOS set, shared by both --------------------------------------------

#define ALU(BASE, STMT)                                                        \
    case BASE + 0x01: { uint8_t v = rd(izx()); STMT; break; }                  \
    case BASE + 0x05: { uint8_t v = rd(zp()); STMT; break; }                   \
    case BASE + 0x09: { uint8_t v = fetch(); STMT; break; }                    \
    case BASE + 0x0D: { uint8_t v = rd(abs()); STMT; break; }                  \
    case BASE + 0x11: { uint8_t v = rd(izy(false)); STMT; break; }             \
    case BASE + 0x15: { uint8_t v = rd(zpi(x)); STMT; break; }                 \
    case BASE + 0x19: { uint8_t v = rd(absi(y, false)); STMT; break; }         \
    case BASE + 0x1D: { uint8_t v = rd(absi(x, false)); STMT; break; }

#define RMW(BASE, FN)                                                          \
    case BASE + 0x06: rmw(zp(), [this](uint8_t v) { return FN(v); }); break;   \
    case BASE + 0x0E: rmw(abs(), [this](uint8_t v) { return FN(v); }); break;  \
    case BASE + 0x16: rmw(zpi(x), [this](uint8_t v) { return FN(v); }); break; \
    case BASE + 0x1E: rmw(absi(x, true), [this](uint8_t v) { return FN(v); }); break;

// Undocumented read-modify-write-and-operate column (x3, x7, xB, xF).
#define RMWALU(BASE, FN, STMT)                                                 \
    case BASE + 0x03: { uint8_t v = rmw(izx(), [this](uint8_t w) { return FN(w); }); STMT; break; }        \
    case BASE + 0x07: { uint8_t v = rmw(zp(), [this](uint8_t w) { return FN(w); }); STMT; break; }         \
    case BASE + 0x0F: { uint8_t v = rmw(abs(), [this](uint8_t w) { return FN(w); }); STMT; break; }        \
    case BASE + 0x13: { uint8_t v = rmw(izy(true), [this](uint8_t w) { return FN(w); }); STMT; break; }    \
    case BASE + 0x17: { uint8_t v = rmw(zpi(x), [this](uint8_t w) { return FN(w); }); STMT; break; }       \
    case BASE + 0x1B: { uint8_t v = rmw(absi(y, true), [this](uint8_t w) { return FN(w); }); STMT; break; }\
    case BASE + 0x1F: { uint8_t v = rmw(absi(x, true), [this](uint8_t w) { return FN(w); }); STMT; break; }

void CPU::stepCommon(uint8_t op) {
    switch (op) {
    ALU(0x00, nz(a |= v))
    ALU(0x20, nz(a &= v))
    ALU(0x40, nz(a ^= v))
    ALU(0x60, adc(v))
    ALU(0xA0, nz(a = v))
    ALU(0xC0, cmp(a, v))
    ALU(0xE0, sbc(v))
    RMW(0x00, asl)
    RMW(0x20, rol)
    RMW(0x40, lsr)
    RMW(0x60, ror)
    RMW(0xC0, dec)
    RMW(0xE0, inc)
    RMWALU(0x00, asl, nz(a |= v))                                   // SLO
    RMWALU(0x20, rol, nz(a &= v))                                   // RLA
    RMWALU(0x40, lsr, nz(a ^= v))                                   // SRE
    RMWALU(0x60, ror, adc(v))                                       // RRA
    RMWALU(0xC0, dec, cmp(a, v))                                    // DCP
    RMWALU(0xE0, inc, sbc(v))                                       // ISC

    case 0x0A: rd(pc); a = asl(a); break;
    case 0x2A: rd(pc); a = rol(a); break;
    case 0x4A: rd(pc); a = lsr(a); break;
    case 0x6A: rd(pc); a = ror(a); break;

    // Stores
    case 0x81: wr(izx(), a); break;
    case 0x85: wr(zp(), a); break;
    case 0x8D: wr(abs(), a); break;
    case 0x91: wr(izy(true), a); break;
    case 0x95: wr(zpi(x), a); break;
    case 0x99: wr(absi(y, true), a); break;
    case 0x9D: wr(absi(x, true), a); break;
    case 0x84: wr(zp(), y); break;
    case 0x8C: wr(abs(), y); break;
    case 0x94: wr(zpi(x), y); break;
    case 0x86: wr(zp(), x); break;
    case 0x8E: wr(abs(), x); break;
    case 0x96: wr(zpi(y), x); break;

    // Index register loads and compares
    case 0xA0: nz(y = fetch()); break;
    case 0xA4: nz(y = rd(zp())); break;
    case 0xAC: nz(y = rd(abs())); break;
    case 0xB4: nz(y = rd(zpi(x))); break;
    case 0xBC: nz(y = rd(absi(x, false))); break;
    case 0xA2: nz(x = fetch()); break;
    case 0xA6: nz(x = rd(zp())); break;
    case 0xAE: nz(x = rd(abs())); break;
    case 0xB6: nz(x = rd(zpi(y))); break;
    case 0xBE: nz(x = rd(absi(y, false))); break;
    case 0xC0: cmp(y, fetch()); break;
    case 0xC4: cmp(y, rd(zp())); break;
    case 0xCC: cmp(y, rd(abs())); break;
    case 0xE0: cmp(x, fetch()); break;
    case 0xE4: cmp(x, rd(zp())); break;
    case 0xEC: cmp(x, rd(abs())); break;
    case 0x24: bit(rd(zp())); break;
    case 0x2C: bit(rd(abs())); break;

    // Implied
    case 0xAA: rd(pc); nz(x = a); break;
    case 0xA8: rd(pc); nz(y = a); break;
    case 0x8A: rd(pc); nz(a = x); break;
    case 0x98: rd(pc); nz(a = y); break;
    case 0xBA: rd(pc); nz(x = s); break;
    case 0x9A: rd(pc); s = x; break;
    case 0xE8: rd(pc); nz(++x); break;
    case 0xC8: rd(pc); nz(++y); break;
    case 0xCA: rd(pc); nz(--x); break;
    case 0x88: rd(pc); nz(--y); break;
    case 0x18: rd(pc); p &= ~C; break;
    case 0x38: rd(pc); p |= C; break;
    case 0x58: rd(pc); p &= ~I; break;
    case 0x78: rd(pc); p |= I; break;
    case 0xB8: rd(pc); p &= ~V; break;
    case 0xD8: rd(pc); p &= ~D; break;
    case 0xF8: rd(pc); p |= D; break;
    case 0xEA: rd(pc); break;

    // Stack
    case 0x48: rd(pc); push(a); break;
    case 0x08: rd(pc); push(p | B | U); break;
    case 0x68: rd(pc); rd(0x100 | s); nz(a = pull()); break;
    case 0x28: rd(pc); rd(0x100 | s); p = (pull() & ~B) | U; break;

    // Flow
    case 0x10: branch(!(p & N)); break;
    case 0x30: branch(p & N); break;
    case 0x50: branch(!(p & V)); break;
    case 0x70: branch(p & V); break;
    case 0x90: branch(!(p & C)); break;
    case 0xB0: branch(p & C); break;
    case 0xD0: branch(!(p & Z)); break;
    case 0xF0: branch(p & Z); break;
    case 0x4C: pc = abs(); break;
    case 0x6C: { uint16_t ad = abs(), lo = rd(ad); pc = lo | (rd((ad & 0xFF00) | uint8_t(ad + 1)) << 8); break; }
    case 0x20: {
        uint16_t lo = fetch();
        rd(0x100 | s);
        push(pc >> 8);
        push(pc & 0xFF);
        pc = lo | (rd(pc) << 8);
        break;
    }
    case 0x60: { rd(pc); rd(0x100 | s); uint16_t lo = pull(); pc = lo | (pull() << 8); rd(pc++); break; }
    case 0x40: {
        rd(pc); rd(0x100 | s);
        p = (pull() & ~B) | U;
        uint16_t lo = pull();
        pc = lo | (pull() << 8);
        break;
    }
    case 0x00: fetch(); interrupt(true); break;

    // ---- remaining undocumented NMOS opcodes ----
    case 0x83: wr(izx(), a & x); break;                             // SAX
    case 0x87: wr(zp(), a & x); break;
    case 0x8F: wr(abs(), a & x); break;
    case 0x97: wr(zpi(y), a & x); break;
    case 0xA3: nz(a = x = rd(izx())); break;                        // LAX
    case 0xA7: nz(a = x = rd(zp())); break;
    case 0xAF: nz(a = x = rd(abs())); break;
    case 0xB3: nz(a = x = rd(izy(false))); break;
    case 0xB7: nz(a = x = rd(zpi(y))); break;
    case 0xBF: nz(a = x = rd(absi(y, false))); break;
    case 0xAB: nz(a = x = (a | 0xEE) & fetch()); break;             // LXA
    case 0x8B: nz(a = (a | 0xEE) & x & fetch()); break;             // ANE
    case 0x0B: case 0x2B: nz(a &= fetch()); flag(C, a & 0x80); break;   // ANC
    case 0x4B: a = lsr(a & fetch()); break;                         // ALR
    case 0x6B: {                                                    // ARR
        uint8_t v = a & fetch();
        uint8_t r = uint8_t(v >> 1) | ((p & C) << 7);
        nz(r);
        flag(V, (r ^ v) & 0x40);
        if (p & D) {
            if ((v & 15) + (v & 1) > 5) r = (r & 0xF0) | ((r + 6) & 15);
            bool c = (v & 0xF0) + (v & 0x10) > 0x50;
            if (c) r += 0x60;
            flag(C, c);
        } else flag(C, r & 0x40);
        a = r;
        break;
    }
    case 0xCB: { uint8_t v = fetch(); int r = (a & x) - v; flag(C, r >= 0); nz(x = r); break; }  // SBX
    case 0xEB: sbc(fetch()); break;
    case 0xBB: nz(a = x = s = s & rd(absi(y, false))); break;       // LAS
    case 0x93: unstableStore(izp(), y, a & x); break;               // SHA
    case 0x9F: unstableStore(abs(), y, a & x); break;
    case 0x9E: unstableStore(abs(), y, x); break;                   // SHX
    case 0x9C: unstableStore(abs(), x, y); break;                   // SHY
    case 0x9B: s = a & x; unstableStore(abs(), y, s); break;        // TAS

    case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: rd(pc); break;
    case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2: fetch(); break;
    case 0x04: case 0x44: case 0x64: rd(zp()); break;
    case 0x0C: rd(abs()); break;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4: rd(zpi(x)); break;
    case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC: rd(absi(x, false)); break;

    default: jammed = true; break;                                  // KIL
    }
}
