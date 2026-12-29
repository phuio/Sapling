// Acorn Music 500 / Hybrid Music 5000 synthesiser, a box on the 1 MHz bus. The two have the same
// circuit apart from their bus interface; only their software differs.
//
// Sixteen channels each step through a 128-sample waveform 46,875 times a second. Everything is
// controlled by writing to 2K of memory: fourteen waveforms, then the channels' registers.
#pragma once
#include "stateio.h"
#include <cmath>

// How loud to mix it against the machine's own sound: one full-strength channel is 1.0 out of the
// synthesiser, and dense pieces reach several times that.
constexpr float MusicGain = 0.2f;

class MusicSynth {
public:
    MusicSynth() {
        // The converter's logarithmic scale: 8 chords of 16 steps, each chord twice the last.
        for (int n = 0; n < 128; n++) dac[n] = float(std::ldexp((n & 15) + 16.5, n >> 4) - 16.5) / 4015.5f;
    }
    void powerOn() { memset(ram, 0, sizeof ram); page = 0; quiet(); }
    // BREAK clears the first set of registers, which silences it. The waveforms stay.
    void quiet() {
        memset(&ram[Regs], 0, 128);
        memset(phase, 0, sizeof phase);
        memset(level, 0, sizeof level);
        memset(alternate, 0, sizeof alternate);
    }

    void select(uint8_t v) { page = v; }                    // &FCFF
    void write(int a, uint8_t v) {                          // &FD00-&FDFF
        if ((page >> 4) == 3) ram[(page & 0x0E) << 7 | (a & 255)] = v;
    }

    void tick() {                                           // 2 MHz; it runs at 6 MHz, 128 cycles a sample
        if ((clock += 3) < 128) return;
        clock -= 128;
        for (auto &side : recent) { side[0] = side[1]; side[1] = side[2]; side[2] = side[3]; }
        sample(recent[0][3], recent[1][3]);
    }
    // The output now, smoothed between samples. side: 0 left, 1 right.
    float output(int side) const {
        const float *r = recent[side], t = float(clock) / 128;
        float a = r[2] - r[0], b = r[3] - r[1], d = r[1] - r[2];
        return r[1] + t * (0.5f * a + t * (-2 * d * 1.5f - a - 0.5f * b + t * (2 * d + 0.5f * (a + b))));
    }

    void state(StateIO &io) {
        io(ram, phase, level, alternate, page, clock, recent);
        bound(clock, 0, 127);
        for (auto &side : recent) for (float &v : side) if (!(v > -16 && v < 16)) v = 0;
    }

private:
    static constexpr int Regs = 14 * 128;

    void sample(float &left, float &right) {
        left = right = 0;
        // Two banks of eight. In each, a channel can modulate the one after it, and the last the
        // first, by switching it to its alternative registers.
        for (int bank = 0; bank < 16; bank += 8)
            for (int n = 0; n < 8; n++) {
                const int c = bank + n;
                const uint8_t *r = &ram[Regs + (alternate[c] ? 128 : 0) + c];
                uint32_t step = r[0x00] | r[0x10] << 8 | r[0x20] << 16;
                bool wrapped = false;
                if (step & 1) phase[c] = step;              // "phase set": holds the oscillator
                else {
                    phase[c] += step;
                    wrapped = phase[c] >> 24;
                    phase[c] &= 0xFFFFFF;
                }
                // A new amplitude waits for the waveform to come round, which avoids clicks.
                if (wrapped) level[c] = r[0x60];

                const uint8_t w = ram[(r[0x50] >> 4) << 7 | phase[c] >> 17], control = r[0x70];
                const bool negative = w & 0x80;
                // Logarithms, so adding the amplitude multiplies. No carry means it's too quiet to hear.
                const uint8_t sum = w + level[c];
                if ((sum ^ w) & 0x80) {
                    float v = dac[sum & 127];
                    if (negative != !!(control & 0x10)) v = -v;
                    // The converter is switched from left to right part way through six time slots.
                    int pos = control & 15, slots = pos < 8 ? 0 : pos < 10 ? 6 : 16 - pos;
                    left += v * float(slots) / 6;
                    right += v * float(6 - slots) / 6;
                }
                alternate[bank + ((n + 1) & 7)] = (control & 0x20) && (negative || wrapped);
            }
    }

    float dac[128];
    uint8_t ram[2048] = {};
    uint32_t phase[16] = {};
    uint8_t level[16] = {};
    bool alternate[16] = {};
    uint8_t page = 0;
    int clock = 0;
    float recent[2][4] = {};
};
