// What every emulated machine offers to the app around it.
#pragma once
#include "cpu6502.h"
#include "disc.h"
#include "keys.h"
#include "music.h"
#include "screen.h"
#include "sound.h"
#include "tape.h"
#include <array>
#include <deque>
#include <memory>
#include <string>

enum class Synth { None, Music500, Music5000 };

enum class Model { B, B1770, BPlus, Master, Electron, ElectronPlus3 };

struct Rom {
    std::array<uint8_t, 16384> data;
    bool present = false, ram = false;
    Rom() { data.fill(0xFF); }
    void load(const std::vector<uint8_t> &v) {     // 2K-16K images repeat to fill the slot
        if (v.empty()) return;
        for (size_t i = 0; i < data.size(); i++) data[i] = v[i % v.size()];
        present = true;
    }
};

class Machine : public Bus {
public:
    static std::unique_ptr<Machine> create(Model m);
    explicit Machine(Model m) : model(m), cpu(*this) {}

    const Model model;
    CPU cpu;
    Screen screen;
    Drives drives;
    Tape tape;
    Resampler audio;
    Resampler music[2];             // the synthesiser, left and right; empty if there isn't one
    std::array<Rom, 16> roms;       // sideways slots
    std::vector<uint8_t> os;        // 16K

    // Plugs in or removes a Music 500/5000. Do it before switching on.
    void fitSynth(Synth s) { fitted = s; synth = s == Synth::None ? nullptr : std::make_unique<MusicSynth>(); }
    Synth synthFitted() const { return fitted; }

    virtual void powerOn() = 0;
    virtual void breakKey() = 0;    // the BREAK key: a soft reset
    // SHIFT+BREAK, which starts the disc in drive 0. Holding A or D as well picks ADFS or DFS.
    void autoboot(int fsKey = Key::None) { holdUntil = now + 2000000; holdKey = fsKey; keyChanged(); breakKey(); }

    void run(int64_t ticks) { if (!queued.empty()) applyKeys(); for (uint64_t end = now + ticks; now < end;) { cpu.step(); if (now >= nextType) typeTick(); } }

    void key(int code, bool down);          // at once
    // For live input: keeps events in order, with each key down (or up) for at least 30 ms, so
    // that even the quickest tap is seen by the machine's 100 Hz keyboard scan.
    void keyEvent(int code, bool down) { if (code >= 0) queued.push_back({code, down}); }
    bool isPressed(int code) const { return pressed((code >> 4) & 7, code & 15); }
    void releaseAllKeys() { queued.clear(); matrix.fill(0); keyChanged(); }
    void type(const std::string &latin1) { for (unsigned char c : latin1) typing.push_back(c); if (nextType == ~0ull) nextType = now; }
    bool isTyping() const { return !typing.empty() || typeState || capsTapped; }
    void stopTyping() { typing.clear(); }

    void joystick(int channel, float v) { adc[channel & 3] = v; }   // 0 to 1
    void fire(int n, bool down) { fireButton[n & 1] = down; }

    virtual bool tapeMotor() const = 0;
    virtual bool capsLed() const = 0;
    virtual bool shiftLed() const { return false; }
    bool driveLight() const { return drives.activeUntil > fdcNow(); }
    bool isElectron() const { return model == Model::Electron || model == Model::ElectronPlus3; }

    // Everything about the machine except its ROMs, discs and tape contents. Keys come up released.
    virtual void state(StateIO &io);

    uint64_t now = 0;               // 2 MHz ticks since power on
    virtual uint8_t peek(uint16_t a) = 0;   // memory as the CPU sees it, without side effects

    // Battery-backed memory of the Master, for the app to keep between runs.
    std::array<uint8_t, 64> cmos{};

protected:
    std::unique_ptr<MusicSynth> synth;
    Synth fitted = Synth::None;
    void synthTick() {
        synth->tick();
        if (!(now & 7)) for (int i = 0; i < 2; i++) music[i].push(synth->output(i));
    }
    // Addresses &FC00-&FDFF on the 1 MHz bus. It only listens; nothing can be read back.
    void busWrite(uint16_t a, uint8_t v) {
        if (!synth) return;
        if (a == 0xFCFF) synth->select(v);
        else if (a >= 0xFD00) synth->write(a & 255, v);
    }
    virtual void keyChanged() {}
    virtual uint64_t fdcNow() const { return 0; }
    std::array<uint16_t, 8> matrix{};       // [row] bit per column
    bool pressed(int row, int col) const {
        if (holdUntil > now && ((row == 0 && col == 0) || holdKey == (row << 4 | col))) return true;
        return (matrix[row & 7] >> col) & 1;
    }
    float adc[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    bool fireButton[2] = {};
    uint64_t holdUntil = 0;
    int holdKey = Key::None;

private:
    void typeTick();
    void applyKeys();
    struct KeyEvent { int code; bool down; };
    std::deque<KeyEvent> queued;
    std::array<uint64_t, 128> changedAt{};
    std::deque<uint8_t> typing;
    uint64_t nextType = ~0ull;
    KeyStroke held;
    int typeState = 0;
    bool capsTapped = false;
};
