#include "bbcvideo.h"
#include <cstring>

void BbcVideo::reset() { ctrl = 0; refreshPalette(); }

void BbcVideo::crtcWrite(uint8_t v) {
    static const uint8_t mask[16] = {255, 255, 255, 255, 127, 31, 127, 127, 0xF3, 31, 127, 31, 63, 255, 63, 255};
    if (sel < 16) R[sel] = v & mask[sel];
}

uint8_t BbcVideo::crtcRead() const { return sel >= 12 && sel < 18 ? R[sel] : 0; }

void BbcVideo::refreshPalette() {
    for (int i = 0; i < 16; i++) {
        int c = (pal[i] & 7) ^ 7;
        if ((pal[i] & 8) && (ctrl & 1)) c ^= 7;
        rgb[i] = Screen::rgb(c);
    }
}
void BbcVideo::ulaControl(uint8_t v) { ctrl = v; refreshPalette(); }
void BbcVideo::ulaPalette(uint8_t v) { pal[v >> 4] = v & 15; refreshPalette(); }

// ---- CRTC -----------------------------------------------------------------

void BbcVideo::lineSync() {
    x = 0;
    if (++y >= Screen::H / 2) {          // lost vertical hold
        y = 0;
        scr.frameDone();
    }
}

void BbcVideo::startVsync(bool half) {
    vs = true;
    vsc = 0;
    vsSeen = true;
    if (y > 0) scr.blankFrom(y + 1);
    // A half-line-late sync is followed by one more line sync before the picture.
    y = half ? -1 : 0;
    scr.frameDone();
    ttx.frameStart();
}

void BbcVideo::newFrame() {
    inAdj = false;
    vc = 0;
    ra = 0;
    adj = 0;
    vdisp = true;
    maRow = (R[12] << 8) | R[13];
    fieldNo++;
    odd = (R[8] & 1) && !odd;
    vsSeen = false;
}

void BbcVideo::endOfLine() {
    if (vs) {
        int len = R[3] >> 4;
        if (++vsc >= (len ? len : 16)) vs = false;
    }
    if (inAdj) {
        ra = (ra + 1) & 31;
        if (++adj >= R[5] + (odd ? 1 : 0)) newFrame();
    } else if (lastRaster()) {
        ra = 0;
        if (vc == R[4]) {
            if (R[5] + (odd ? 1 : 0)) { inAdj = true; adj = 0; vc = (vc + 1) & 127; vsSeen = false; }
            else newFrame();
        } else {
            vc = (vc + 1) & 127;
            vsSeen = false;
        }
    } else ra = (ra + (isv() ? 2 : 1)) & 31;
    if (vc == R[6]) vdisp = false;
    if (vc == R[7] && !vs && !vsSeen && !odd) startVsync(false);
}

void BbcVideo::advance() {
    if (hc == R[0]) {
        hc = 0;
        endOfLine();
        hdisp = true;
        ma = maRow;
    } else {
        hc = (hc + 1) & 255;
        ma = (ma + 1) & 0x3FFF;
    }
    if (hc == R[1]) {
        hdisp = false;
        if (lastRaster()) maRow = ma;
    }
    if (hs) { if (++hsc >= (R[3] & 15)) hs = false; }
    else if (hc == R[2] && (R[3] & 15)) { hs = true; hsc = 0; lineSync(); }
    if (odd && hc == (R[0] >> 1) && vc == R[7] && !vs && !vsSeen) startVsync(true);
}

void BbcVideo::clock() {
    bool disp = hdisp && vdisp;
    int row = isv() ? (ra | (odd ? 1 : 0)) : ra;

    bool cur = false;
    if (disp && ma == ((R[14] << 8) | R[15]) && row >= (R[10] & 31) && row <= (R[11] & 31)) {
        switch (R[10] >> 5) {
        case 0: cur = true; break;
        case 1: break;
        case 2: cur = fieldNo & 8; break;
        case 3: cur = fieldNo & 16; break;
        }
    }
    dispPipe = (dispPipe << 1) | disp;
    curPipe = (curPipe << 1) | cur;
    int ds = (R[8] >> 4) & 3, cs = (R[8] >> 6) & 3;
    bool dispOut = ds != 3 && ((dispPipe >> ds) & 1);
    bool curOut = cs != 3 && ((curPipe >> cs) & 1);

    uint8_t byte = 0;
    if (disp) {
        uint16_t ad;
        if (ma & 0x2000) ad = 0x3C00 | ((ma & 0x800) << 3) | (ma & 0x3FF);
        else {
            ad = ((ma & 0xFFF) << 3) | (row & 7);
            if (ma & 0x1000) ad = (ad + 0x8000 - wrap) & 0x7FFF;
        }
        byte = ram[ad];
    }
    shift = byte;
    sub = 0;
    blank = !dispOut || (row & 8);
    showing = dispOut;              // spacing between text rows counts as picture

    if (curOut) curSeg = 0;
    else if (curSeg < 4) curSeg++;

    bool tele = ctrl & 2;
    if (tele) showing = ttDisp;
    if (tele || !(ctrl & 0x10)) {
        // Data reaches the screen two characters after the CRTC asked for it.
        bool d = ttDisp;
        ttDisp = dispOut;
        if (d && !ttLineLive) ttx.lineStart();
        else if (!d && ttLineLive) ttx.lineEnd();
        ttLineLive = d;
        ttx.character(tt2, d, row & 1, tpx);
        tpos = 0;
        tt2 = tt1;
        tt1 = byte;
    }
    int seg = tele ? curSeg + 1 : curSeg;
    cursor = seg == 0 ? ctrl & 0x80 : seg == 1 ? ctrl & 0x40 : seg < 4 ? ctrl & 0x20 : 0;
    advance();
}

// ---- pixels ---------------------------------------------------------------

void BbcVideo::tick(bool even) {
    if ((ctrl & 0x10) || even) clock();
    if (x >= Screen::W) return;

    uint32_t out[8];
    if (ctrl & 2) {
        memcpy(out, tpx + tpos, sizeof out);
        tpos ^= 8;
    } else if (blank) {
        for (auto &p : out) p = 0xFF000000u;
        tpos ^= 8;
    } else {
        int w = 8 >> ((ctrl >> 2) & 3);
        for (int i = 0; i < 8;) {
            uint8_t s = shift;
            uint32_t c = rgb[((s >> 4) & 8) | ((s >> 3) & 4) | ((s >> 2) & 2) | ((s >> 1) & 1)];
            while (i < 8) {
                out[i++] = c;
                if (++sub == w) { sub = 0; shift = (shift << 1) | 1; break; }
            }
        }
        tpos ^= 8;
    }
    if (cursor) for (auto &p : out) p ^= 0xFFFFFF;

    if (y >= 0) {
        if (showing) scr.displayed(x, y);
        if (isv()) memcpy(scr.line(y * 2 + (odd ? 1 : 0)) + x, out, sizeof out);
        else {
            memcpy(scr.line(y * 2) + x, out, sizeof out);
            memcpy(scr.line(y * 2 + 1) + x, out, sizeof out);
        }
    }
    x += 8;
}
