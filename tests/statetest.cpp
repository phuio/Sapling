// Saves a machine at many moments and checks that the restored copy then behaves identically.
#include "../core/roms.h"
#include "../core/state.h"
#include <cstdio>
#include <cstdlib>
static uint64_t print(Machine &m) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    for (int a = 0; a < 65536; a++) if (a < 0xFC00 || a >= 0xFF00) add(m.peek(a));
    for (int y = Screen::VY; y < Screen::VY + Screen::VH; y++)          // the visible part
        for (int x = Screen::VX; x < Screen::VX + Screen::VW; x++) add(m.screen.line(y)[x]);
    add(m.now); add(m.cpu.pc); add(m.cpu.a); add(m.cpu.x); add(m.cpu.y); add(m.cpu.s); add(m.cpu.p);
    add(uint64_t(m.tape.position() * 1000)); add(m.drives.d[0].track);
    for (float f : m.audio.out) add(uint64_t(int64_t(f * 100000)));
    for (auto &r : m.music) for (float f : r.out) add(uint64_t(int64_t(f * 100000)));
    return h;
}
int main(int argc, char **argv) {       // roms model(0-5) kind(disc|tape|none) file [text]
    if (argc < 5) return 2;
    Model model = Model(atoi(argv[2]));
    std::string kind = argv[3], err;
    auto fresh = [&] {
        auto m = Machine::create(model);
        m->fitSynth(getenv("SYNTH") ? Synth(atoi(getenv("SYNTH"))) : Synth::None);
        installRoms(*m, argv[1]);
        if (kind == "disc") m->drives.d[0].disc = DiscImage::open(argv[4], err);
        if (kind == "tape") m->tape.load(argv[4], err);
        return m;
    };
    auto m = fresh();
    m->powerOn();
    m->run(3000000);
    if (kind == "disc" && argc < 6) m->autoboot(); else m->type(argc > 5 ? argv[5] : "*TAPE\nCHAIN\"\"\n");
    while (m->isTyping()) m->run(1000);
    srand(1);
    int bad = 0, n = 0;
    size_t biggest = 0;
    for (; n < 40; n++) {
        m->run(rand() % 1500000 + 1);
        auto file = packState(*m);
        biggest = std::max(biggest, file.size());
        SavedState s;
        auto c = fresh();
        err = unpackState(file, s);
        if (err.empty()) err = restoreState(*c, s);
        if (!err.empty()) { puts(err.c_str()); return 1; }
        // A few frames for the picture and the sound's averaging to settle, then compare.
        for (auto *p : {m.get(), c.get()}) p->run(400000);
        c->audio = m->audio;
        for (int i = 0; i < 2; i++) c->music[i] = m->music[i];
        for (auto *p : {m.get(), c.get()}) { p->audio.out.clear(); for (auto &r : p->music) r.out.clear(); p->run(300000); }
        if (print(*m) != print(*c)) { bad++; printf("differs at save %d, t=%.3f pc %04X/%04X\n", n, m->now / 2e6, m->cpu.pc, c->cpu.pc); }
    }
    printf("model %d: %d of %d restored copies identical, file up to %zu bytes\n", int(model), n - bad, n, biggest);
    return bad != 0;
}
