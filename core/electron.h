#pragma once
#include "machine.h"
class Electron : public Machine {
public:
    explicit Electron(Model m);
    void powerOn() override;
    void breakKey() override;
    uint8_t read(uint16_t a) override;
    void write(uint16_t a, uint8_t v) override;
    uint8_t peek(uint16_t a) override;
    void state(StateIO &io) override;
    bool tapeMotor() const override { return ctl & 0x40; }
    bool capsLed() const override { return ctl & 0x80; }

protected:
    uint64_t fdcNow() const override { return wdTicks; }

private:
    enum { PowerOn = 2, DisplayEnd = 4, Rtc = 8, RxFull = 16, TxEmpty = 32, HighTone = 64 };
    void tick();
    void advance(int n) { while (n--) tick(); }
    void ramCycle();
    uint8_t ulaRead(int r);
    void ulaWrite(int r, uint8_t v);
    uint8_t keyboard(uint16_t a) const;
    void setMode();
    void startLine();
    void drawByte(uint8_t b);
    void refreshPalette();
    bool screenBusy() const { return fast && inPicture && hpos < 80; }

    WD1770 wd;
    uint64_t wdTicks = 0;
    std::array<uint8_t, 32768> ram{};
    uint8_t ier = 0, isr = PowerOn, ctl = 0, page = 0, counter = 0, pal[8] = {}, shiftReg = 0;
    uint32_t rgb[16] = {};
    uint16_t start = 0;

    int mode = 6;
    bool fast = false;                  // modes 0-3: the ULA takes the RAM for the whole active line
    int bpp = 1;
    uint16_t base = 0x6000;
    int height = 256, rowLines = 8;

    int hpos = 0, line = 0;             // 128 ticks a line; line 0 is the first displayed
    bool inPicture = true, longField = false;
    uint16_t rowAddr = 0, addr = 0;
    int raster = 0;
    uint8_t latch = 0;

    int sndCount = 0;
    bool sndOut = false;
    int64_t toneTicks = 0, txWait = 0;
};
