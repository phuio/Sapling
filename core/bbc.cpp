#include "bbc.h"
#include <ctime>

// Factory settings for the Master's configuration memory (register 14 onwards).
static const uint8_t cmosDefaults[] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0xC9, 0xFF, 0xFF, 0x00, 0x00,
    0x17, 0x80, 0x32, 0x08, 0x0A, 0x2D, 0xA0};

Bbc::Bbc(Model m)
    : Machine(m), master(m == Model::Master), bplus(m == Model::BPlus),
      video(screen), sys(*this), fd8271(drives), wd(drives) {
    cpu.cmos = master;
    video.ram = ram.data();
    for (size_t i = 0; i < sizeof cmosDefaults; i++) cmos[14 + i] = cmosDefaults[i];
}

void Bbc::powerOn() {
    if (synth) synth->powerOn();
    // DRAM comes up in a pattern, not cleared.
    for (size_t i = 0; i < ram.size(); i++) ram[i] = shadow[i] = (i & 128) ? 0xFF : 0;
    priv.fill(0);
    for (auto &r : roms) if (r.ram) r.data.fill(0);
    ic32 = 0;
    sys.reset();
    sn.reset();
    video.reset();
    aciaCtl = 0;
    serialCtl = 0;
    rdrf = dcd = overrun = false;
    tdre = true;
    breakKey();
}

void Bbc::breakKey() {
    if (synth) synth->quiet();
    user.reset();
    fd8271.reset();
    wd.reset();
    wdCtl = 0;
    romsel = 0;
    setAcccon(0);
    adcWait = 0;
    adcStatus = 0x40;
    cpu.reset();
}

void Bbc::state(StateIO &io) {
    Machine::state(io);
    video.state(io);
    sys.state(io);
    user.state(io);
    sn.state(io);
    fd8271.state(io);
    wd.state(io);
    io(wdTicks, fdTicks, ram, shadow, priv, ic32, romsel, acccon, wasAs, wasDs, rtcAddr, aciaCtl, rxData, txData, serialCtl,
       rdrf, tdre, dcd, overrun, toneTicks, txWait, adcStatus, adcValue, adcWait, wdCtl);
    romsel &= 0x8F;
    rtcAddr &= 63;
    setAcccon(acccon);
    if (!io.saving) updateKeyLine();
}

// ---- time -----------------------------------------------------------------

void Bbc::tick() {
    now++;
    bool even = !(now & 1);
    video.tick(even);
    sys.setCA1(video.vsync());
    sys.tick(even);
    user.tick(even);
    if (!(now & 7)) audio.push(sn.tick());
    if (synth) synthTick();
    if (model == Model::B) { fd8271.tick(); fdTicks++; cpu.setNmi(fd8271.nmi()); }
    else { wd.tick(); wdTicks++; cpu.setNmi(wd.nmi()); }
    if ((serialCtl & 0x80) || !tdre) aciaTick();
    if (now == holdUntil) updateKeyLine();
    if (adcWait && --adcWait == 0) {
        adcStatus = (adcStatus & 0x0F) | ((adcValue >> 10) & 0x30) | 0x40;
        sys.setCB1(false);
    }
    cpu.setIrq(sys.irq() || user.irq() || aciaIrq());
}

// ---- memory ---------------------------------------------------------------

uint8_t *Bbc::map(uint16_t a, bool writing) {
    static uint8_t nowhere;
    if (a < 0x8000) {
        if (a >= 0x3000 && acccon) {
            bool vdu = cpu.opPc >= 0xC000 && cpu.opPc < 0xE000;
            bool sh;
            if (master) sh = vdu ? acccon & 2 : acccon & 4;
            else sh = (acccon & 0x80) && (vdu || ((romsel & 0x80) && cpu.opPc >= 0xA000 && cpu.opPc < 0xB000));
            if (sh) return &shadow[a];
        }
        return &ram[a];
    }
    if (a < 0xC000) {
        if ((romsel & 0x80) && a < (master ? 0x9000 : 0xB000) && (master || bplus)) return &priv[a - 0x8000];
        Rom &r = roms[romsel & 15];
        if (writing && !r.ram) { nowhere = 0; return &nowhere; }
        return &r.data[a & 0x3FFF];
    }
    if (master && (acccon & 8) && a < 0xE000) return &priv[0x2000 + (a & 0x1FFF)];
    if (writing) return &nowhere;
    return &os[a & 0x3FFF];
}

uint8_t Bbc::read(uint16_t a) {
    if (a >= 0xFC00 && a < 0xFF00 && !(master && (acccon & 0x40))) {
        if (isSlow(a)) slowCycle(); else advance(1);
        return ioRead(a);
    }
    advance(1);
    return *map(a, false);
}

void Bbc::write(uint16_t a, uint8_t v) {
    if (a >= 0xFC00 && a < 0xFF00) {
        if (isSlow(a)) slowCycle(); else advance(1);
        ioWrite(a, v);
        return;
    }
    advance(1);
    *map(a, true) = v;
}

uint8_t Bbc::peek(uint16_t a) { return *map(a, false); }

void Bbc::setAcccon(uint8_t v) {
    acccon = v;
    bool sh = master ? v & 1 : bplus && (v & 0x80);
    video.ram = sh ? shadow.data() : ram.data();
}

// ---- memory-mapped I/O ----------------------------------------------------

uint8_t Bbc::ioRead(uint16_t a) {
    if (a < 0xFE00) return 0xFF;
    int r = a & 0xFF;
    if (r < 0x08) return (r & 1) ? video.crtcRead() : 0;
    if (r < 0x10) {
        if (!(r & 1)) return aciaStatus();
        rdrf = overrun = dcd = false;
        return rxData;
    }
    bool isAdc = master ? (r >= 0x18 && r < 0x20) : (r >= 0xC0 && r < 0xE0);
    if (isAdc) {
        switch (r & 3) {
        case 0: return adcStatus;
        case 1: sys.setCB1(true); adcStatus |= 0x80; return adcValue >> 8;
        case 2: return adcValue & 0xF0;
        }
        return 0;
    }
    if (master) {
        if (r >= 0x24 && r < 0x28) return wdCtl;
        if (r >= 0x28 && r < 0x2C) return wd.read(r);
        if (r >= 0x30 && r < 0x34) return romsel;
        if (r >= 0x34 && r < 0x38) return acccon;
    }
    if (r >= 0x40 && r < 0x60) return sys.read(r);
    if (r >= 0x60 && r < 0x80) return user.read(r);
    if (r >= 0x80 && r < 0xA0 && !master) {
        if (model == Model::B) return fd8271.read(r);
        return (r & 4) ? wd.read(r) : 0xFE;     // the control latch is write-only
    }
    return 0xFE;
}

void Bbc::ioWrite(uint16_t a, uint8_t v) {
    if (a < 0xFE00) {
        if (!(master && (acccon & 0x20))) busWrite(a, v);       // the Master can turn these pages to its cartridges
        return;
    }
    int r = a & 0xFF;
    if (r < 0x08) { if (r & 1) video.crtcWrite(v); else video.crtcSelect(v); return; }
    if (r < 0x10) {
        if (r & 1) { txData = v; tdre = false; txWait = 16667; return; }
        aciaCtl = v;
        if ((v & 3) == 3) { rdrf = overrun = dcd = false; tdre = true; txWait = 0; }
        return;
    }
    bool isAdc = master ? (r >= 0x18 && r < 0x20) : (r >= 0xC0 && r < 0xE0);
    if (isAdc) {
        if ((r & 3) == 0) {
            adcValue = uint16_t(adc[v & 3] * 65535.0f);
            adcStatus = (v & 0x0F) | 0x80;
            adcWait = (v & 8) ? 20000 : 8000;
            sys.setCB1(true);
        }
        return;
    }
    if (r < 0x20) {
        if (!(v & 0x80) || (v & 0x40)) toneTicks = 0;
        serialCtl = v;
        return;
    }
    if (r < 0x24 || (!master && r < 0x30)) { if (r & 1) video.ulaPalette(v); else video.ulaControl(v); return; }
    if (master && r < 0x28) {
        wdCtl = v;
        if (!(v & 4)) wd.reset();
        wd.select((v & 1) ? 0 : (v & 2) ? 1 : -1, (v >> 4) & 1, !(v & 0x20));
        return;
    }
    if (master && r < 0x30) { if (r < 0x2C) wd.write(r, v); return; }
    if (r < 0x40) {
        if ((master || bplus) && r >= 0x34 && r < 0x38) setAcccon(v);
        else if (r < 0x34 || !(master || bplus)) romsel = (master || bplus) ? v & 0x8F : v & 15;
        return;
    }
    if (r < 0x60) { sys.write(r, v); return; }
    if (r < 0x80) { user.write(r, v); return; }
    if (r < 0xA0 && !master) {
        if (model == Model::B) fd8271.write(r, v);
        else if (r & 4) wd.write(r, v);
        else {
            wdCtl = v;
            if (!(v & 0x20)) wd.reset();
            wd.select((v & 1) ? 0 : (v & 2) ? 1 : -1, (v >> 2) & 1, !(v & 8));
        }
    }
}

// ---- the "slow data bus": keyboard, sound, clock --------------------------

uint8_t Bbc::slowBus() {
    if (master && (sys.outB() & 0x40) && (ic32 & 6) == 6) return rtcRead();
    uint8_t v = sys.outA();
    if (!(ic32 & 8)) v = (v & 0x7F) | (pressed((v >> 4) & 7, v & 15) ? 0x80 : 0);
    return v;
}

uint8_t Bbc::portB() {
    uint8_t v = 0xFF;
    if (fireButton[0]) v &= ~0x10;
    if (fireButton[1]) v &= ~0x20;
    return v;
}

void Bbc::updateKeyLine() {
    unsigned cols = 0;
    for (int r = 1; r < 8; r++) cols |= matrix[r];
    if (holdUntil > now && holdKey >= 16) cols |= 1u << (holdKey & 15);
    // The scanner looks at every column in turn; with it stopped, only the one addressed.
    if (!(ic32 & 8)) cols &= 1u << (sys.outA() & 15);
    sys.setCA2(cols != 0);
}

void Bbc::busChanged() {
    if (!(ic32 & 1)) sn.write(sys.outA());
    if (!(ic32 & 8)) updateKeyLine();
    if (master) rtcSignals();
}

void Bbc::latchChanged() {
    uint8_t pb = sys.outB(), was = ic32, bit = 1 << (pb & 7);
    if (pb & 8) ic32 |= bit; else ic32 &= ~bit;
    if (ic32 != was) ic32Changed(was);
    if (master) rtcSignals();
}

void Bbc::ic32Changed(uint8_t was) {
    if ((was & 1) && !(ic32 & 1)) sn.write(sys.outA());
    if ((was ^ ic32) & 8) updateKeyLine();
    static const int size[4] = {0x4000, 0x2000, 0x5000, 0x2800};
    video.wrap = size[(ic32 >> 4) & 3];
}

void Bbc::rtcSignals() {
    uint8_t pb = sys.outB();
    bool as = pb & 0x80, ds = ic32 & 4;
    if (pb & 0x40) {
        if (wasAs && !as) rtcAddr = sys.outA() & 63;
        if (wasDs && !ds && !(ic32 & 2)) {
            uint8_t v = sys.outA();
            if (rtcAddr >= 10 && rtcAddr != 12 && rtcAddr != 13) cmos[rtcAddr] = v;
        }
    }
    wasAs = as;
    wasDs = ds;
}

uint8_t Bbc::rtcRead() {
    if (rtcAddr >= 14) return cmos[rtcAddr];
    if (rtcAddr >= 10) return rtcAddr == 10 ? 0x20 : rtcAddr == 11 ? cmos[11] | 2 : rtcAddr == 13 ? 0x80 : 0;
    time_t t = time(nullptr);
    struct tm lt;
    localtime_r(&t, &lt);
    int v = 0;
    switch (rtcAddr) {
    case 0: v = lt.tm_sec % 60; break;
    case 2: v = lt.tm_min; break;
    case 4: v = lt.tm_hour; break;
    case 6: v = lt.tm_wday + 1; break;
    case 7: v = lt.tm_mday; break;
    case 8: v = lt.tm_mon + 1; break;
    case 9: v = lt.tm_year % 100; break;
    }
    return (cmos[11] & 4) ? v : (v / 10) << 4 | v % 10;
}

// ---- serial and cassette --------------------------------------------------

uint8_t Bbc::aciaStatus() {
    bool cts = serialCtl & 0x40;        // nothing is plugged into the RS423 port
    uint8_t s = (rdrf ? 1 : 0) | (tdre && !cts ? 2 : 0) | (dcd ? 4 : 0) | (cts ? 8 : 0) | (overrun ? 0x20 : 0);
    return s | (aciaIrq() ? 0x80 : 0);
}

void Bbc::aciaTick() {
    bool onTape = (serialCtl & 0xC0) == 0x80;
    if (!tdre && --txWait <= 0) {
        tdre = true;
        if (onTape) tape.recordByte(txData);
    }
    if (!onTape) return;
    if (tape.isRecording()) { if (tdre) tape.recordTone(1); return; }
    uint8_t b;
    if (tape.tick(b)) {
        toneTicks = 0;
        if (rdrf) overrun = true; else rxData = b;
        rdrf = true;
    } else if (tape.tone()) {
        if (++toneTicks == 400000) dcd = true;      // the ULA reports tone after about 0.2 s
    } else toneTicks = 0;
}
