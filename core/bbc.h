// BBC Micro Model B, B+ and Master 128.
#pragma once
#include "bbcvideo.h"
#include "machine.h"
#include "via.h"

class Bbc : public Machine {
public:
    explicit Bbc(Model m);
    void powerOn() override;
    void breakKey() override;
    uint8_t read(uint16_t a) override;
    void write(uint16_t a, uint8_t v) override;
    uint8_t peek(uint16_t a) override;
    void state(StateIO &io) override;
    bool tapeMotor() const override { return serialCtl & 0x80; }
    bool capsLed() const override { return !(ic32 & 0x40); }
    bool shiftLed() const override { return !(ic32 & 0x80); }

protected:
    void keyChanged() override { updateKeyLine(); }
    uint64_t fdcNow() const override { return master || model != Model::B ? wdTicks : fdTicks; }

private:
    struct SysVia : Via {
        Bbc &m;
        explicit SysVia(Bbc &b) : m(b) {}
        uint8_t pinsA() override { return m.slowBus(); }
        uint8_t pinsB() override { return m.portB(); }
        void changedA() override { m.busChanged(); }
        void changedB() override { m.latchChanged(); }
    };

    void advance(int n) { while (n--) tick(); }
    void tick();
    void slowCycle() { advance((now & 1) ? 3 : 2); }
    static bool isSlow(uint16_t a) {
        return a < 0xFE00 || a < 0xFE20 || (a >= 0xFE40 && a < 0xFE80) || (a >= 0xFEC0 && a < 0xFEE0);
    }
    uint8_t *map(uint16_t a, bool writing);
    uint8_t ioRead(uint16_t a);
    void ioWrite(uint16_t a, uint8_t v);

    uint8_t slowBus();
    uint8_t portB();
    void busChanged();
    void latchChanged();
    void ic32Changed(uint8_t was);
    void updateKeyLine();
    void rtcSignals();
    uint8_t rtcRead();
    void setAcccon(uint8_t v);

    // 6850 ACIA and the serial ULA
    void aciaTick();
    uint8_t aciaStatus();
    bool aciaIrq() const {
        return ((aciaCtl & 0x80) && (rdrf || dcd || overrun)) || ((aciaCtl & 0x60) == 0x20 && tdre);
    }

    const bool master, bplus;
    BbcVideo video;
    SysVia sys;
    Via user;
    SN76489 sn;
    I8271 fd8271;
    WD1770 wd;
    uint64_t wdTicks = 0, fdTicks = 0;

    std::array<uint8_t, 32768> ram{}, shadow{};
    std::array<uint8_t, 16384> priv{};      // B+: 12K at &8000. Master: ANDY 4K, then HAZEL 8K at +&2000
    uint8_t ic32 = 0xFF, romsel = 0, acccon = 0;
    bool wasAs = false, wasDs = false;
    uint8_t rtcAddr = 0;

    uint8_t aciaCtl = 0, rxData = 0, txData = 0, serialCtl = 0;
    bool rdrf = false, tdre = true, dcd = false, overrun = false;
    int64_t toneTicks = 0, txWait = 0;

    uint8_t adcStatus = 0x40;
    uint16_t adcValue = 0;
    int adcWait = 0;
    uint8_t wdCtl = 0;
};
