#include "state.h"
#include <zlib.h>

static const char magic[8] = {'S', 'A', 'P', 'S', 'T', 'A', 'T', 'E'};
// 1: the first. 2: added the music synthesiser.
static constexpr uint32_t Version = 2;

static uint32_t crcOf(const uint8_t *p, size_t n) { return uint32_t(crc32(0, p, uInt(n))); }

// ROMs aren't stored, being copyright and the same every time, but they must match.
static void romPrints(Machine &m, StateIO &io) {
    uint32_t os = crcOf(m.os.data(), m.os.size()), had = os;
    io(had);
    bool same = had == os;
    for (auto &r : m.roms) {
        uint32_t now = !r.present ? 0 : r.ram ? 1 : crcOf(r.data.data(), r.data.size()), then = now;
        io(then);
        same = same && then == now;
    }
    if (!same) io.ok = false;
}

std::vector<uint8_t> packState(Machine &m) {
    StateIO io;
    io.version = Version;
    int32_t model = int32_t(m.model);
    io(model);
    for (auto &d : m.drives.d) {
        std::string path = d.disc ? d.disc->path : "";
        bool protect = d.disc && d.disc->protect;
        uint32_t crc = d.disc ? d.disc->crc() : 0;
        io(path, protect, crc);
    }
    std::string tape = m.tape.loaded() && !m.tape.isRecording() ? m.tape.path : "";
    io(tape);
    Synth synth = m.synthFitted();
    io(synth);
    romPrints(m, io);
    m.state(io);

    uLongf size = compressBound(uLong(io.data.size()));
    std::vector<uint8_t> out(24 + size);
    compress2(&out[24], &size, io.data.data(), uLong(io.data.size()), 9);
    out.resize(24 + size);
    memcpy(&out[0], magic, 8);
    const uint32_t head[4] = {Version, uint32_t(io.data.size()), crcOf(io.data.data(), io.data.size()), 0};
    memcpy(&out[8], head, 16);
    return out;
}

std::string unpackState(const std::vector<uint8_t> &f, SavedState &s) {
    if (f.size() < 25 || memcmp(f.data(), magic, 8)) return "It isn't a Sapling machine state.";
    uint32_t head[4];
    memcpy(head, &f[8], 16);
    if (head[0] < 1 || head[0] > Version) return "It was saved by a newer version of Sapling.";
    s.version = head[0];
    if (head[1] > (4u << 20)) return "The file is damaged.";
    std::vector<uint8_t> d(head[1]);
    uLongf size = head[1];
    if (uncompress(d.data(), &size, &f[24], uLong(f.size() - 24)) != Z_OK || size != head[1] || crcOf(d.data(), d.size()) != head[2])
        return "The file is damaged.";
    s.body = d;
    StateIO io(std::move(d));
    int32_t model = 0;
    io(model);
    for (auto &disc : s.disc) io(disc.path, disc.protect, disc.crc);
    io(s.tape);
    if (s.version >= 2) io(s.synth);
    if (!io.ok || model < 0 || model > int32_t(Model::ElectronPlus3)) return "The file is damaged.";
    s.model = Model(model);
    if (s.synth < Synth::None || s.synth > Synth::Music5000) return "The file is damaged.";
    return "";
}

std::string restoreState(Machine &m, const SavedState &s) {
    StateIO io(s.body);
    io.version = s.version;
    int32_t model;
    io(model);
    SavedState::Disc skip;
    std::string tape;
    for (int i = 0; i < 2; i++) io(skip.path, skip.protect, skip.crc);
    io(tape);
    if (s.version >= 2) { Synth synth = Synth::None; io(synth); }
    romPrints(m, io);
    if (!io.ok) return "It was saved with a different set of ROMs. Put back the ROMs this machine had then, including any you had added, and try again.";
    m.state(io);
    return io.finished() ? "" : "The file is damaged.";
}
