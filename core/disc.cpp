#include "disc.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <zlib.h>

// ---- images ---------------------------------------------------------------

static std::string extension(const std::string &p) {
    size_t dot = p.find_last_of('.');
    if (dot == std::string::npos || p.find('/', dot) != std::string::npos) return "";
    std::string e = p.substr(dot + 1);
    for (auto &c : e) c = tolower(c);
    return e;
}

std::shared_ptr<DiscImage> DiscImage::open(const std::string &path, std::string &err) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) { err = "The file could not be opened."; return nullptr; }
    auto d = std::make_shared<DiscImage>();
    d->path = path;
    uint8_t tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) {
        d->data.insert(d->data.end(), tmp, tmp + n);
        if (d->data.size() > 1 << 20) break;
    }
    fclose(f);
    size_t size = d->data.size();
    std::string e = extension(path);
    auto hugo = [&](size_t at) {
        return size > at + 4 && (!memcmp(&d->data[at], "Hugo", 4) || !memcmp(&d->data[at], "Nick", 4));
    };
    if (e == "hfe" || e == "fsd" || e == "fdi" || e == "td0" || e == "scp") {
        err = "This is a low-level (" + e + ") image. Only sector images are supported: SSD, DSD, ADF, ADS, ADM and ADL.";
        return nullptr;
    }
    if (size > 163840 * 5) { err = "The file is too large to be a BBC or Electron disc."; return nullptr; }
    if (e == "adf" || e == "ads" || e == "adm" || e == "adl" || hugo(0x201)) {
        d->mfm = true;
        d->spt = 16;
        d->sides = size > 327680 ? 2 : 1;
        d->tracks = size > 0 && size <= 163840 ? 40 : 80;
        if (e == "adl") { d->sides = 2; d->tracks = 80; }
    } else d->sides = e == "dsd" ? 2 : 1;
    if (FILE *w = fopen(path.c_str(), "r+b")) fclose(w); else d->readOnly = true;
    return d;
}

std::shared_ptr<DiscImage> DiscImage::create(const std::string &path, const std::string &kind, std::string &err) {
    auto d = std::make_shared<DiscImage>();
    d->path = path;
    if (kind == "adf") {
        // An empty ADFS "L" disc: free space map in sectors 0-1, root directory in 2-6.
        d->mfm = true; d->spt = 16; d->sides = 2;
        d->data.assign(655360, 0);
        uint8_t *s = d->data.data();
        const int total = 2560;
        s[0x000] = 7;                                       // first free sector
        s[0x0FC] = total & 255; s[0x0FD] = total >> 8;
        s[0x100] = (total - 7) & 255; s[0x101] = (total - 7) >> 8;
        s[0x1FB] = 0x5A; s[0x1FC] = 0xA5;                   // disc identifier
        s[0x1FE] = 3;                                       // end of the free list
        auto sum = [](const uint8_t *p) {
            int c = 0, t = 255;
            for (int i = 254; i >= 0; i--) { t += p[i] + c; c = t >> 8; t &= 255; }
            return uint8_t(t);
        };
        s[0x0FF] = sum(s);
        s[0x1FF] = sum(s + 0x100);
        uint8_t *dir = s + 0x200;
        memcpy(dir + 1, "Hugo", 4);
        dir[0x4CC] = '$'; dir[0x4CD] = 13;
        dir[0x4D6] = 2;                                     // parent is itself
        dir[0x4D9] = '$'; dir[0x4DA] = 13;
        memcpy(dir + 0x4FB, "Hugo", 4);
    } else {
        d->sides = kind == "dsd" ? 2 : 1;
        d->data.assign(size_t(800) * 256 * d->sides, 0);
        for (int side = 0; side < d->sides; side++) {
            uint8_t cat[512] = {};
            memset(cat, ' ', 8);
            memset(cat + 256, ' ', 4);
            cat[256 + 6] = 800 >> 8;
            cat[256 + 7] = 800 & 255;
            memcpy(&d->data[d->offset(0, side, 0)], cat, 512);
        }
    }
    d->changed = true;
    if (!d->flush()) { err = "The new disc could not be saved there."; return nullptr; }
    return d;
}

void DiscImage::readSector(int track, int side, int sec, uint8_t *buf) const {
    memset(buf, 0, 256);
    size_t at = offset(track, side, sec);
    if (at < data.size()) memcpy(buf, &data[at], std::min<size_t>(256, data.size() - at));
}

void DiscImage::writeSector(int track, int side, int sec, const uint8_t *buf) {
    if (writeProtected()) return;
    size_t at = offset(track, side, sec);
    if (data.size() < at + 256) data.resize(at + 256);
    memcpy(&data[at], buf, 256);
    changed = true;
}

uint32_t DiscImage::crc() const { return uint32_t(crc32(0, data.data(), uInt(data.size()))); }

bool DiscImage::flush() {
    if (!changed || readOnly) return true;
    // Write beside the original and swap, so a failure can't leave half a disc.
    std::string tmp = path + ".saving";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) {
        f = fopen(path.c_str(), "wb");
        if (!f) return false;
        bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
        ok = fclose(f) == 0 && ok;
        if (ok) changed = false;
        return ok;
    }
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = fclose(f) == 0 && ok;
    ok = ok && rename(tmp.c_str(), path.c_str()) == 0;
    if (ok) changed = false; else remove(tmp.c_str());
    return ok;
}

// ---- 8271 -----------------------------------------------------------------

static constexpr int FM_BYTE = 128;     // 64 us in 2 MHz ticks

void I8271::reset() {
    status = 0;
    result = 0;
    phase = Idle;
    wait = 0;
    need = got = 0;
}

Drive *I8271::drive() {
    int s = output >> 6;
    return s == 1 ? &drives.d[0] : s == 2 ? &drives.d[1] : nullptr;
}

uint8_t I8271::read(int reg) {
    switch (reg & 7) {
    case 0: return status;
    case 1: status &= ~0x18; return result;
    case 4: case 5: case 6: case 7: status &= ~0x0C; return data;
    }
    return 0;
}

void I8271::special(uint8_t reg, uint8_t v) {
    switch (reg) {
    case 0x12: cur[0] = v; break;
    case 0x1A: cur[1] = v; break;
    case 0x17: mode = v; break;
    case 0x23: output = v; break;
    }
}

void I8271::write(int reg, uint8_t v) {
    switch (reg & 7) {
    case 0: {
        if (status & 0x80) return;
        cmd = v & 0x3F;
        // Selecting a drive keeps the side select and other outputs.
        if (cmd != 0x35 && cmd != 0x3A && cmd != 0x3D) output = (output & 0x3F) | (v & 0xC0);
        status = 0x80;
        got = 0;
        switch (cmd) {
        case 0x29: case 0x3D: need = 1; break;
        case 0x2C: need = 0; break;
        case 0x35: need = 4; break;
        case 0x0A: case 0x0E: case 0x12: case 0x16: case 0x1E: case 0x3A: need = 2; break;
        case 0x0B: case 0x0F: case 0x13: case 0x17: case 0x1B: case 0x1F: need = 3; break;
        case 0x23: case 0x00: case 0x04: need = 5; break;
        default: need = 0; finish(0x18); return;
        }
        if (!need) start();
        break;
    }
    case 1:
        if (got < need) { params[got++] = v; if (got == need) start(); }
        break;
    case 2: if (v & 1) reset(); break;
    case 4: case 5: case 6: case 7: data = v; status &= ~0x0C; break;
    }
}

void I8271::finish(uint8_t code) {
    result = code;
    status = 0x18;              // result ready, interrupt
    phase = Idle;
}

void I8271::start() {
    need = 0;
    Drive *d = drive();
    switch (cmd) {
    case 0x35: status = 0; return;                                          // specify
    case 0x3A: special(params[0], params[1]); status = 0; return;
    case 0x3D: {
        uint8_t r = params[0];
        result = r == 0x12 ? cur[0] : r == 0x1A ? cur[1] : r == 0x17 ? mode : r == 0x23 ? output : r == 0x06 ? sector : 0;
        status = 0x10;
        return;
    }
    case 0x2C: {
        result = 0x80;
        if (drives.d[0].disc && (output & 0x40)) result |= 0x04;
        if (drives.d[1].disc && (output & 0x80)) result |= 0x40;
        if (d) {
            if (d->track == 0) result |= 0x02;
            if (d->disc && d->disc->writeProtected()) result |= 0x08;
        }
        status = 0x10;
        return;
    }
    }
    if (!d || !d->disc) { finishCode = 0x10; phase = Finish; after(2000); return; }
    // Everything else starts by seeking to the track in its first parameter.
    int &c = cur[d == &drives.d[1]];
    int from = c, to = params[0];
    if (to == 0) { from = d->track; d->track = 0; }
    else d->track = std::max(0, std::min(83, d->track + to - c));
    c = to;
    phase = Seek;
    after(std::abs(to - from) * 6000 + 4000);
}

void I8271::event() {
    Drive *d = drive();
    DiscImage *disc = d ? d->disc.get() : nullptr;
    if (!disc && phase != Finish) { finish(0x10); return; }
    int side = (output >> 5) & 1;
    switch (phase) {
    case Idle: break;
    case Finish: finish(finishCode); break;
    case Seek:
        if (cmd == 0x29) { finish(0); break; }
        if (cmd == 0x23) {                                                  // format
            if (disc->writeProtected()) { finish(0x12); break; }
            left = params[2] & 31;
            pos = 0;
            phase = FormatByte;
            status |= 0x0C;
            after(FM_BYTE * 40);
            break;
        }
        if (cmd == 0x1B) {                                                  // read IDs
            left = params[2] ? params[2] : 1;
            sector = pos = 0;
            if (disc->mfm || !disc->has(d->track, side, 0)) { finishCode = 0x18; phase = Finish; after(REV * 2); break; }
            phase = IdByte;
            after(untilSector(0, 10));
            break;
        }
        sector = params[1];
        if (cmd == 0x0A || cmd == 0x0E || cmd == 0x12 || cmd == 0x16 || cmd == 0x1E) { left = 1; size = 128; }
        else { left = params[2] & 31; size = 128 << (params[2] >> 5); }
        if ((cmd & 0x3A) == 0x0A && disc->writeProtected()) { finish(0x12); break; }
        [[fallthrough]];
    case SectorStart:
        if (phase == Seek || phase == SectorStart) {
            if (disc->mfm || size != 256 || !disc->has(d->track, side, sector)) {
                finishCode = 0x18; phase = Finish; after(REV * 2); break;
            }
            pos = 0;
            if ((cmd & 0x3A) == 0x0A) {
                phase = WriteByte;
                status |= 0x0C;
            } else {
                disc->readSector(d->track, side, sector, buf);
                phase = ReadByte;
            }
            after(untilSector(sector, 10) + FM_BYTE);
        }
        break;
    case ReadByte:
        if (cmd != 0x1F && cmd != 0x1E) {                                   // not verify
            if (status & 4) { finish(0x0A); break; }                        // late DMA
            data = buf[pos];
            status |= 0x0C;
        }
        if (++pos == size) {
            sector++;
            if (--left == 0) { finishCode = 0; phase = Finish; after(FM_BYTE * 2); break; }
            phase = SectorStart;
        }
        after(FM_BYTE);
        break;
    case WriteByte:
        if (status & 4) { finish(0x0A); break; }
        buf[pos] = data;
        if (++pos == size) {
            disc->writeSector(d->track, side, sector, buf);
            sector++;
            if (--left == 0) { finishCode = 0; phase = Finish; after(FM_BYTE * 2); break; }
            phase = SectorStart;
        } else status |= 0x0C;
        after(FM_BYTE);
        break;
    case IdByte: {
        if (status & 4) { finish(0x0A); break; }
        const uint8_t id[4] = {uint8_t(d->track), 0, uint8_t(sector), 1};
        data = id[pos];
        status |= 0x0C;
        after(FM_BYTE);
        if (++pos == 4) {
            pos = 0;
            sector = (sector + 1) % 10;
            if (--left == 0) { finishCode = 0; phase = Finish; after(FM_BYTE * 2); }
            else after(untilSector(sector, 10));
        }
        break;
    }
    case FormatByte:
        if (status & 4) { finish(0x0A); break; }
        buf[pos] = data;
        if (++pos == 4) {
            pos = 0;
            uint8_t blank[256];
            memset(blank, 0xE5, sizeof blank);
            if (!disc->mfm && disc->has(d->track, side, buf[2])) disc->writeSector(d->track, side, buf[2], blank);
            if (--left == 0) { finishCode = 0; phase = Finish; after(FM_BYTE * 300); break; }
            status |= 0x0C;
            after(FM_BYTE * 300);
        } else {
            status |= 0x0C;
            after(FM_BYTE);
        }
        break;
    }
}

// ---- WD1770 ---------------------------------------------------------------

void WD1770::reset() {
    intrq = drq = busy = rnf = lost = wp = false;
    track = 0;
    sector = 1;
    phase = Idle;
    wait = 0;
    cmd = 0;
}

uint8_t WD1770::read(int reg) {
    switch (reg & 3) {
    case 0: {
        intrq = false;
        Drive *d = drive();
        uint8_t s = busy ? 1 : 0;
        bool motor = busy || now < motorUntil;
        if (motor) s |= 0x80;
        if (rnf) s |= 0x10;
        if (!(cmd & 0x80) || (cmd & 0xF0) == 0xD0) {        // type I (and after force interrupt)
            if (d && d->track == 0) s |= 0x04;
            if (d && d->disc && motor && now % REV < 4000) s |= 0x02;
            if (motor) s |= 0x20;
            if (d && d->disc && d->disc->writeProtected()) s |= 0x40;
        } else {
            if (drq) s |= 0x02;
            if (lost) s |= 0x04;
            if (wp) s |= 0x40;
        }
        return s;
    }
    case 1: return track;
    case 2: return sector;
    default: drq = false; return data;
    }
}

void WD1770::write(int reg, uint8_t v) {
    switch (reg & 3) {
    case 0: command(v); break;
    case 1: track = v; break;
    case 2: sector = v; break;
    case 3: data = v; drq = false; break;
    }
}

void WD1770::done() {
    busy = false;
    intrq = true;
    phase = Idle;
    motorUntil = now + REV * 10;
}

void WD1770::command(uint8_t v) {
    intrq = false;
    if ((v & 0xF0) == 0xD0) {
        bool was = busy;
        busy = false;
        wait = 0;
        phase = Idle;
        drq = false;
        motorUntil = now + REV * 10;
        if (!was) { cmd = v; rnf = lost = wp = false; }
        if (v & 0x08) intrq = true;
        return;
    }
    if (busy) return;
    bool spinning = now < motorUntil;
    cmd = v;
    busy = true;
    drq = rnf = lost = wp = false;
    int64_t spin = spinning || (v & 8) ? 100 : REV;
    if (!(v & 0x80)) {
        switch (v >> 5) {
        case 0: if (!(v & 0x10)) { track = 255; data = 0; } break;
        case 2: dir = 1; break;
        case 3: dir = -1; break;
        }
        phase = StepPhase;
        after(spin);
    } else {
        phase = Start2;
        after(spin + ((v & 4) ? 60000 : 0));
    }
}

void WD1770::stepOnce() {
    if (Drive *d = drive()) d->track = std::max(0, std::min(83, d->track + dir));
}

void WD1770::event() {
    static const int rate[4] = {12000, 24000, 40000, 60000};    // 6, 12, 20, 30 ms
    Drive *d = drive();
    DiscImage *disc = d ? d->disc.get() : nullptr;
    auto fail = [&] { phase = NotFound; after(REV * 5); };
    switch (phase) {
    case Idle: break;
    case StepPhase: {
        int kind = cmd >> 5;
        if (kind == 0) {                                        // restore / seek
            bool restore = !(cmd & 0x10);
            if (restore && (!d || d->track == 0)) { track = 0; phase = Settled; after(200); break; }
            if (!restore && track == data) { phase = Settled; after(200); break; }
            dir = restore || data < track ? -1 : 1;
            if (!restore) track += dir;
            stepOnce();
            after(rate[cmd & 3]);
        } else {
            stepOnce();
            if (cmd & 0x10) track += dir;
            phase = Settled;
            after(rate[cmd & 3]);
        }
        break;
    }
    case Settled:
        if (cmd & 4) {                                          // verify
            if (!disc || disc->mfm != dd || !disc->has(d->track, side, 0) || track != d->track) { fail(); break; }
        }
        done();
        break;
    case Start2:
        if (!disc) { fail(); break; }
        if ((cmd & 0xE0) == 0xA0 || (cmd & 0xF0) == 0xF0) {
            if (disc->writeProtected()) { wp = true; done(); break; }
        }
        if ((cmd & 0xF0) == 0xC0) {                             // read address
            if (disc->mfm != dd || !disc->has(d->track, side, 0)) { fail(); break; }
            int s = int((now % REV) * disc->spt / REV + 1) % disc->spt;
            const uint8_t id[6] = {uint8_t(d->track), uint8_t(side), uint8_t(s), 1, 0, 0};
            memcpy(buf, id, 6);
            pos = 0;
            len = 6;
            phase = ReadByte;
            after(untilSector(s, disc->spt));
            break;
        }
        if ((cmd & 0xF0) == 0xE0) { fail(); break; }            // read track: not needed by the filing systems
        if ((cmd & 0xF0) == 0xF0) {
            trk.clear();
            len = dd ? 6250 : 3125;
            phase = TrackWrite;
            drq = true;
            after(byteTime() * 4);
            break;
        }
        [[fallthrough]];
    case SectorStart:
        if (!disc || disc->mfm != dd || track != d->track || !disc->has(d->track, side, sector)) { fail(); break; }
        pos = 0;
        len = 256;
        if (cmd & 0x20) { phase = WriteByte; drq = true; }
        else { disc->readSector(d->track, side, sector, buf); phase = ReadByte; }
        after(untilSector(sector, disc->spt) + byteTime());
        break;
    case ReadByte:
        if (pos == len) {
            if ((cmd & 0xF0) == 0xC0) sector = buf[0];
            else if (cmd & 0x10) { sector++; phase = SectorStart; after(byteTime()); break; }
            done();
            break;
        }
        if (drq) lost = true;
        data = buf[pos++];
        drq = true;
        after(byteTime());
        break;
    case WriteByte:
        if (drq) { lost = true; data = 0; if (pos == 0) { done(); break; } }
        buf[pos++] = data;
        if (pos == len) {
            if (disc) disc->writeSector(d->track, side, sector, buf);
            if (cmd & 0x10) { sector++; phase = SectorStart; after(byteTime()); break; }
            drq = false;
            phase = ReadByte;                                   // CRC time, then finish
            pos = len;
            after(byteTime() * 3);
            break;
        }
        drq = true;
        after(byteTime());
        break;
    case TrackWrite:
        if (drq) lost = true;
        trk.push_back(drq ? 0 : data);
        drq = true;
        if (int(trk.size()) >= len) { drq = false; parseTrack(); done(); break; }
        after(byteTime());
        break;
    case NotFound: rnf = true; done(); break;
    default: done(); break;
    }
}

// Picks the sectors out of a "write track" stream (formatting).
void WD1770::parseTrack() {
    Drive *d = drive();
    if (!d || !d->disc || d->disc->mfm != dd) return;
    int sec = -1;
    for (size_t i = 0; i + 5 < trk.size(); i++) {
        if (trk[i] == 0xFE && trk[i + 5] == 0xF7) { sec = trk[i + 3]; i += 5; }
        else if ((trk[i] == 0xFB || trk[i] == 0xF8) && sec >= 0 && i + 257 < trk.size()) {
            if (d->disc->has(d->track, side, sec)) d->disc->writeSector(d->track, side, sec, &trk[i + 1]);
            sec = -1;
            i += 257;
        }
    }
}
