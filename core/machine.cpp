#include "machine.h"
#include "bbc.h"
#include "electron.h"

std::unique_ptr<Machine> Machine::create(Model m) {
    if (m == Model::Electron || m == Model::ElectronPlus3) return std::make_unique<Electron>(m);
    return std::make_unique<Bbc>(m);
}

void Machine::state(StateIO &io) {
    cpu.state(io);
    io(now, holdUntil, holdKey);
    bound(holdKey, -1, 127);
    for (auto &r : roms) if (r.ram) io(r.data);
    drives.state(io);
    tape.state(io);
    if (synth && io.version >= 2) synth->state(io);
}

void Machine::key(int code, bool down) {
    if (code < 0) return;
    uint16_t bit = 1 << (code & 15);
    if (down) matrix[(code >> 4) & 7] |= bit; else matrix[(code >> 4) & 7] &= ~bit;
    keyChanged();
}

void Machine::applyKeys() {
    while (!queued.empty()) {
        KeyEvent e = queued.front();
        bool isDown = (matrix[(e.code >> 4) & 7] >> (e.code & 15)) & 1;
        if (isDown != e.down) {
            uint64_t &since = changedAt[e.code & 127];
            if (since && now - since < 60000) return;
            since = now;
            key(e.code, e.down);
        }
        queued.pop_front();
    }
}

// Types queued text on the emulated keyboard: press, release, next.
void Machine::typeTick() {
    if (typeState) {
        key(held.key, false);
        if (held.shift) key(Key::Shift, false);
        if (held.ctrl) key(Key::Ctrl, false);
        typeState = 0;
        nextType = now + 60000;
        return;
    }
    if (typing.empty()) {
        if (!capsTapped) { nextType = ~0ull; return; }
        capsTapped = false;             // put caps lock back as it was
        held = {Key::CapsLock, isElectron()};   // the Electron needs SHIFT with it
        if (held.shift) key(Key::Shift, true);
        key(held.key, true);
        typeState = 1;
        nextType = now + 70000;
        return;
    }
    if (driveLight()) { nextType = now + 100000; return; }     // keys are lost while a disc is busy
    int c = typing.front();
    typing.pop_front();
    if (c == '\r' && !typing.empty() && typing.front() == '\n') typing.pop_front();
    held = strokeFor(c, isElectron());
    if (held.key < 0) { nextType = now + 1; return; }
    bool upper = c >= 'A' && c <= 'Z', lower = c >= 'a' && c <= 'z';
    if (lower && capsLed()) {       // no lower case with caps lock on, so turn it off for now
        typing.push_front(c);
        held = {Key::CapsLock, isElectron()};   // the Electron needs SHIFT with it
        capsTapped = true;
    } else if (upper && capsLed()) held.shift = false;
    if (held.shift) key(Key::Shift, true);
    if (held.ctrl) key(Key::Ctrl, true);
    key(held.key, true);
    typeState = 1;
    nextType = now + 70000;
}
