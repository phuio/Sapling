#include "roms.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

std::vector<uint8_t> readFile(const std::string &path, size_t limit) {
    std::vector<uint8_t> d;
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return d;
    uint8_t buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && d.size() < limit) d.insert(d.end(), buf, buf + n);
    fclose(f);
    return d;
}

static bool contains(const uint8_t *p, size_t n, const char *s) {
    return std::search(p, p + n, s, s + strlen(s)) != p + n;
}

RomInfo identifyRom(const std::vector<uint8_t> &d) {
    const uint8_t *p = d.data();
    size_t n = d.size();
    if (n == 131072) {
        // The Master's MegaROM: the MOS, then slots 9 to 15.
        if (contains(p, 16384, "OS 3.")) return {"master.rom", "Master 128 MOS"};
        return {};
    }
    if (n < 2048 || n > 16384) return {};
    if (n == 16384) {
        // An operating system: its reset vector points into itself.
        int reset = p[0x3FFC] | p[0x3FFD] << 8;
        if (reset >= 0xC000) {
            if (contains(p, n, "Acorn Electron")) return {"electron-os.rom", "Electron OS"};
            if (contains(p, n, "OS 2.")) return {"bplus-os.rom", "Model B+ OS"};
            if (contains(p, n, "BBC Computer") && contains(p, n, "OS 1.2") && !contains(p, n, "Acorn OS")) return {"bbc-os.rom", "Model B OS"};
        }
    }
    // A sideways ROM: "(C)" at the offset held in byte 7, after its title.
    size_t c = p[7];
    if (c + 4 > n || memcmp(p + c, "\0(C)", 4)) return {};
    std::string title;
    for (size_t i = 9; i < c && i < 48; i++) title += p[i] >= 32 && p[i] < 127 ? char(p[i]) : ' ';
    while (!title.empty() && title.back() == ' ') title.pop_back();
    std::string up;
    for (char ch : title) up += toupper(ch);
    // Which filing system hardware does it drive? Look for its controller's addresses.
    auto uses = [&](int a) {
        for (size_t i = 0; i + 2 < n; i++)
            if ((p[i] == 0x8D || p[i] == 0xAD || p[i] == 0x8E || p[i] == 0x9D || p[i] == 0xBD || p[i] == 0x99) &&
                p[i + 1] == (a & 255) && p[i + 2] == a >> 8) return true;
        return false;
    };
    if (up.find("AMPLE") == 0) return {"ample.rom", "AMPLE Nucleus"};
    if (up == "BASIC" && contains(p, 64, "1982")) return {"basic.rom", "BBC BASIC"};
    if (up.find("ADFS") != std::string::npos) {
        if (uses(0xFCC4) || uses(0xFCC0)) return {"adfs-electron.rom", "Electron Plus 3 ADFS"};
        return {"adfs-1770.rom", title};
    }
    if (up.find("DFS") != std::string::npos || up.find("DNFS") != std::string::npos || up.find("DISC") != std::string::npos) {
        if (uses(0xFE84) && uses(0xFE81)) return {"dfs-8271.rom", title};
        if (uses(0xFE84)) return {"dfs-1770.rom", title};
        if (uses(0xFE80) || uses(0xFE81)) return {"dfs-8271.rom", title};
    }
    return {"", title};
}

const char *modelName(Model m) {
    switch (m) {
    case Model::B: return "BBC Micro Model B";
    case Model::B1770: return "BBC Micro Model B with 1770 DFS";
    case Model::BPlus: return "BBC Micro Model B+";
    case Model::Master: return "BBC Master 128";
    case Model::Electron: return "Acorn Electron";
    case Model::ElectronPlus3: return "Acorn Electron with Plus 3";
    }
    return "";
}

std::vector<std::string> requiredRoms(Model m) {
    switch (m) {
    case Model::B: return {"bbc-os.rom", "basic.rom", "dfs-8271.rom"};
    case Model::B1770: return {"bbc-os.rom", "basic.rom", "dfs-1770.rom"};
    case Model::BPlus: return {"bplus-os.rom", "basic.rom", "dfs-1770.rom"};
    case Model::Master: return {"master.rom"};
    case Model::Electron: return {"electron-os.rom", "basic.rom"};
    case Model::ElectronPlus3: return {"electron-os.rom", "basic.rom", "adfs-electron.rom"};
    }
    return {};
}

std::string describeRom(const std::string &f) {
    static const char *const names[][2] = {
        {"bbc-os.rom", "Model B operating system (OS 1.20)"}, {"bplus-os.rom", "Model B+ operating system (OS 2.00)"},
        {"master.rom", "Master 128 MOS 3.20 (128K image)"}, {"electron-os.rom", "Electron operating system (OS 1.00)"},
        {"basic.rom", "BBC BASIC II"}, {"dfs-8271.rom", "Acorn DFS for the 8271 (0.9 or 1.2)"},
        {"dfs-1770.rom", "Acorn 1770 DFS (2.x)"}, {"adfs-1770.rom", "ADFS 1.30"}, {"adfs-electron.rom", "Electron Plus 3 ADFS 1.00"},
        {"ample.rom", "AMPLE Nucleus (Music 5000)"}};
    for (auto &n : names) if (f == n[0]) return n[1];
    return f;
}

std::vector<std::string> installRoms(Machine &m, const std::string &folder) {
    std::vector<std::string> missing;
    auto get = [&](const std::string &f) {
        auto d = readFile(folder + "/" + f);
        if (d.empty()) missing.push_back(f);
        return d;
    };
    for (auto &r : m.roms) r = Rom();
    auto slot = [&](int s, const std::string &f) { m.roms[s].load(get(f)); };
    auto optional = [&](int s, const std::string &f) { m.roms[s].load(readFile(folder + "/" + f)); };
    auto ram = [&](int s) { m.roms[s].present = m.roms[s].ram = true; };
    switch (m.model) {
    case Model::B:
        m.os = get("bbc-os.rom");
        slot(15, "basic.rom");
        slot(14, "dfs-8271.rom");
        for (int i = 4; i < 8; i++) ram(i);
        break;
    case Model::B1770:
        m.os = get("bbc-os.rom");
        slot(15, "basic.rom");
        slot(14, "dfs-1770.rom");
        optional(13, "adfs-1770.rom");
        for (int i = 4; i < 8; i++) ram(i);
        break;
    case Model::BPlus:
        m.os = get("bplus-os.rom");
        slot(15, "basic.rom");
        slot(11, "dfs-1770.rom");
        optional(10, "adfs-1770.rom");
        for (int i : {0, 1, 12, 13}) ram(i);                    // the 128K version's extra RAM
        break;
    case Model::Master: {
        auto d = get("master.rom");
        if (d.size() == 131072) {
            m.os.assign(d.begin(), d.begin() + 16384);
            for (int i = 0; i < 7; i++) {
                auto at = d.begin() + 16384 * (i + 1);
                m.roms[9 + i].load({at, at + 16384});
            }
        } else if (missing.empty()) missing.push_back("master.rom");
        for (int i = 4; i < 8; i++) ram(i);
        break;
    }
    case Model::Electron:
    case Model::ElectronPlus3:
        m.os = get("electron-os.rom");
        slot(11, "basic.rom");
        slot(10, "basic.rom");
        if (m.model == Model::ElectronPlus3) slot(15, "adfs-electron.rom");
        break;
    }
    if (m.synthFitted() == Synth::Music5000) {
        // Its language ROM, in the highest free slot. The Music 500's software loads from disc or tape
        // instead, and has a program of the same name that the ROM would get in the way of.
        auto d = readFile(folder + "/ample.rom");
        for (int s = 15; s >= 0 && !d.empty(); s--) {
            if (m.roms[s].present || (m.isElectron() && s >= 8 && s < 12)) continue;
            m.roms[s].load(d);
            break;
        }
    }
    if (m.model != Model::Master && m.os.size() != 16384 && missing.empty()) missing.push_back("operating system");
    // The same file missing twice is one problem.
    missing.erase(std::unique(missing.begin(), missing.end()), missing.end());
    return missing;
}
