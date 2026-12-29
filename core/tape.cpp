#include "tape.h"
#include <cstdio>
#include <cstring>
#include <zlib.h>

static constexpr int64_t BYTE_TICKS = 16667;    // ten bits at 1200 baud

bool Tape::load(const std::string &p, std::string &err) {
    gzFile f = gzopen(p.c_str(), "rb");         // also reads uncompressed files
    if (!f) { err = "The file could not be opened."; return false; }
    std::vector<uint8_t> d;
    uint8_t buf[65536];
    int n;
    while ((n = gzread(f, buf, sizeof buf)) > 0 && d.size() < (32u << 20)) d.insert(d.end(), buf, buf + n);
    gzclose(f);
    if (d.size() < 12 || memcmp(d.data(), "UEF File!", 10)) {
        err = "This isn't a UEF tape image.";
        return false;
    }
    std::vector<Event> ev;
    double baud = 1200;
    auto cycles = [&](double c) { return int64_t(c * 2e6 / (2 * baud)); };
    auto add = [&](Kind k, int64_t t, uint8_t b = 0) {
        if (t <= 0) return;
        if (k != Byte && !ev.empty() && ev.back().kind == k) ev.back().ticks += t;
        else ev.push_back({k, b, t});
    };
    size_t at = 12;
    while (at + 6 <= d.size()) {
        unsigned id = d[at] | d[at + 1] << 8;
        size_t len = d[at + 2] | d[at + 3] << 8 | d[at + 4] << 16 | size_t(d[at + 5]) << 24;
        at += 6;
        if (len > d.size() - at) len = d.size() - at;
        const uint8_t *c = &d[at];
        auto w16 = [&](size_t i) { return len >= i + 2 ? c[i] | c[i + 1] << 8 : 0; };
        auto f32 = [&](size_t i) { float v = 0; if (len >= i + 4) memcpy(&v, c + i, 4); return v; };
        switch (id) {
        case 0x0100:
            for (size_t i = 0; i < len; i++) add(Byte, BYTE_TICKS, c[i]);
            break;
        case 0x0102: {                                          // explicit bits: 10 per byte
            size_t bits = len ? len * 8 - c[0] : 0;
            auto bit = [&](size_t b) { return b / 8 + 1 < len && ((c[b / 8 + 1] >> (b & 7)) & 1); };
            for (size_t b = 0; b + 10 <= bits;) {
                if (bit(b)) { b++; continue; }
                uint8_t v = 0;
                for (int k = 0; k < 8; k++) v |= bit(b + 1 + k) << k;
                add(Byte, BYTE_TICKS, v);
                b += 10;
            }
            break;
        }
        case 0x0104: {                                          // stated format, e.g. 7 bits, even parity
            if (len < 3) break;
            int nb = c[0], stops = int8_t(c[2]);
            int bits = 1 + nb + (c[1] != 'N') + (stops < 0 ? -stops : stops);
            for (size_t i = 3; i < len; i++) {
                uint8_t v = c[i];
                if (nb == 7) {
                    v &= 0x7F;
                    bool par = __builtin_parity(v);
                    if (c[1] == 'E' ? par : c[1] == 'O' ? !par : true) v |= 0x80;
                }
                add(Byte, BYTE_TICKS * bits / 10, v);
            }
            break;
        }
        case 0x0110: add(Tone, cycles(w16(0))); break;
        case 0x0111:                                            // tone with a dummy byte in it
            add(Tone, cycles(w16(0)));
            add(Byte, BYTE_TICKS, 0xAA);
            add(Tone, cycles(w16(2)));
            break;
        case 0x0112: add(Silence, cycles(w16(0))); break;
        case 0x0113: if (f32(0) > 100) baud = f32(0); break;
        case 0x0116: { float s = f32(0); if (s > 0 && s < 600) add(Silence, int64_t(s * 2e6)); break; }
        }
        at += len;
    }
    if (ev.empty()) { err = "This UEF file has no tape data in it. It may be a snapshot from another emulator."; return false; }
    events.swap(ev);
    path = p;
    recording = false;
    rewind();
    return true;
}

bool Tape::tick(uint8_t &byte) {
    if (idx >= events.size()) return false;
    if (!started) { started = true; left = events[idx].ticks; }
    if (--left > 0) return false;
    bool got = events[idx].kind == Byte;
    byte = events[idx].byte;
    if (++idx < events.size()) left = events[idx].ticks;
    return got;
}

double Tape::seconds() const {
    int64_t t = 0;
    for (auto &e : events) t += e.ticks;
    return t / 2e6;
}
double Tape::position() const {
    int64_t t = 0;
    for (size_t i = 0; i < idx && i < events.size(); i++) t += events[i].ticks;
    return t / 2e6;
}

void Tape::recordByte(uint8_t b) {
    if (!recording) return;
    if (pendingTone > 20000) events.push_back({Tone, 0, pendingTone});
    pendingTone = 0;
    events.push_back({Byte, b, BYTE_TICKS});
    unsaved = true;
}

bool Tape::finishRecording() {
    if (!recording) return true;
    recording = false;
    rewind();
    if (!unsaved) return true;
    if (pendingTone > 0) events.push_back({Tone, 0, pendingTone});
    std::vector<uint8_t> o;
    const char head[] = "UEF File!";
    o.insert(o.end(), head, head + 10);
    o.push_back(10);
    o.push_back(0);
    auto chunk = [&](unsigned id, const std::vector<uint8_t> &b) {
        uint32_t n = b.size();
        const uint8_t h[6] = {uint8_t(id), uint8_t(id >> 8), uint8_t(n), uint8_t(n >> 8), uint8_t(n >> 16), uint8_t(n >> 24)};
        o.insert(o.end(), h, h + 6);
        o.insert(o.end(), b.begin(), b.end());
    };
    std::vector<uint8_t> run;
    for (auto &e : events) {
        if (e.kind == Byte) { run.push_back(e.byte); continue; }
        if (!run.empty()) { chunk(0x0100, run); run.clear(); }
        int64_t cyc = e.ticks * 2400 / 2000000;
        while (cyc > 0) {
            int k = cyc > 65535 ? 65535 : int(cyc);
            chunk(e.kind == Tone ? 0x0110 : 0x0112, {uint8_t(k), uint8_t(k >> 8)});
            cyc -= k;
        }
    }
    if (!run.empty()) chunk(0x0100, run);
    gzFile f = gzopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = gzwrite(f, o.data(), unsigned(o.size())) == int(o.size());
    return gzclose(f) == Z_OK && ok;
}
