// ROCK-MATE (RECORDMIXDIE): CPU measurement of the engine alone, through the contract (engine/EngineAPI.h). No JUCE.
// Information only: it never fails a build. On the macOS workflow it runs natively on the Intel runner, so its numbers
// describe THAT machine (printed in the log), not the artist's Mac.
//   rm_cpu_bench [seconds-of-audio-per-case]      (default 8)
// For each case: seconds of CPU (wall clock, single thread) per second of audio, and the worst single block as a
// percentage of that block's real-time deadline.
#include "EngineAPI.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace rm;

namespace {
struct Result { double cpuPerSec; double worstBlockPct; };

Result run(double sr, int block, int os, int rhythm, bool solo, bool directs, double seconds)
{
    Engine e;
    for (int id = 0; id < kNumParams; ++id) e.setParam(id, paramInfo(id).defaultPlain);
    e.setParam(kRhythm, rhythm);
    e.setParam(kClock, 0);          // HOST SYNC
    e.setParam(kRun, 1);
    e.setParam(kOsPlay, os);
    e.setParam(kSolo, solo ? 1 : 0);
    e.setUnitSeed(417u);
    e.prepare(sr, block);
    std::vector<float> buf(size_t(2 + 2 * kMaxVoices) * size_t(block), 0.f);
    float* main[2] = { buf.data(), buf.data() + block };
    float* direct[2 * kMaxVoices];
    for (int c = 0; c < 2 * kMaxVoices; ++c) direct[c] = buf.data() + size_t(2 + c) * size_t(block);
    const double bpm = 120.0;
    double ppq = 0.0;
    auto step = [&](void) {
        HostInfo h; h.playing = true; h.ppqValid = true; h.bpm = bpm; h.ppqAtBlockStart = ppq;
        h.barStartPpq = std::floor(ppq / 4.0) * 4.0;
        e.process(h, nullptr, 0, main, directs ? direct : nullptr, block);
        ppq += double(block) * bpm / 60.0 / sr;
    };
    const int warm = int(sr / block);                       // one second of warm-up
    for (int i = 0; i < warm; ++i) step();
    const int blocks = std::max(1, int(seconds * sr / block));
    const double deadline = double(block) / sr;
    double total = 0.0, worst = 0.0;
    for (int i = 0; i < blocks; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        step();
        const double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        total += dt; worst = std::max(worst, dt);
    }
    return { total / (double(blocks) * deadline), 100.0 * worst / deadline };
}
} // namespace

int main(int argc, char** argv)
{
    const double seconds = argc > 1 ? std::atof(argv[1]) : 8.0;
    std::printf("rm_cpu_bench: %g s of audio per case; one instance; SYNC 120 BPM, playing; unit 0417; defaults otherwise\n", seconds);
    std::printf("%-34s %8s %6s %4s %12s %14s\n", "case", "rate", "block", "OS", "cpu s/s", "worst block %");
    const double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 };
    const char* osName[] = { "1x", "2x", "4x" };
    for (double sr : rates)
        for (int os = 0; os < 3; ++os) {
            if (sr > 100000.0 && os > 1) continue;
            const Result r = run(sr, 512, os, 3, false, true, seconds);
            std::printf("%-34s %8.0f %6d %4s %12.4f %14.1f\n", "D ROCK BEAT, 4 direct outs", sr, 512, osName[os], r.cpuPerSec, r.worstBlockPct);
        }
    for (double sr : { 48000.0, 88200.0, 96000.0 }) {
        Result r = run(sr, 64, 0, 3, false, true, seconds);
        std::printf("%-34s %8.0f %6d %4s %12.4f %14.1f\n", "D ROCK BEAT, 4 direct outs", sr, 64, "1x", r.cpuPerSec, r.worstBlockPct);
        r = run(sr, 64, 0, 4, true, true, seconds);
        std::printf("%-34s %8.0f %6d %4s %12.4f %14.1f\n", "E FOUR BEAT + SOLO held (dense)", sr, 64, "1x", r.cpuPerSec, r.worstBlockPct);
        r = run(sr, 512, 0, 3, false, false, seconds);
        std::printf("%-34s %8.0f %6d %4s %12.4f %14.1f\n", "D ROCK BEAT, main out only", sr, 512, "1x", r.cpuPerSec, r.worstBlockPct);
    }
    return 0;
}
