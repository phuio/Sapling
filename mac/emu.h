// Runs a machine on its own thread at the right speed, and hands pictures and
// sound to the app. Plain C++: nothing here depends on macOS.
#pragma once
#include "../core/machine.h"
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Emu {
public:
    static constexpr int W = Screen::VW, H = Screen::VH;
    static constexpr double Rate = 48000;

    Emu(std::string supportFolder);
    ~Emu();

    // Switches machine, keeping discs and tape in place. Returns the missing ROMs; if
    // there are any, the machine that was running carries on.
    std::vector<std::string> boot(Model m);
    // Machine states. Both return an explanation if they fail. Loading replaces the machine, discs and
    // tape only if all's well; notes then says what, if anything, isn't as it was.
    std::string saveMachine(const std::string &path);
    std::string loadMachine(const std::string &path, std::string &notes);
    bool running() { std::lock_guard<std::mutex> g(lock); return machine != nullptr; }
    Model model() { std::lock_guard<std::mutex> g(lock); return machine ? machine->model : Model::B; }

    // Calls f with the machine while the emulation is held still. Does nothing if none is running.
    template <class F> void with(F f) {
        std::lock_guard<std::mutex> g(lock);
        if (machine) f(*machine);
    }

    std::string romFolder() const { return support + "/ROMs"; }
    std::string extraFolder(Model m) const;
    void saveState();                       // unsaved discs and the Master's settings
    std::string takeError();                // a disc that couldn't be written, for example

    // Copies the latest picture out. False if there's been no new one since last time.
    // area is the part inside the border, in pixels of the picture.
    bool takeFrame(std::vector<uint32_t> &out, Screen::Area &area);
    std::function<void()> onFrame;          // called on the emulation thread

    void readAudio(float *out, int n);      // n stereo frames; called on the audio thread

    std::atomic<bool> paused{false}, fastTape{true}, muted{false};
    static constexpr int FullSpeed = 0;
    std::atomic<int> speed{100};            // per cent of the real machine, or FullSpeed
    // Plugged into whatever machine is started next, if it can take it.
    std::atomic<Synth> synth{Synth::None};
    static bool canFit(Synth s, Model m);
    std::atomic<float> volume{0.7f};
    std::atomic<float> musicLevel[2] = {};  // how loud the synthesiser is just now, left and right, 0 to 1
    std::atomic<bool> hurrying{false};      // running flat out just now, by choice or for a tape or paste

private:
    void loop();
    std::unique_ptr<Machine> build(Model m, Synth s, std::vector<std::string> &missing);
    void grabFrame();
    void flushDiscs(bool force);

    std::string support;
    std::mutex lock;
    std::unique_ptr<Machine> machine;
    uint64_t seenFrames = 0;

    std::mutex frameLock;
    std::vector<uint32_t> frame;
    Screen::Area frameArea;
    bool fresh = false;
    std::string error;

    // Stereo frames. Single producer, single consumer.
    static constexpr unsigned Ring = 1 << 14;
    std::vector<float> ring = std::vector<float>(Ring * 2);
    std::atomic<unsigned> head{0}, tail{0};
    float last[2] = {};
    bool primed = false;

    std::atomic<bool> quit{false};
    std::thread thread;
};
