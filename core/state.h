// Machine state files.
#pragma once
#include "machine.h"

struct SavedState {
    Model model = Model::B;
    struct Disc { std::string path; bool protect = false; uint32_t crc = 0; } disc[2];
    std::string tape;               // path, or empty
    Synth synth = Synth::None;
    uint32_t version = 0;
    std::vector<uint8_t> body;      // the machine itself
};

// The contents of a state file for a machine.
std::vector<uint8_t> packState(Machine &m);
// Reads the outside of a state file. Returns an explanation if it can't be used, or nothing.
std::string unpackState(const std::vector<uint8_t> &file, SavedState &s);
// Puts a saved state into a newly made machine of the right model, with its ROMs, discs and tape
// already in place. Returns an explanation on failure, when the machine should be thrown away.
std::string restoreState(Machine &m, const SavedState &s);
