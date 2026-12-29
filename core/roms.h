// Works out what a ROM image is from its contents, so file names don't matter.
#pragma once
#include "machine.h"
#include <string>
#include <vector>

struct RomInfo {
    // Standard file name in the ROM library, or empty if the file isn't a ROM.
    std::string file;
    std::string title;
};

RomInfo identifyRom(const std::vector<uint8_t> &d);
const char *modelName(Model m);
// Files (standard names) each machine can't start without.
std::vector<std::string> requiredRoms(Model m);
// Fills in the OS and sideways ROMs from a folder of standard-named files.
// Returns what's missing (empty on success).
std::vector<std::string> installRoms(Machine &m, const std::string &folder);
std::vector<uint8_t> readFile(const std::string &path, size_t limit = 1 << 20);
std::string describeRom(const std::string &file);
