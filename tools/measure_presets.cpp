// ROCK-MATE tools: measures what the STOCK presets (and Default) do to the engine actually assembled in dsp/, through the
// engine API only (no JUCE), so each preset can be checked against its name. Also sweeps the trimmers and the battery.
//
//   clang++ -std=c++17 -O2 -ffp-contract=off -Iengine -Idsp -Iplugin tools/measure_presets.cpp dsp/*.cpp engine/RmParams.cpp \
//       plugin/ParamSpec.cpp plugin/Patterns.cpp plugin/MidiMap.cpp plugin/StateCodec.cpp plugin/PresetModel.cpp -o /tmp/measure_presets
//   /tmp/measure_presets            (presets)        /tmp/measure_presets --sweep   (trimmer and battery sweeps)
//
// Per preset, with the transport stopped (FREE, RUN off) and the engine settled for 1 s at 48 kHz: the rail (display),
// the modelled FREE tempo and the beat tempo of its rhythm; each voice struck once on its CLEAN direct out: peak (dBFS),
// RMS over the first 100 ms (dBFS), the bass drum's f0 (zero crossings 15..115 ms) and decay to -40 dB re its peak.
#include "EngineAPI.h"
#include "PresetModel.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace rm;

namespace {
constexpr double kSr = 48000.0;
constexpr int kBlock = 512;

struct Voice { double peakDb = -200, rmsDb = -200, f0 = 0, decayMs = 0; };
struct Result { double volts = 0, freeBpm = 0, beatBpm = 0; Voice v[4]; double mainPeakDb = -200; };

double db(double x) { return 20.0 * std::log10(std::max(1e-12, x)); }

void setAll(Engine& e, const float* norm)
{
    for (int id = 0; id < kNumParams; ++id) e.setParam(id, shell::normToPlain(id, double(norm[id])));
    e.setParam(kClock, 1.0);
    e.setParam(kRun, 0.0);
    e.setParam(kDirectMode, 0.0);
    e.setParam(kVelocity, 0.0);
}

void run(Engine& e, int samples, std::vector<float>* capture, int voiceCh, std::vector<float>* mainCap, const Event* ev, int nev)
{
    std::vector<float> m0(kBlock), m1(kBlock);
    std::vector<std::vector<float>> d(8, std::vector<float>(kBlock));
    float* mp[2] = { m0.data(), m1.data() };
    float* dp[8];
    for (int i = 0; i < 8; ++i) dp[i] = d[size_t(i)].data();
    HostInfo h;
    h.playing = false; h.ppqValid = false; h.bpm = 120.0;
    int done = 0;
    bool first = true;
    while (done < samples) {
        const int n = std::min(kBlock, samples - done);
        e.process(h, first ? ev : nullptr, first ? nev : 0, mp, dp, n);
        first = false;
        if (capture) capture->insert(capture->end(), d[size_t(2 * voiceCh)].begin(), d[size_t(2 * voiceCh)].begin() + n);
        if (mainCap) mainCap->insert(mainCap->end(), m0.begin(), m0.begin() + n);
        done += n;
    }
}

Result measure(const shell::PresetValues& pv, int rhythm)
{
    Result r;
    for (int v = 0; v < 4; ++v) {
        Engine e;
        setAll(e, pv.norm);
        e.setUnitSeed(shell::kDefaultSeed);
        e.prepare(kSr, kBlock);
        run(e, int(kSr), nullptr, 0, nullptr, nullptr, 0);                 // settle 1 s
        std::vector<float> cap, mainCap;
        const Event ev { 0, kEvTrigger, std::uint8_t(v), 1.0f };
        run(e, int(1.5 * kSr), &cap, v, &mainCap, &ev, 1);
        DisplaySnapshot d;
        e.readDisplay(d);
        r.volts = d.supplyVolts;
        r.freeBpm = d.freeBpm;
        const int spb = romPattern(rhythm).stepsPerBeat;
        r.beatBpm = d.freeBpm * 4.0 / spb;
        double pk = 0, ss = 0, mpk = 0;
        for (size_t i = 0; i < cap.size(); ++i) pk = std::max(pk, double(std::fabs(cap[i])));
        for (size_t i = 0; i < size_t(0.1 * kSr) && i < cap.size(); ++i) ss += double(cap[i]) * cap[i];
        for (float x : mainCap) mpk = std::max(mpk, double(std::fabs(x)));
        r.v[v].peakDb = db(pk);
        r.v[v].rmsDb = db(std::sqrt(ss / (0.1 * kSr)));
        r.mainPeakDb = std::max(r.mainPeakDb, db(mpk));
        if (v == 0) {
            int zc = 0, firstZ = -1, lastZ = -1;
            for (size_t i = size_t(0.015 * kSr); i < size_t(0.115 * kSr) && i + 1 < cap.size(); ++i)
                if ((cap[i] <= 0.f && cap[i + 1] > 0.f)) { if (firstZ < 0) firstZ = int(i); lastZ = int(i); ++zc; }
            r.v[0].f0 = (zc > 1) ? (zc - 1) * kSr / double(lastZ - firstZ) : 0.0;
            // decay: the last 5 ms window whose peak is above peak - 40 dB
            const double thr = pk * 0.01;
            int last = 0;
            for (size_t i = 0; i < cap.size(); ++i) if (std::fabs(cap[i]) > thr) last = int(i);
            r.v[0].decayMs = last * 1000.0 / kSr;
        }
    }
    return r;
}

void print(const char* name, const Result& r)
{
    std::printf("%-22s rail %5.2f V  clock %6.1f  beat %6.1f BPM | BD pk %6.1f f0 %5.1f Hz to-40dB %5.0f ms | SD pk %6.1f rms %6.1f | HH pk %6.1f rms %6.1f | TOM pk %6.1f | main pk %6.1f\n",
                name, r.volts, r.freeBpm, r.beatBpm, r.v[0].peakDb, r.v[0].f0, r.v[0].decayMs, r.v[1].peakDb, r.v[1].rmsDb,
                r.v[2].peakDb, r.v[2].rmsDb, r.v[3].peakDb, r.mainPeakDb);
}
} // namespace

int main(int argc, char** argv)
{
    if (argc > 1 && std::string(argv[1]) == "--sweep") {
        const int ids[] = { kTrimBdPit, kTrimBdLen, kTrimBdVol, kTrimNoise, kTrimGain, kTrimHhVol, kBattery, kTempo };
        for (int id : ids) {
            for (double x : { 0.0, 15.0, 30.0, 50.0, 70.0, 85.0, 100.0 }) {
                shell::PresetValues pv;
                pv.norm[id] = float(shell::plainToNorm(id, x));
                if (id == kBattery) pv.norm[kSupply] = float(shell::plainToNorm(kSupply, 1.0));
                char label[64];
                std::snprintf(label, sizeof(label), "%s %.0f", paramInfo(id).id, x);
                print(label, measure(pv, 3));
            }
        }
        return 0;
    }
    print("Default", measure(shell::PresetValues(), 3));
    for (int i = 0; i < shell::numStockPresets(); ++i) print(shell::stockPreset(i).name, measure(shell::stockPresetValues(i), shell::stockPreset(i).rhythm));
    return 0;
}
