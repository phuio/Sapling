// 6522 Versatile Interface Adapter.
#pragma once
#include "stateio.h"
#include <cstdint>

class Via {
public:
    virtual ~Via() = default;
    void reset();
    uint8_t read(int reg);
    void write(int reg, uint8_t v);
    void tick(bool phi2End);        // twice per 1 MHz cycle; phi2End is the one that ends the cycle
    void state(StateIO &io) {
        io(ora, orb, ddra, ddrb, sr, acr, pcr, ifr, ier, latchA, latchB, t1c, t1l, t2c, t2l, t1Live, t2Live, t1Reload, pb7,
           t1Fresh, t2Fresh, justSet, srCount, ca1, ca2, cb1, cb2, ca2o, cb2o);
    }
    bool irq() const { return ifr & ier & 0x7F; }

    void setCA1(bool lv);
    void setCA2(bool lv);
    void setCB1(bool lv);
    void setCB2(bool lv);
    uint8_t outA() const { return ora | ~ddra; }
    uint8_t outB() const;
    bool ca2Out() const { return ca2o; }
    bool cb2Out() const { return cb2o; }

protected:
    virtual uint8_t pinsA() { return 0xFF; }    // levels driven from outside
    virtual uint8_t pinsB() { return 0xFF; }
    virtual void changedA() {}
    virtual void changedB() {}

    uint8_t ora = 0, orb = 0, ddra = 0, ddrb = 0;

private:
    enum { CA2 = 1, CA1 = 2, SR = 4, CB2 = 8, CB1 = 16, T2 = 32, T1 = 64 };
    uint8_t sr = 0, acr = 0, pcr = 0, ifr = 0, ier = 0, latchA = 0xFF, latchB = 0xFF;
    uint16_t t1c = 0xFFFF, t1l = 0xFFFF, t2c = 0xFFFF;
    uint8_t t2l = 0xFF;
    bool t1Live = false, t2Live = false, t1Reload = false, pb7 = true;
    bool t1Fresh = false, t2Fresh = false;
    uint8_t justSet = 0;
    int srCount = 0;
    bool ca1 = true, ca2 = true, cb1 = true, cb2 = true, ca2o = true, cb2o = true;
};
