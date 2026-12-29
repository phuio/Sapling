// Cassette: plays UEF files as a stream of tone, silence and bytes, and records new ones.
#pragma once
#include "stateio.h"
#include <cstdint>
#include <string>
#include <vector>

class Tape {
public:
    enum Kind : uint8_t { Silence, Tone, Byte };
    struct Event { Kind kind; uint8_t byte; int64_t ticks; };      // 2 MHz ticks

    bool load(const std::string &path, std::string &err);
    void eject() { events.clear(); path.clear(); rewind(); }
    void startRecording(const std::string &p) { eject(); path = p; recording = true; pendingTone = 0; unsaved = false; }
    bool finishRecording();         // writes the UEF and rewinds to play it
    void rewind() { idx = 0; left = 0; started = false; }
    bool loaded() const { return !events.empty(); }
    bool isRecording() const { return recording; }
    bool atEnd() const { return idx >= events.size(); }
    double seconds() const;
    double position() const;

    // Advance one tick with the motor on. True when a byte has just completed.
    bool tick(uint8_t &byte);
    bool tone() const { return started && idx < events.size() && events[idx].kind == Tone; }

    void recordByte(uint8_t b);
    void recordTone(int64_t ticks) { if (recording) pendingTone += ticks; }

    // The position only; the tape itself is loaded from its file.
    void state(StateIO &io) {
        uint64_t i = idx, n = events.size();
        io(i, n, left, started);
        idx = size_t(i < events.size() ? i : events.size());
        if (n != events.size()) { idx = 0; left = 0; started = false; }     // it's been changed or removed
    }

    std::string path;

private:
    std::vector<Event> events;
    size_t idx = 0;
    int64_t left = 0;
    bool started = false, recording = false, unsaved = false;
    int64_t pendingTone = 0;
};
