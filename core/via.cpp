#include "via.h"

void Via::reset() {
    ora = orb = ddra = ddrb = acr = pcr = ifr = ier = 0;
    t1Live = t2Live = false;
    srCount = 0;
    ca2o = cb2o = true;
    changedA();
    changedB();
}

uint8_t Via::outB() const {
    uint8_t v = orb | ~ddrb;
    if ((acr & 0x80)) v = (v & 0x7F) | (pb7 ? 0x80 : 0);
    return v;
}

void Via::tick(bool end) {
    if (!end) return;
    justSet = 0;
    if (t1Fresh) t1Fresh = false;
    else if (t1Reload) { t1c = t1l; t1Reload = false; }
    else if (t1c-- == 0) {
        t1Reload = true;
        if (t1Live) {
            ifr |= justSet = T1;
            if (!(acr & 0x40)) t1Live = false;
            pb7 = (acr & 0x40) ? !pb7 : true;
        }
    }
    if (t2Fresh) t2Fresh = false;
    else if (!(acr & 0x20) && t2c-- == 0 && t2Live) { ifr |= T2; justSet |= T2; t2Live = false; }
    if (srCount && --srCount == 0) ifr |= SR;
}

// Reading a counter clears its interrupt, except in the very cycle it was raised.
uint8_t Via::read(int reg) {
    switch (reg & 15) {
    case 0: {
        ifr &= ~CB1;
        if ((pcr & 0xA0) != 0x20) ifr &= ~CB2;
        uint8_t in = (acr & 2) ? latchB : pinsB();
        uint8_t v = (in & ~ddrb) | (orb & ddrb);
        if (acr & 0x80) v = (v & 0x7F) | (pb7 ? 0x80 : 0);
        return v;
    }
    case 1:
        ifr &= ~CA1;
        if ((pcr & 0x0A) != 0x02) ifr &= ~CA2;
        [[fallthrough]];
    case 15: return (acr & 1) ? latchA : (pinsA() & (ora | ~ddra));
    case 2: return ddrb;
    case 3: return ddra;
    case 4: ifr &= ~(T1 & ~justSet); return t1c & 0xFF;
    case 5: return t1c >> 8;
    case 6: return t1l & 0xFF;
    case 7: return t1l >> 8;
    case 8: ifr &= ~(T2 & ~justSet); return t2c & 0xFF;
    case 9: return t2c >> 8;
    case 10: ifr &= ~SR; srCount = (acr & 0x1C) ? 18 : 0; return sr;
    case 11: return acr;
    case 12: return pcr;
    case 13: return ifr | (irq() ? 0x80 : 0);
    default: return ier | 0x80;
    }
}

void Via::write(int reg, uint8_t v) {
    switch (reg & 15) {
    case 0:
        orb = v;
        ifr &= ~CB1;
        if ((pcr & 0xA0) != 0x20) ifr &= ~CB2;
        changedB();
        break;
    case 1:
        ifr &= ~CA1;
        if ((pcr & 0x0A) != 0x02) ifr &= ~CA2;
        [[fallthrough]];
    case 15: ora = v; changedA(); break;
    case 2: ddrb = v; changedB(); break;
    case 3: ddra = v; changedA(); break;
    case 4: case 6: t1l = (t1l & 0xFF00) | v; break;
    case 5:
        t1l = (t1l & 0xFF) | (v << 8);
        t1c = t1l;
        t1Fresh = true;
        t1Live = true;
        t1Reload = false;
        ifr &= ~T1;
        pb7 = false;
        break;
    case 7: t1l = (t1l & 0xFF) | (v << 8); ifr &= ~T1; break;
    case 8: t2l = v; break;
    case 9:
        t2c = t2l | (v << 8);
        t2Fresh = true;
        t2Live = true;
        ifr &= ~T2;
        break;
    case 10: sr = v; ifr &= ~SR; srCount = (acr & 0x1C) ? 18 : 0; break;
    case 11: acr = v; changedB(); break;
    case 12:
        pcr = v;
        if ((v & 0x0E) == 0x0C) ca2o = false;
        else if ((v & 0x0E) == 0x0E) ca2o = true;
        if ((v & 0xE0) == 0xC0) cb2o = false;
        else if ((v & 0xE0) == 0xE0) cb2o = true;
        break;
    case 13: ifr &= ~(v & 0x7F); break;
    case 14: if (v & 0x80) ier |= v & 0x7F; else ier &= ~v; break;
    }
}

void Via::setCA1(bool lv) {
    if (lv == ca1) return;
    ca1 = lv;
    if (lv == !!(pcr & 1)) { if (!(ifr & CA1)) latchA = pinsA(); ifr |= CA1; }
}
void Via::setCA2(bool lv) {
    if (lv == ca2) return;
    ca2 = lv;
    if (!(pcr & 8) && lv == !!(pcr & 4)) ifr |= CA2;
}
void Via::setCB1(bool lv) {
    if (lv == cb1) return;
    cb1 = lv;
    if (lv == !!(pcr & 0x10)) { if (!(ifr & CB1)) latchB = pinsB(); ifr |= CB1; }
}
void Via::setCB2(bool lv) {
    if (lv == cb2) return;
    cb2 = lv;
    if (!(pcr & 0x80) && lv == !!(pcr & 0x40)) ifr |= CB2;
}
