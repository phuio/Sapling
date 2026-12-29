// Runs a machine without a window, for testing: types keys, saves the screen, prints text.
#include "../core/bbc.h"
#include "../core/roms.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void screenshot(Machine &m, const std::string &path) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", Screen::VW, Screen::VH);
    for (int y = 0; y < Screen::VH; y++)
        for (int x = 0; x < Screen::VW; x++) {
            uint32_t p = m.screen.line(y + Screen::VY)[x + Screen::VX];
            fputc(p >> 16, f); fputc(p >> 8, f); fputc(p, f);
        }
    fclose(f);
}

int main(int argc, char **argv) {
    std::string romDir = "roms", err;
    std::unique_ptr<Machine> m;
    Synth synth = Synth::None;
    auto need = [&] { if (!m) { puts("--model first"); exit(2); } };
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        std::string v = i + 1 < argc ? argv[i + 1] : "";
        if (a == "--synth") { synth = v == "500" ? Synth::Music500 : Synth::Music5000; i++; }      // before --model
        else if (a == "--roms") { romDir = v; i++; }
        else if (a == "--model") {
            static const std::pair<const char *, Model> names[] = {{"b", Model::B}, {"b1770", Model::B1770}, {"bplus", Model::BPlus},
                {"master", Model::Master}, {"electron", Model::Electron}, {"plus3", Model::ElectronPlus3}};
            for (auto &n : names) if (v == n.first) m = Machine::create(n.second);
            need();
            m->fitSynth(synth);
            auto miss = installRoms(*m, romDir);
            for (auto &s : miss) printf("missing %s\n", describeRom(s).c_str());
            if (!miss.empty()) return 1;
            m->powerOn();
            i++;
        } else if (a == "--rom") {              // slot:file
            need(); int s = atoi(v.c_str()); m->roms[s & 15].load(readFile(v.substr(v.find(':') + 1))); m->powerOn(); i++;
        } else if (a == "--disc" || a == "--disc1") {
            need();
            auto d = DiscImage::open(v, err);
            if (!d) { puts(err.c_str()); return 1; }
            m->drives.d[a == "--disc1"].disc = d; i++;
        } else if (a == "--new") {              // kind:path
            auto d = DiscImage::create(v.substr(v.find(':') + 1), v.substr(0, v.find(':')), err);
            if (!d) { puts(err.c_str()); return 1; }
            i++;
        } else if (a == "--tape") { need(); if (!m->tape.load(v, err)) { puts(err.c_str()); return 1; } i++; }
        else if (a == "--record") { need(); m->tape.startRecording(v); i++; }
        else if (a == "--stoprecord") { need(); printf("saved: %d\n", m->tape.finishRecording()); }
        else if (a == "--autoboot") { need(); m->autoboot(); }
        else if (a == "--autoboot-adfs") { need(); m->autoboot(Key::A); }
        else if (a == "--break") { need(); m->breakKey(); }
        else if (a == "--type") {               // \n becomes RETURN
            need();
            std::string t;
            for (size_t k = 0; k < v.size(); k++)
                if (v[k] == '\\' && k + 1 < v.size() && v[k + 1] == 'n') { t += '\n'; k++; } else t += v[k];
            m->type(t);
            while (m->isTyping()) m->run(100000);
            i++;
        } else if (a == "--key") {              // hexcode:down|up
            need(); m->key(strtol(v.c_str(), nullptr, 16), v.find("down") != std::string::npos); i++;
        } else if (a == "--run") {
            need();
            auto t0 = std::chrono::steady_clock::now();
            m->run(int64_t(atof(v.c_str()) * 2e6));
            double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (getenv("SPEED")) printf("%.1fx real time\n", atof(v.c_str()) / s);
            m->audio.out.clear();
            i++;
        } else if (a == "--shot") { need(); screenshot(*m, v); i++; }
        else if (a == "--text") {               // Mode 7 screen as text
            need();
            int top = m->peek(0x350) | m->peek(0x351) << 8;
            for (int r = 0; r < 25; r++) {
                std::string l;
                for (int c = 0; c < 40; c++) {
                    int ad = top + r * 40 + c;
                    if (ad >= 0x8000) ad -= 0x400;
                    int ch = m->peek(ad) & 0x7F;
                    l += ch < 32 ? ' ' : ch == 127 ? '#' : char(ch);
                }
                while (!l.empty() && l.back() == ' ') l.pop_back();
                puts(l.c_str());
            }
        } else if (a == "--flush") { need(); for (auto &d : m->drives.d) if (d.disc) printf("flushed: %d\n", d.disc->flush()); }
        else if (a == "--pc") { need(); printf("pc=%04X a=%02X x=%02X y=%02X s=%02X p=%02X jam=%d t=%.3f\n", m->cpu.pc, m->cpu.a, m->cpu.x, m->cpu.y, m->cpu.s, m->cpu.p, m->cpu.jammed, m->now / 2e6); }
        else if (a == "--jam") {                // run until the CPU jams, then show how it got there
            need();
            std::deque<std::array<int, 6>> h;
            for (uint64_t end = m->now + int64_t(atof(v.c_str()) * 2e6); m->now < end && !m->cpu.jammed;) {
                int from = m->cpu.pc, op = m->peek(from);
                m->run(1);
                if (m->cpu.pc < from || m->cpu.pc > from + 3) h.push_back({from, m->cpu.pc, op, m->cpu.a, m->cpu.x, m->cpu.s});
                if (h.size() > 60) h.pop_front();
            }
            for (auto &e : h) printf("%04X->%04X op %02X a=%02X x=%02X s=%02X\n", e[0], e[1], e[2], e[3], e[4], e[5]);
            i++;
        }
        else if (a == "--pitch") {              // seconds: plays that long and reports the pitch and level
            need(); m->audio.out.clear(); m->run(int64_t(atof(v.c_str()) * 2e6));
            auto &o = m->audio.out; int up = 0; float hi = 0;
            for (size_t k = 1; k < o.size(); k++) { up += o[k - 1] <= 0 && o[k] > 0; if (o[k] > hi) hi = o[k]; }
            printf("%zu samples, %.1f Hz, peak %.2f\n", o.size(), up * 48000.0 / o.size(), hi);
            i++;
        }
        else if (a == "--wav") {                // seconds:path, both sound sources mixed, stereo
            need();
            double secs = atof(v.c_str());
            m->audio.out.clear(); for (auto &r : m->music) r.out.clear();
            m->run(int64_t(secs * 2e6));
            std::vector<int16_t> pcm;
            for (size_t k = 0; k < m->audio.out.size(); k++)
                for (auto &r : m->music) {
                    float s = m->audio.out[k] + (k < r.out.size() ? r.out[k] * MusicGain : 0);
                    pcm.push_back(int16_t(32767 * (s > 1 ? 1 : s < -1 ? -1 : s)));
                }
            uint32_t n = uint32_t(pcm.size() * 2), h[11] = {0x46464952, n + 36, 0x45564157, 0x20746D66, 16, 0x00020001, 48000, 192000, 0x00100004, 0x61746164, n};
            if (FILE *f = fopen(v.substr(v.find(':') + 1).c_str(), "wb")) { fwrite(h, 1, 44, f); fwrite(pcm.data(), 1, n, f); fclose(f); }
            i++;
        }
        else if (a == "--joy") { need(); m->joystick(0, 1); m->joystick(1, 0); m->fire(0, true); }
        else if (a == "--area") { need(); auto r = m->screen.active; printf("x %d-%d y %d-%d: %d x %d\n", r.x0 - Screen::VX, r.x1 - Screen::VX, r.y0 - Screen::VY, r.y1 - Screen::VY, r.x1 - r.x0, r.y1 - r.y0); }
        else if (a == "--leds") { need(); printf("caps=%d shift=%d motor=%d\n", m->capsLed(), m->shiftLed(), m->tapeMotor()); }
        else if (a == "--mem") {                // hexaddr:length
            need(); int ad = strtol(v.c_str(), nullptr, 16), n = atoi(v.substr(v.find(':') + 1).c_str());
            for (int k = 0; k < n; k++) printf("%02X%s", m->peek(ad + k), k + 1 == n ? "\n" : " ");
            i++;
        }
        else if (a == "--id") { for (; ++i < argc;) { auto r = identifyRom(readFile(argv[i])); printf("%-40s %-20s %s\n", argv[i], r.file.c_str(), r.title.c_str()); } }
        else { printf("unknown option %s\n", a.c_str()); return 2; }
    }
}
