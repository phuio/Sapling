// SAA5050 teletext character generator (Mode 7).
#pragma once
#include "stateio.h"
#include <cstdint>

class SAA5050 {
public:
    SAA5050();
    // One 1 MHz character: renders 16 pixels (12 dots stretched to the bitmap modes' width).
    void character(uint8_t code, bool display, bool oddLine, uint32_t *px16);
    void lineStart();
    void lineEnd();         // after a line that displayed something
    void frameStart();
    void state(StateIO &io) {
        io(line, field, lineUsed, anyDouble, bottomRow, fg, bg, graphics, separated, flash, conceal, hold, dbl, heldCode, heldSep);
        bound(line, 0, 9);
        fg &= 7;
        bg &= 7;
        bound(heldCode, 32, 127);
    }

private:
    uint16_t glyph[96][20];         // rounded, 12 half-dots wide, 20 half-lines
    uint16_t mosaic[2][64][20];     // contiguous, separated

    void startRow();
    int line = 0, field = 0;
    bool lineUsed = false;
    bool anyDouble = false, bottomRow = false;

    int fg = 7, bg = 0;
    bool graphics = false, separated = false, flash = false, conceal = false, hold = false, dbl = false;
    uint8_t heldCode = 32;
    bool heldSep = false;
};
