// Disc images, drives, and the two floppy controllers Acorn used.
#pragma once
#include "stateio.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class DiscImage {
public:
    // Both return null and set err on failure.
    static std::shared_ptr<DiscImage> open(const std::string &path, std::string &err);
    // kind: "ssd", "dsd", "adf" (ADFS 640K). Creates a formatted file on disk.
    static std::shared_ptr<DiscImage> create(const std::string &path, const std::string &kind, std::string &err);

    std::string path;
    int sides = 1, tracks = 80, spt = 10;
    bool mfm = false;
    bool readOnly = false;      // the file can't be written
    bool protect = false;       // write-protect tab, set by the user

    bool writeProtected() const { return readOnly || protect; }
    bool has(int track, int side, int sector) const {
        return track >= 0 && track < tracks && side < sides && sector >= 0 && sector < spt;
    }
    void readSector(int track, int side, int sector, uint8_t *buf) const;
    void writeSector(int track, int side, int sector, const uint8_t *buf);
    bool flush();               // writes changes to the file; false on failure
    uint32_t crc() const;
    bool dirty() const { return changed; }

private:
    std::vector<uint8_t> data;
    bool changed = false;
    size_t offset(int track, int side, int sector) const {
        return ((size_t(track) * sides + side) * spt + sector) * 256;
    }
};

struct Drive {
    std::shared_ptr<DiscImage> disc;
    int track = 0;
};

struct Drives {
    Drive d[2];
    uint64_t activeUntil = 0;   // for the drive lights, in 2 MHz ticks
    int active = 0;             // which drive that is
    void state(StateIO &io) {
        for (auto &v : d) { io(v.track); bound(v.track, 0, 83); }
        io(activeUntil, active);
    }
};

class Fdc {
public:
    static constexpr int64_t REV = 400000;      // one revolution at 300 rpm, in 2 MHz ticks
    explicit Fdc(Drives &dr) : drives(dr) {}
    virtual ~Fdc() = default;
    virtual void reset() = 0;
    virtual bool nmi() const = 0;
    virtual void state(StateIO &io) { io(now, wait); }
    void tick() { now++; if (wait && --wait == 0) event(); }

protected:
    virtual void event() = 0;
    virtual int selected() const = 0;           // drive number, or -1
    void after(int64_t t) { wait = t < 1 ? 1 : t; drives.activeUntil = now + 200000; drives.active = selected(); }
    // Ticks until the given sector's data next passes the head.
    int64_t untilSector(int s, int spt) const {
        int64_t at = REV / spt * s + 3000;
        return (at - now % REV + REV) % REV + 1;
    }
    Drives &drives;
    uint64_t now = 0;
    int64_t wait = 0;
};

class I8271 : public Fdc {
public:
    using Fdc::Fdc;
    void reset() override;
    bool nmi() const override { return status & 0x08; }
    void state(StateIO &io) override {
        Fdc::state(io);
        io(status, result, data, cmd, params, output, mode, need, got, sector, left, pos, size, buf, phase, finishCode, cur);
        bound(need, 0, 5);
        bound(got, 0, 5);
        bound(size, 128, 512);
        bound(pos, 0, size - 1);
    }
    uint8_t read(int reg);
    void write(int reg, uint8_t v);

private:
    enum Phase { Idle, Seek, SectorStart, ReadByte, WriteByte, IdByte, FormatByte, Finish };
    void event() override;
    int selected() const override { int s = output >> 6; return s == 1 ? 0 : s == 2 ? 1 : -1; }
    void start();
    void finish(uint8_t code);
    Drive *drive();
    void special(uint8_t reg, uint8_t v);

    uint8_t status = 0, result = 0, data = 0, cmd = 0, params[5] = {}, output = 0, mode = 0;
    int need = 0, got = 0, sector = 0, left = 0, pos = 0, size = 256;
    uint8_t buf[512] = {};
    Phase phase = Idle;
    uint8_t finishCode = 0;
    int cur[2] = {0, 0};        // controller's idea of each drive's track
};

class WD1770 : public Fdc {
public:
    using Fdc::Fdc;
    void reset() override;
    bool nmi() const override { return intrq || drq; }
    void state(StateIO &io) override {
        Fdc::state(io);
        io(sel, side, dd, intrq, drq, track, sector, data, cmd, busy, rnf, lost, wp, motorUntil, dir, pos, len, buf, trk, phase);
        bound(sel, -1, 1);
        if (phase != TrackWrite) bound(len, 0, 256);
        bound(len, 0, 6250);
        bound(pos, 0, len);
    }
    uint8_t read(int reg);
    void write(int reg, uint8_t v);
    void select(int drv, int sd, bool doubleDensity) { sel = drv; side = sd; dd = doubleDensity; }

private:
    enum Phase { Idle, StepPhase, Settled, Start2, SectorStart, ReadByte, WriteByte, NotFound, IdBytes, TrackWrite, TrackRead };
    void event() override;
    int selected() const override { return sel; }
    void command(uint8_t v);
    void done();
    void stepOnce();
    void parseTrack();
    Drive *drive() { return sel >= 0 ? &drives.d[sel] : nullptr; }
    int byteTime() const { return dd ? 64 : 128; }

    int sel = -1, side = 0;
    bool dd = false, intrq = false, drq = false;
    uint8_t track = 0, sector = 0, data = 0, cmd = 0;
    bool busy = false, rnf = false, lost = false, wp = false;
    uint64_t motorUntil = 0;
    int dir = 1, pos = 0, len = 0;
    uint8_t buf[256] = {};
    std::vector<uint8_t> trk;
    Phase phase = Idle;
};
