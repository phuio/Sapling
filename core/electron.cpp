// Acorn Electron: everything outside the CPU, ROM and RAM is one chip, the ULA.
#include "electron.h"

static constexpr int LEFT = 248 / 8;        // where the picture starts, matching the BBC's framing
static constexpr int TOP = 32;

Electron::Electron(Model m) : Machine(m), wd(drives) {}

void Electron::powerOn() {
    if (synth) synth->powerOn();
    for (size_t i = 0; i < ram.size(); i++) ram[i] = (i & 128) ? 0xFF : 0;
    for (auto &r : roms) if (r.ram) r.data.fill(0);
    isr = PowerOn;
    hpos = line = 0;
    breakKey();
}

void Electron::breakKey() {
    if (synth) synth->quiet();
    ier = 0;
    isr &= PowerOn;
    ctl = 0;
    page = 0;
    wd.reset();
    setMode();
    refreshPalette();
    cpu.reset();
}

void Electron::state(StateIO &io) {
    Machine::state(io);
    wd.state(io);
    io(wdTicks, ram, ier, isr, ctl, page, counter, pal, shiftReg, start, hpos, line, inPicture, longField, rowAddr, addr,
       raster, latch, sndCount, sndOut, toneTicks, txWait);
    page &= 15;
    bound(hpos, 0, 127);
    bound(line, 0, 312);
    if (io.saving) return;
    setMode();
    refreshPalette();
}

void Electron::setMode() {
    static const struct { int bpp; uint16_t base; bool fast; int height, row; } modes[8] = {
        {1, 0x3000, true, 256, 8},  {2, 0x3000, true, 256, 8},  {4, 0x3000, true, 256, 8},
        {1, 0x4000, true, 250, 10}, {1, 0x5800, false, 256, 8}, {2, 0x5800, false, 256, 8},
        {1, 0x6000, false, 250, 10}, {1, 0x5800, false, 256, 8}};
    mode = (ctl >> 3) & 7;
    bpp = modes[mode].bpp;
    base = modes[mode].base;
    fast = modes[mode].fast;
    height = modes[mode].height;
    rowLines = modes[mode].row;
}

// ---- picture --------------------------------------------------------------

void Electron::refreshPalette() {
    // Each register pair holds four colours; a set bit turns that component off.
    static const uint8_t group[4][4] = {{0, 2, 8, 10}, {4, 6, 12, 14}, {5, 7, 13, 15}, {1, 3, 9, 11}};
    for (int g = 0; g < 4; g++) {
        uint8_t a = ~pal[g * 2], b = ~pal[g * 2 + 1];
        for (int i = 0; i < 4; i++) {
            int blue = (a >> (4 + i)) & 1;
            int green = i < 2 ? (b >> (4 + i)) & 1 : (a >> i) & 1;
            int red = (b >> i) & 1;
            rgb[group[g][i]] = Screen::rgb(red | green << 1 | blue << 2);
        }
    }
}

void Electron::startLine() {
    if (line == 0) {
        rowAddr = start;
        if (rowAddr == 0) rowAddr = base;
        raster = 0;
    } else if (line < height && ++raster == rowLines) {
        raster = 0;
        rowAddr += fast ? 640 : 320;
        if (rowAddr & 0x8000) rowAddr -= 0x8000 - base;
    }
    inPicture = line < height && raster < 8;
    addr = rowAddr + raster;
}

void Electron::tick() {
    now++;
    // Pixels for this half microsecond.
    int col = hpos + LEFT, y = line + TOP;
    if (col >= 128) { col -= 128; y++; }
    if (y >= 312) y -= 312;
    uint32_t *out = screen.line(y * 2) + col * 8;
    if (inPicture && hpos < 80) {
        if (fast || !(hpos & 1)) {
            uint16_t a = addr;
            if (a & 0x8000) a -= 0x8000 - base;
            latch = ram[a & 0x7FFF];
            addr += 8;
        }
        int w = fast ? bpp : bpp * 2;
        for (int i = 0; i < 8; i += w) {
            uint8_t s = latch;
            int idx = bpp == 1 ? (s >> 4) & 8
                    : bpp == 2 ? ((s >> 4) & 8) | ((s >> 2) & 2)
                    : ((s >> 4) & 8) | ((s >> 3) & 4) | ((s >> 2) & 2) | ((s >> 1) & 1);
            uint32_t c = rgb[idx];
            for (int k = 0; k < w && i + k < 8; k++) out[i + k] = c;
            latch = s << 1;
        }
    } else for (int i = 0; i < 8; i++) out[i] = 0xFF000000u;
    for (int i = 0; i < 8; i++) out[i + Screen::W] = out[i];

    if (++hpos == 128) {
        hpos = 0;
        if (++line == (longField ? 313 : 312)) { line = 0; longField = !longField; }
        if (line == 100) isr |= Rtc;
        if (line == height) isr |= DisplayEnd;
        if (line == 312 - TOP) {
            screen.displayed(LEFT * 8, TOP);
            screen.displayed(LEFT * 8 + 632, TOP + height - 1);
            screen.frameDone();
        }
        startLine();
    }

    if (!(now & 7)) {
        bool on = ((ctl >> 1) & 3) == 1;
        if (on && (sndCount += 8) >= 32 * (counter + 1)) { sndCount = 0; sndOut = !sndOut; }
        audio.push(on && sndOut ? 0.3f : 0);
    }
    if (synth) synthTick();

    int comms = (ctl >> 1) & 3;
    if (ctl & 0x40) {
        uint8_t b;
        if (tape.isRecording()) { if (comms == 2 && txWait == 0) tape.recordTone(1); }
        else if (tape.tick(b)) {
            toneTicks = 0;
            if (comms == 0) { shiftReg = b; isr |= RxFull; }
        } else if (tape.tone()) {
            if (++toneTicks % 16000 == 0 && comms == 0) isr |= HighTone;
        } else toneTicks = 0;
    }
    if (txWait && --txWait == 0) isr |= TxEmpty;

    if (model == Model::ElectronPlus3) wd.tick();
    wdTicks++;
    cpu.setIrq(isr & ier & 0x7C);
}

// ---- memory ---------------------------------------------------------------

// RAM is on a 1 MHz, 4-bit bus shared with the display.
void Electron::ramCycle() {
    while (screenBusy()) tick();
    advance((now & 1) ? 3 : 2);
}

uint8_t Electron::keyboard(uint16_t a) const {
    using namespace Key;
    // One address line per column, active low; four keys each.
    static const int keys[14][4] = {
        {Right, Copy, None, Space}, {Left, Down, Return, Delete}, {Minus, Up, Colon, None}, {N0, P, Semicolon, Slash},
        {N9, O, L, Dot}, {N8, I, K, Comma}, {N7, U, J, M}, {N6, Y, H, N}, {N5, T, G, B}, {N4, R, F, V},
        {N3, E, D, C}, {N2, W, S, X}, {N1, Q, A, Z}, {Escape, CapsLock, Ctrl, Shift}};
    static const int fkeys[10] = {F0, F1, F2, F3, F4, F5, F6, F7, F8, F9};
    static const int digits[10] = {N0, N1, N2, N3, N4, N5, N6, N7, N8, N9};
    auto down = [this](int k) { return k >= 0 && pressed(k >> 4, k & 15); };
    // f0-f9 are CAPS LK (FUNC) plus a digit on the Electron.
    int fn = -1;
    for (int i = 0; i < 10; i++) if (down(fkeys[i])) fn = digits[i];
    uint8_t v = 0;
    for (int c = 0; c < 14; c++) {
        if (a & (1 << c)) continue;
        for (int b = 0; b < 4; b++) {
            int k = keys[c][b];
            if (down(k) || (fn >= 0 && (k == fn || k == CapsLock))) v |= 1 << b;
        }
    }
    return v;
}

uint8_t Electron::peek(uint16_t a) {
    if (a < 0x8000) return ram[a];
    if (a < 0xC000) return roms[(page & 14) == 10 && !roms[page].present ? page ^ 1 : page].data[a & 0x3FFF];
    return os[a & 0x3FFF];
}

uint8_t Electron::read(uint16_t a) {
    if (a < 0x8000) { ramCycle(); return ram[a]; }
    if (a < 0xC000 && (page & 14) == 8) { advance((now & 1) ? 3 : 2); return keyboard(a); }
    if (a >= 0xFC00 && a < 0xFF00) {
        if (a >= 0xFE00) { advance(1); return a < 0xFE10 ? ulaRead(a & 15) : 0xFE; }
        advance((now & 1) ? 3 : 2);
        if (model == Model::ElectronPlus3 && (a & 0xFFF8) == 0xFCC0 && (a & 4)) return wd.read(a);
        return 0xFF;
    }
    advance(1);
    return peek(a);
}

void Electron::write(uint16_t a, uint8_t v) {
    if (a < 0x8000) { ramCycle(); ram[a] = v; return; }
    if (a >= 0xFC00 && a < 0xFE00) {
        advance((now & 1) ? 3 : 2);
        if (model == Model::ElectronPlus3 && (a & 0xFFF8) == 0xFCC0) {
            if (a & 4) wd.write(a, v);
            else wd.select((v & 1) ? 0 : (v & 2) ? 1 : -1, (v >> 2) & 1, !(v & 8));
        } else busWrite(a, v);
        return;
    }
    advance(1);
    if (a >= 0xFE00 && a < 0xFF00) ulaWrite(a & 15, v);
    else if (a < 0xC000 && (page & 12) != 8 && roms[page].ram) roms[page].data[a & 0x3FFF] = v;
}

uint8_t Electron::ulaRead(int r) {
    if (r == 0) {
        uint8_t v = isr | 0x80 | ((isr & ier & 0x7C) ? 1 : 0);
        isr &= ~PowerOn;
        return v;
    }
    if (r == 4) { isr &= ~RxFull; return shiftReg; }
    return 0xFE;
}

void Electron::ulaWrite(int r, uint8_t v) {
    switch (r) {
    case 0: ier = v; break;
    case 2: start = (start & 0x7E00) | ((v & 0xE0) << 1); break;
    case 3: start = (start & 0x01C0) | ((v & 0x3F) << 9); break;
    case 4:
        shiftReg = v;
        isr &= ~TxEmpty;
        if (((ctl >> 1) & 3) == 2) {
            txWait = 16667;
            if (ctl & 0x40) tape.recordByte(v);
        }
        break;
    case 5:
        if (v & 0x10) isr &= ~DisplayEnd;
        if (v & 0x20) isr &= ~Rtc;
        if (v & 0x40) isr &= ~HighTone;
        // With the keyboard or BASIC paged in, only pages 8-15 can be selected directly.
        if ((page & 12) != 8 || (v & 8)) page = v & 15;
        break;
    case 6: counter = v; break;
    case 7: {
        uint8_t was = ctl;
        ctl = v;
        if ((was ^ v) & 0x38) setMode();
        if (((v >> 1) & 3) == 2 && ((was >> 1) & 3) != 2) isr |= TxEmpty;
        if ((was ^ v) & 0x40) toneTicks = 0;
        break;
    }
    default: if (r >= 8) { pal[r - 8] = v; refreshPalette(); }
    }
}
