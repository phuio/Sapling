// 6845 CRTC and the BBC's Video ULA, advanced at 2 MHz.
#pragma once
#include "saa5050.h"
#include "screen.h"

class BbcVideo {
public:
    explicit BbcVideo(Screen &s) : scr(s) {}
    void reset();
    void tick(bool even);               // one 2 MHz period: 8 pixels
    void crtcSelect(uint8_t v) { sel = v & 31; }
    void crtcWrite(uint8_t v);
    uint8_t crtcRead() const;
    void ulaControl(uint8_t v);
    void ulaPalette(uint8_t v);
    void state(StateIO &io) {
        ttx.state(io);
        io(wrap, R, sel, ctrl, pal, hc, vc, ra, adj, hsc, vsc, ma, maRow, hdisp, vdisp, inAdj, hs, vs, vsSeen, odd, fieldNo,
           dispPipe, curPipe, ttDisp, curSeg, shift, tt1, tt2, sub, blank, showing, cursor, ttLineLive, tpx, tpos, x, y);
        sel &= 31;
        ra &= 31;
        tpos &= 8;
        x = (x < 0 || x > Screen::W ? Screen::W : x) & ~7;
        bound(y, -1, Screen::H / 2 - 1);
        bound(wrap, 0, 0x8000);
        for (auto &p : pal) p &= 15;
        ulaControl(ctrl);
    }
    bool vsync() const { return vs; }

    const uint8_t *ram = nullptr;       // the 32K being displayed
    int wrap = 0;                       // screen size subtracted when the address passes &8000

private:
    void clock();
    void advance();
    void endOfLine();
    void newFrame();
    void startVsync(bool half);
    void lineSync();
    void refreshPalette();
    bool isv() const { return (R[8] & 3) == 3; }
    bool lastRaster() const { return isv() ? (ra | 1) == (R[9] | 1) : ra == R[9]; }

    Screen &scr;
    SAA5050 ttx;
    uint8_t R[18] = {}, sel = 0, ctrl = 0, pal[16] = {};
    uint32_t rgb[16] = {};

    int hc = 0, vc = 0, ra = 0, adj = 0, hsc = 0, vsc = 0;
    uint16_t ma = 0, maRow = 0;
    bool hdisp = true, vdisp = true, inAdj = false, hs = false, vs = false, vsSeen = false;
    bool odd = false;
    unsigned fieldNo = 0;

    unsigned dispPipe = 0, curPipe = 0, ttDisp = 0;
    int curSeg = 4;
    uint8_t shift = 0, tt1 = 0, tt2 = 0;
    int sub = 0;
    bool blank = true, showing = false, cursor = false, ttLineLive = false;
    uint32_t tpx[16] = {};
    int tpos = 0;

    int x = 0, y = 0;
};
