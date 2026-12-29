// Runs Klaus Dormann's 6502/65C02 test images on the bare CPU core.
#include "../core/cpu6502.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
struct Flat : Bus {
    uint8_t m[65536] = {}; long cyc = 0;
    uint8_t read(uint16_t a) override { cyc++; return m[a]; }
    void write(uint16_t a, uint8_t v) override { cyc++; m[a] = v; }
};
int main(int argc, char **argv) {
    if (argc < 4) { puts("usage: cputest image.bin nmos|cmos success-address-hex"); return 2; }
    Flat b; FILE *f = fopen(argv[1], "rb");
    if (!f || fread(b.m, 1, 65536, f) == 0) return 2;
    fclose(f);
    CPU c(b); c.cmos = !strcmp(argv[2], "cmos"); c.pc = 0x400;
    unsigned ok = strtoul(argv[3], nullptr, 16);
    for (;;) {
        uint16_t was = c.pc;
        uint8_t op = b.m[was];
        // The 65SC12 lacks the Rockwell bit instructions the image also tests, so do those here.
        if (c.cmos && argc > 4 && ((op & 7) == 7)) {
            uint8_t z = b.m[was + 1], bit = 1 << (op >> 4 & 7);
            if ((op & 15) == 7) { if (op & 0x80) b.m[z] |= bit; else b.m[z] &= ~bit; c.pc += 2; }
            else { bool set = b.m[z] & bit; c.pc += 3; if (set == !!(op & 0x80)) c.pc += int8_t(b.m[was + 2]); }
            continue;
        }
        c.step();
        if (c.pc == was || c.jammed) {
            printf("stopped at %04X after %ld cycles: %s\n", was, b.cyc, was == ok ? "PASS" : "FAIL");
            return was != ok;
        }
    }
}
