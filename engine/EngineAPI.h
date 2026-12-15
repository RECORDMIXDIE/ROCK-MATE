// ROCK-MATE — engine interface contract. Lead engineer, rev. 5 (15 Dec 2026): adds latencySamplesForMode(bool) (offline
// renders report the render setting's latency at prepare). Events at offset t are applied before the step on sample t.
// Rev. 4 (15 Dec 2026): adds kEvStart / kEvStop (sample-accurate
// start and stop from the shell: START resets the counter to step 1 at that offset; STOP halts at that offset); setUnitSeed
// is real-time safe (called by the shell at block start; no allocation); DisplaySnapshot gains stepPhase; parameter ids,
// names, ranges and order are FROZEN as in the shell's engine-stub/RmParams.cpp (the reference engine must match them).
// Rev. 3 (15 Dec 2026): adds kSoloRate (held-SOLO repeat: quarter /
// eighth / sixteenth, default sixteenth = original); kTempo and kVolume run the USUAL way (user decision): plain 0 = SLOW /
// OFF, 100 = QUICK / MAX; the engine maps that mirrored rotation onto the physical pot (the original turns clockwise
// toward SLOW and toward OFF), so the law along the travel is the original's, mirrored.
// Rev. 2 (15 Dec 2026, after the panel staves were transcribed:
// research/PANEL_TRANSCRIPTION.md). Rev. 2 supersedes rev. 1 where they differ: voice 4 = TOM (staff position S3; circuit
// = H-LC hypothesis), ROM patterns PANEL-READ (not provisional), F = 12 steps / 3 per beat, SOLO = SD + BD gated by the
// clock while held (works while stopped), fill = SD+BD every step.
//
// (rev. 1 header follows)
// ROCK-MATE — engine interface contract. Lead engineer, rev. 1 (15 Dec 2026, after the research spec).
// Rev. 1 changes vs rev. 0: voice set fixed at BD, SD, HH, TONE (TONE = the fourth voice, built on the research spec's
// hypothesis H-LC: an LC ringing voice using the board's transformer as its inductor; ASSUMED, labelled as such in the
// UI and docs); ROM patterns are 16 steps (S1); SOLO = SD+HH on every 16th while held, BD keeps the pattern, the counter
// is not reset (S18, user decision 16ths); START resets the counter to step 1 (S19, assumed); one mono AMP output (main
// bus carries it on both channels); kTrimTeqk = tempo-range calibration trim (S3).
// RECORDMIXDIE. The algo engineer implements this in dsp/ (namespace rm, C++17, no JUCE; no allocation, locks or system
// calls inside process()). The plugin shell and the editor build against exactly this header. Any change needs the
// lead's agreement; items marked [R] may change when the research spec fixes the voice set and the pattern format.
// Product meaning of every item: BRIEF.md (Gate 0 decisions) and research/RESEARCH_SPEC.md.
#pragma once
#include <atomic>
#include <cstdint>

namespace rm {

// ---------------------------------------------------------------------------------------------------------------------
// Voices [R]. The machine's own voices, in panel order (top row of the diode matrix first). kNumVoices is fixed per
// build; the shell and the editor read names and default MIDI notes from voiceInfo() and never assume a count.
constexpr int kMaxVoices = 6;
int numVoices();                                   // 4: BD, SD, HH, TOM
struct VoiceInfo {
    const char* id;          // stable: "BD", "SD", "HH", ... (state, bus names)
    const char* panelName;   // "BASS", "SNARE", "HI-HAT", ...
    const char* busName;     // host-visible direct-out bus name, e.g. "BD"
    int defaultMidiNote;     // BD 36 (C1), SD 38 (D1), HH 42 (F#1), TOM 41 (F1)
    bool assumedIdentity;    // true for TOM: identity inferred from panel notation, circuit = H-LC hypothesis
};
const VoiceInfo& voiceInfo(int v);

// ---------------------------------------------------------------------------------------------------------------------
// Patterns [R]. ROM = the six original rhythms A..F and the SOLO fill, as decoded from the P48B diode matrix (research
// spec). USER = six editable copies the artist owns (saved in plugin state and presets). A step is one count of the
// machine's counter.
constexpr int kNumRhythms = 6;                      // A..F
constexpr int kMaxSteps = 32;
struct Pattern {
    std::uint8_t length = 16;                       // steps per cycle (ROM: always 16, the 4-stage counter, S1;
                                                    // USER patterns may use 1..kMaxSteps as an extension)
    std::uint8_t stepsPerBeat = 4;                  // 4 for straight 16ths, 3 for triplet/12-8 feels, 2 for 8ths
    std::uint32_t hits[kMaxVoices] = {};            // bit s set = voice sounds on step s
    std::uint8_t level[kMaxVoices][kMaxSteps] = {}; // [R] 0 = matrix default strength; reserved for accents if the
                                                    // matrix has more than one resistor value per row (spec decides)
};
const char* rhythmName(int r);                      // "SWING TROT", "DOWN BEAT", "JAZZ ROCK", "ROCK BEAT", "FOUR BEAT", "SLOW BALLAD"
const Pattern& romPattern(int r);                   // r = 0..5
const Pattern& fillPattern();                       // what SOLO adds while held: SD + BD on every clock step (rev 2)
bool romPatternsAreProvisional();                   // rev 2: false (patterns transcribed from the faceplate staves)

// ---------------------------------------------------------------------------------------------------------------------
// Parameters (host order = this order). Plain ranges, defaults, steps and text: engine/RmParams.cpp (single source).
enum ParamId : int {
    kRhythm = 0,   // choice 0..5 = A..F. Default 3 (D, ROCK BEAT).
    kBank,         // choice 0 ROM, 1 USER. Default 0.
    kRun,          // bool START/STOP. Default 1. SYNC: plays while the host transport plays and RUN is on.
                   // FREE: plays while RUN is on, whatever the host does.
    kClock,        // choice 0 HOST SYNC, 1 FREE. Default 0.
    kTempo,        // 0..100 % TEMPO pot rotation (FREE clock). Text = the modelled tempo in BPM at the current supply.
    kVolume,       // 0..100 % VOLUME pot rotation, through the modelled pot law. Text in dB re the 100 % output.
    kSolo,         // bool, momentary from the panel's SOLO button (and its MIDI note): the fill plays while 1.
    kSoloRate,     // [rev 3] choice 0 QUARTER, 1 EIGHTH, 2 SIXTEENTH (default 2 = the original: one hit per clock).
                   // Extension: a held SOLO fires SD+BD every 4 / 2 / 1 clock steps, counted from the press.
    kTrimGain, kTrimNoise, kTrimBdVol, kTrimBdLen, kTrimBdPit, kTrimHhVol, kTrimTeqk,   // [R] P48B factory trimmers,
                   // 0..100 % wiper position; defaults = the research spec's factory estimate. Text shows the wiper's
                   // resistance, e.g. "5.1k / 10k".
    kSupply,       // choice 0 9V ADAPTER (reference), 1 BATTERY. Default 0.
    kBattery,      // 0..100 % charge, used when kSupply = BATTERY. Default 85. Text in volts, e.g. "8.62 V".
    kDirectMode,   // choice 0 CLEAN VOICE, 1 VIA OUTPUT STAGE. Default 0. Main out always = shared output stage.
    kVelocity,     // choice 0 FIXED (ORIGINAL), 1 VELOCITY. Default 0. Applies to MIDI/pad triggers only.
    kOsPlay,       // choice 0 1x, 1 2x, 2 4x. Default 0 (master OS02).
    kOsRender,     // choice 0 1x, 1 2x, 2 4x, 3 8x. Default 0.
    kBypass,       // bool in-interface bypass (GN01): click-free fade to silence; sequencer keeps its place.
    kNumParams
};
struct ParamInfo {
    const char* id;          // stable string id: "rhythm", "tempo", "trim_bdpit", ...
    const char* name;        // host/panel name: "RHYTHM", "TEMPO", "BD PIT", ...
    double minPlain, maxPlain, defaultPlain;
    int numSteps;            // 0 continuous, else number of discrete values
};
const ParamInfo& paramInfo(int id);
double normalizedToPlain(int id, double n);
double plainToNormalized(int id, double plain);
int  plainToText(int id, double plain, char* buf, int bufSize);
bool textToPlain(int id, const char* text, double& plainOut);

// ---------------------------------------------------------------------------------------------------------------------
// Per-block input from the shell.
struct HostInfo {
    bool   playing = false;
    bool   ppqValid = false;
    double ppqAtBlockStart = 0.0;   // quarter notes at sample 0 of this block
    double bpm = 120.0;
    double barStartPpq = 0.0;       // ppq of the bar containing sample 0 (for bar-aligned pattern starts)
    int    timeSigNum = 4, timeSigDen = 4;
    bool   nonRealtime = false;     // offline render: the engine uses kOsRender instead of kOsPlay
};
enum EventType : std::uint8_t {
    kEvTrigger = 0,      // voice = index, value = velocity 0..1 (ignored when kVelocity = FIXED): one strike of the
                         // voice through the same trigger path the matrix drives
    kEvSoloOn, kEvSoloOff,           // MIDI SOLO note held / released (OR-ed with kSolo)
    kEvSelectRhythm,     // voice = rhythm index 0..5 (from the MIDI select notes); the shell also updates kRhythm
    kEvRestart,          // start the pattern from step 0 at this offset (FREE mode START, MIDI start note)
    kEvStart,            // [rev 4] RUN turns on at this offset: counter to step 1 here, silent before it in this block
    kEvStop              // [rev 4] RUN turns off at this offset
};
struct Event { int offset; EventType type; std::uint8_t voice; float value; };

// ---------------------------------------------------------------------------------------------------------------------
// Display feed (master UI06: truthful). Published once per process() call through a seqlock; the editor polls at 60 Hz.
struct DisplaySnapshot {
    std::uint32_t seq = 0;          // seqlock counter (odd while writing)
    int    step = 0;                // current counter step of the pattern in force
    float  stepPhase = 0.f;         // [rev 4] 0..1 position within the current step
    int    length = 16, stepsPerBeat = 4;
    int    rhythm = 3, bank = 0;    // what is playing (solo overrides: soloActive)
    bool   soloActive = false, running = false, bypassed = false;
    std::uint64_t sampleClock = 0;  // samples processed since prepare()
    std::uint64_t lastHit[kMaxVoices] = {};   // sampleClock at each voice's last trigger (pads and matrix rows flash)
    float  envelope[kMaxVoices] = {};         // each voice's current output envelope, 0..1 (pads glow with the decay)
    float  freeBpm = 0.f;           // the modelled free-running tempo now (supply and tolerance included)
    float  supplyVolts = 9.f;       // the modelled rail
    float  outPeakDb = -120.f;      // main out, sample peak over the block
};
struct DisplayChannel {
    DisplaySnapshot buf;
    // writer: seq odd -> write -> seq even (release). reader: copy, retry if seq odd or changed.
};

// ---------------------------------------------------------------------------------------------------------------------
class Engine {
public:
    Engine();
    ~Engine();
    void prepare(double sampleRate, int maxBlock);   // allocates; not real-time
    void reset();                                    // clears voices, tails and the counter; keeps parameters
    void setParam(int id, double plain);             // audio thread, before process(); smoothed inside where audible
    void setUnitSeed(std::uint32_t seed);            // [rev 4] component tolerances ("UNIT №"); real-time safe (no allocation)
    // USER patterns: called on the message thread; picked up by the audio thread at the next block (SPSC, lock-free).
    void stageUserPatterns(const Pattern (&user)[kNumRhythms]);
    // main: 2 channels (the machine is mono: both carry the same signal unless the spec says otherwise).
    // direct: numVoices() buffers of 2 channels each, direct[2*v + c]; nullptr = the host disabled the aux buses.
    void process(const HostInfo& host, const Event* events, int numEvents,
                 float* const* main, float* const* direct, int numSamples);
    int  latencySamples() const;                     // oversampling filters' group delay at the current setting
    int  latencySamplesForMode(bool nonRealtime) const; // [rev 5] latency of the OS setting used in that mode (kOsRender
                                                     // when nonRealtime, else kOsPlay); valid after prepare(); RT-safe
    double tailSeconds() const;
    void readDisplay(DisplaySnapshot& out) const;    // message thread
private:
    struct Impl; Impl* impl;
};

} // namespace rm
