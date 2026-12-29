#include "emu.h"
#include "../core/roms.h"
#include "../core/state.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <pthread.h>
#include <pthread/qos.h>
#endif

using Clock = std::chrono::steady_clock;

Emu::Emu(std::string s) : support(std::move(s)) {
    mkdir(support.c_str(), 0755);
    mkdir(romFolder().c_str(), 0755);
    thread = std::thread([this] { loop(); });
}

Emu::~Emu() {
    quit = true;
    thread.join();
    saveState();
}

std::string Emu::extraFolder(Model m) const {
    static const char *const names[] = {"model-b", "model-b-1770", "model-b-plus", "master", "electron", "electron-plus3"};
    return romFolder() + "/extra-" + names[int(m)];
}

// The Music 500's bus interface was unreliable on the later machines; the Music 5000 put that right.
bool Emu::canFit(Synth s, Model m) { return s != Synth::Music500 || m == Model::B || m == Model::B1770; }

// A machine with its ROMs in, not yet switched on.
std::unique_ptr<Machine> Emu::build(Model m, Synth s, std::vector<std::string> &missing) {
    auto fresh = Machine::create(m);
    if (canFit(s, m)) fresh->fitSynth(s);
    missing = installRoms(*fresh, romFolder());
    if (!missing.empty()) return nullptr;

    // ROMs the user has added, into the highest free slots.
    std::vector<std::string> extra;
    if (DIR *d = opendir(extraFolder(m).c_str())) {
        while (dirent *e = readdir(d)) if (e->d_name[0] != '.') extra.push_back(extraFolder(m) + "/" + e->d_name);
        closedir(d);
    }
    std::sort(extra.begin(), extra.end());
    for (auto &f : extra)
        for (int s = 15; s >= 0; s--) {
            bool keyboard = fresh->isElectron() && s >= 8 && s < 12;
            if (keyboard || fresh->roms[s].present) continue;
            fresh->roms[s].load(readFile(f));
            break;
        }
    return fresh;
}

std::vector<std::string> Emu::boot(Model m) {
    std::vector<std::string> missing;
    auto fresh = build(m, synth, missing);
    if (!fresh) return missing;
    saveState();
    if (m == Model::Master) {
        auto c = readFile(support + "/master-settings.bin");
        if (c.size() == fresh->cmos.size()) std::copy(c.begin(), c.end(), fresh->cmos.begin());
    }
    std::lock_guard<std::mutex> g(lock);
    if (machine) {
        for (int i = 0; i < 2; i++) fresh->drives.d[i].disc = machine->drives.d[i].disc;
        fresh->tape = std::move(machine->tape);
        fresh->tape.rewind();
    }
    machine = std::move(fresh);
    seenFrames = 0;
    machine->powerOn();
    return {};
}

std::string Emu::saveMachine(const std::string &path) {
    std::vector<uint8_t> file;
    {
        std::lock_guard<std::mutex> g(lock);
        if (!machine) return "No machine is running.";
        if (machine->tape.isRecording()) return "A tape is being recorded. Stop recording first, then save.";
        flushDiscs(true);           // so the disc files match the state
        file = packState(*machine);
    }
    // Write beside any old file and swap, so a failure can't spoil it.
    std::string tmp = path + ".saving";
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) return "The file couldn't be written there.";
    bool ok = fwrite(file.data(), 1, file.size(), f) == file.size();
    ok = fclose(f) == 0 && ok;
    if (ok && rename(tmp.c_str(), path.c_str()) == 0) return "";
    remove(tmp.c_str());
    return "The file couldn't be written there. The disk may be full.";
}

std::string Emu::loadMachine(const std::string &path, std::string &notes) {
    SavedState s;
    auto file = readFile(path, 8 << 20);
    if (file.empty()) return "The file is missing or empty.";
    std::string bad = unpackState(file, s);
    if (!bad.empty()) return bad;
    std::vector<std::string> missing;
    auto fresh = build(s.model, s.synth, missing);
    if (!fresh) return std::string("It's a ") + modelName(s.model) + ", and the ROMs for that machine haven't been imported.";

    auto name = [](const std::string &p) { return p.substr(p.find_last_of('/') + 1); };
    saveState();                    // discs in use now, which may be the same ones
    for (int i = 0; i < 2; i++) {
        auto &d = s.disc[i];
        if (d.path.empty()) continue;
        std::string err;
        auto disc = DiscImage::open(d.path, err);
        if (!disc) { notes += "The disc \"" + name(d.path) + "\" has been moved or deleted, so drive " + std::to_string(i) + " is empty.\n"; continue; }
        if (disc->crc() != d.crc) notes += "The disc \"" + name(d.path) + "\" has changed since then. The machine will see it as it is now.\n";
        disc->protect = d.protect;
        fresh->drives.d[i].disc = disc;
    }
    if (!s.tape.empty()) {
        std::string err;
        if (!fresh->tape.load(s.tape, err)) notes += "The tape \"" + name(s.tape) + "\" has been moved or deleted, so the tape deck is empty.\n";
    }
    bad = restoreState(*fresh, s);
    if (!bad.empty()) return bad;
    std::lock_guard<std::mutex> g(lock);
    // Its battery-backed settings and clock carry on as they are, like a real one's.
    if (machine && machine->model == s.model) fresh->cmos = machine->cmos;
    else if (s.model == Model::Master) {
        auto c = readFile(support + "/master-settings.bin");
        if (c.size() == fresh->cmos.size()) std::copy(c.begin(), c.end(), fresh->cmos.begin());
    }
    machine = std::move(fresh);
    synth = s.synth;
    seenFrames = machine->screen.frames;
    return "";
}

void Emu::flushDiscs(bool force) {
    for (auto &d : machine->drives.d) {
        if (!d.disc || !d.disc->dirty() || (machine->driveLight() && !force)) continue;
        if (!d.disc->flush()) {
            d.disc->readOnly = true;        // don't keep trying
            std::lock_guard<std::mutex> g(frameLock);
            error = "Changes to the disc could not be saved to " + d.disc->path + ". The disc is now write-protected.";
        }
    }
}

void Emu::saveState() {
    std::lock_guard<std::mutex> g(lock);
    if (!machine) return;
    flushDiscs(true);
    machine->tape.finishRecording();
    if (machine->model == Model::Master) {
        if (FILE *f = fopen((support + "/master-settings.bin").c_str(), "wb")) {
            fwrite(machine->cmos.data(), 1, machine->cmos.size(), f);
            fclose(f);
        }
    }
}

std::string Emu::takeError() {
    std::lock_guard<std::mutex> g(frameLock);
    std::string e;
    e.swap(error);
    return e;
}

void Emu::grabFrame() {
    std::lock_guard<std::mutex> g(frameLock);
    frame.resize(size_t(W) * H);
    for (int y = 0; y < H; y++)
        memcpy(&frame[size_t(y) * W], machine->screen.line(y + Screen::VY) + Screen::VX, W * 4);
    Screen::Area a = machine->screen.active;
    frameArea.x0 = std::max(0, a.x0 - Screen::VX);
    frameArea.y0 = std::max(0, a.y0 - Screen::VY);
    frameArea.x1 = std::min(W, a.x1 - Screen::VX);
    frameArea.y1 = std::min(H, a.y1 - Screen::VY);
    fresh = true;
}

bool Emu::takeFrame(std::vector<uint32_t> &out, Screen::Area &area) {
    std::lock_guard<std::mutex> g(frameLock);
    if (!fresh) return false;
    out = frame;
    area = frameArea;
    fresh = false;
    return true;
}

void Emu::loop() {
    constexpr int64_t Slice = 20000;        // 10 ms of emulated time
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
    auto next = Clock::now();
    auto lastShown = Clock::now();
    while (!quit) {
        const int pct = speed;
        bool fast = false, idle = true, show = false;
        if (!paused) {
            std::lock_guard<std::mutex> g(lock);
            if (machine) {
                idle = false;
                Machine &m = *machine;
                bool loading = m.tapeMotor() && m.tape.loaded() && !m.tape.isRecording() && !m.tape.atEnd();
                fast = pct == FullSpeed || (fastTape && loading) || m.isTyping();
                // Nudge the sample rate so the sound buffer stays about 40 ms full.
                double fill = double(head - tail) / (Rate * 0.04);
                // At up to double speed the sound keeps up, at a higher pitch. Beyond that it's just noise.
                bool audible = !fast && pct <= 200;
                for (Resampler *r : {&m.audio, &m.music[0], &m.music[1]})
                    r->setRates(250000.0 * (audible ? pct : 100) / 100, Rate * (1 + 0.004 * std::max(-1.0, std::min(1.0, 1 - fill))));
                for (int64_t t = 0; t < Slice; t += 1000) {
                    m.run(1000);
                    if (m.screen.frames != seenFrames) {
                        seenFrames = m.screen.frames;
                        // At full tilt there's no point drawing more than the display shows.
                        if ((!fast && pct == 100) || Clock::now() - lastShown > std::chrono::milliseconds(15)) {
                            grabFrame();
                            lastShown = Clock::now();
                            show = true;
                        }
                    }
                }
                if (audible)
                    for (size_t i = 0; i < m.audio.out.size() && head - tail < Ring; i++) {
                        for (int side = 0; side < 2; side++) {
                            auto &tune = m.music[side].out;
                            float v = m.audio.out[i] + (i < tune.size() ? tune[i] * MusicGain : 0);
                            // Round off anything too loud rather than clipping it.
                            float a = std::fabs(v);
                            if (a > 0.8f) v = std::copysign(0.8f + 0.2f * std::tanh((a - 0.8f) * 5), v);
                            ring[(head % Ring) * 2 + side] = v;
                        }
                        head++;
                    }
                m.audio.out.clear();
                for (int side = 0; side < 2; side++) {
                    float top = 0;
                    for (float v : m.music[side].out) top = std::max(top, std::fabs(v) * MusicGain);
                    m.music[side].out.clear();
                    // Up at once, down gently, like a meter.
                    musicLevel[side] = std::min(1.0f, std::max(top, musicLevel[side] * 0.96f));
                }
                flushDiscs(false);
            }
        }
        hurrying = fast;
        if (show && onFrame) onFrame();
        auto now = Clock::now();
        if (fast) { next = now; std::this_thread::sleep_for(std::chrono::microseconds(100)); continue; }    // let the app in
        next += std::chrono::microseconds(pct ? 1000000 / pct : 10000);
        if (idle || next < now - std::chrono::milliseconds(100)) next = now + std::chrono::milliseconds(10);
        std::this_thread::sleep_until(next);
    }
}

void Emu::readAudio(float *out, int n) {
    float vol = muted ? 0 : volume.load();
    unsigned have = head - tail;
    if (!primed && have > Rate * 0.03) primed = true;
    for (int i = 0; i < n; i++) {
        if (primed && have) {
            for (int side = 0; side < 2; side++) last[side] = ring[(tail % Ring) * 2 + side];
            tail++;
            have--;
        } else {
            primed = primed && have;
            for (float &v : last) v *= 0.995f;                  // fade out rather than click
        }
        for (int side = 0; side < 2; side++) out[i * 2 + side] = last[side] * vol;
    }
}
