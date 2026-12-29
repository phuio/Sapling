// SN76489 sound chip (BBC family), a resampler, and the Electron's single voice.
#pragma once
#include "stateio.h"
#include <cmath>
#include <cstdint>
#include <vector>

// Averages a fast input stream down to the output rate.
class Resampler {
public:
    std::vector<float> out;
    void setRates(double in, double outRate) { step = outRate / in; }
    void push(float v) {
        // Remove the DC offset, as the machine's coupling capacitor does.
        dc += (v - dc) * 0.0001f;
        sum += v - dc;
        n++;
        phase += step;
        if (phase >= 1) {
            phase -= 1;
            out.push_back(sum / n);
            sum = 0;
            n = 0;
        }
    }
private:
    double step = 48000.0 / 250000.0, phase = 0;
    float sum = 0, dc = 0;
    int n = 0;
};

class SN76489 {
public:
    SN76489() {
        for (int i = 0; i < 15; i++) level[i] = 0.25f * std::pow(10.0f, -0.1f * i);
        level[15] = 0;
        reset();
    }
    void reset() {
        for (int i = 0; i < 4; i++) { vol[i] = 15; period[i] = 0x3FF; count[i] = 0; out[i] = false; }
        noise = 0;
        lfsr = 0x4000;
        latch = 0;
    }
    void state(StateIO &io) {
        io(period, count, vol, noise, lfsr, latch, out);
        for (int &v : vol) v &= 15;
        latch &= 7;
    }
    void write(uint8_t v) {
        if (v & 0x80) latch = (v >> 4) & 7;
        int ch = latch >> 1;
        if (latch & 1) vol[ch] = v & 15;
        else if (ch == 3) { noise = v & 7; lfsr = 0x4000; }
        else if (v & 0x80) period[ch] = (period[ch] & 0x3F0) | (v & 15);
        else period[ch] = (period[ch] & 15) | ((v & 0x3F) << 4);
    }
    float tick() {      // 250 kHz
        float s = 0;
        for (int i = 0; i < 3; i++) {
            if (--count[i] <= 0) { count[i] = period[i] ? period[i] : 1024; out[i] = !out[i]; }
            // Period 1 is a DC level, which games use to play samples through the volume.
            if (out[i] || period[i] == 1) s += level[vol[i]];
        }
        if (--count[3] <= 0) {
            int n = noise & 3;
            count[3] = n == 3 ? (period[2] ? period[2] : 1024) : 16 << n;
            out[3] = !out[3];
            if (out[3]) {
                int fb = (noise & 4) ? ((lfsr ^ (lfsr >> 1)) & 1) : (lfsr & 1);
                lfsr = (lfsr >> 1) | (fb << 14);
            }
        }
        if (lfsr & 1) s += level[vol[3]];
        return s;
    }
private:
    float level[16];
    int period[4], count[4], vol[4], noise, lfsr, latch;
    bool out[4];
};
