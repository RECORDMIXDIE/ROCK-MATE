# ROCK-MATE — shell and editor notes

UX designer (shell, editor and macOS release route), 15 Dec 2026, for the lead engineer. ROCK-MATE 0.1.0, RECORDMIXDIE.
Contract: `engine/EngineAPI.h` **rev. 3**. Engine in this tree: the **STUB** (`engine/ENGINE_SOURCE.txt`), which is not
the instrument's sound. Numbers marked "measured" were produced on the Linux team machine by the programs named; nothing
in this file has been compiled, loaded or installed on a Mac (the workflow does that: `RELEASE.md`).

Contents: 1 what exists · 2 identity · 3 the engine and how to swap it · 4 buses · 5 parameters and host behaviour ·
6 threads · 7 state · 8 presets · 9 the editor · 10 deviations from the mockups · 11 tests and evidence · 12 building ·
13 contract change requests · 14 open risks.

## 1. What exists

| Path | What |
|---|---|
| `CMakeLists.txt` | JUCE 8.0.8, C++17, VST3 instrument `ROCK-MATE`, Universal `arm64;x86_64`, macOS 11.0; tests |
| `engine/` | `EngineAPI.h` (the lead's contract, unchanged), `RmParams.cpp` (the engine's parameter table, voices, ROM), `ENGINE_SOURCE.txt` (kind + SHA-256 of every engine file) |
| `dsp/` | the engine's sources as assembled (now `StubEngine.cpp`) |
| `engine-stub/` | the stub kept permanently: `StubEngine.cpp`, `RmParams.cpp` |
| `plugin/` | the shell: `PluginProcessor` (AudioProcessor), `RmParameter` (host parameter), `ParamSpec` (shell view of the table), `Patterns` (USER bank, matrix rule, MIDI clip writer), `MidiMap`, `StateCodec`, `PresetModel`, `PresetStore`, `SpscQueue`, `Identity.h` |
| `editor/` | `PluginEditor` (window, scale, views, timer), `Faceplate` (PANEL), `InsideView`, `Notation` (stave renderer), `Controls` (knobs, switches, text buttons), `Menus` (preset bar, OS, bypass, overlay menus, typed entry), `Fonts`, `Theme.h`, `Model.h`, `editor.cmake` |
| `resources/fonts/` | eleven static Archivo instances (`tools/make_font_instances.py`), IBM Plex Mono Regular (unmodified); `licences/OFL-archivo.txt`, `OFL-ibmplexmono.txt` (shipped in `Contents/Resources`) |
| `tests/` | `shell_tests.cpp` (no JUCE), `wrapper_tests.cpp` (the real processor and editor; `--snapshots`) |
| `tools/` | `make_font_instances.py`, `render_mockup.py` + `mockup_shim.js` (renders the approved mockups in headless Chrome with the plugin's fonts, writes element boxes as JSON), `compare_snapshots.py`, `check_route.sh` |
| `scripts/` | `assemble_from_workspace.sh`, `make_installer_macos.sh`, `verify_install_macos.sh`, `pkg/preinstall`, `pkg/postinstall` |
| `.github/workflows/macos-installer.yml` | the release route on `macos-15-intel` (`RELEASE.md`); the runner probe is deleted |
| `docs/` | this file, `RELEASE.md`, `MIDI.md`, `UX_CONTROLS.md`, `snapshots/` (+ `mockup_reference/`) |

## 2. Identity

| Item | Value | Where |
|---|---|---|
| Product (host, bundle, binary, panel) | `ROCK-MATE`; `ROCK-MATE.vst3`, `Contents/MacOS/ROCK-MATE` (Linux `Contents/x86_64-linux/ROCK-MATE.so`) | `PRODUCT_NAME` |
| Vendor | `RECORDMIXDIE` | `COMPANY_NAME` |
| Version | 0.1.0 | `project(ROCKMATE VERSION 0.1.0)` |
| Bundle ID / package ID | `com.recordmixdie.rockmate` / `com.recordmixdie.rockmate.vst3.pkg` | CMake / installer |
| Manufacturer code | `Rmdx` (the catalogue's, as JIVA) | `PLUGIN_MANUFACTURER_CODE` |
| Plugin code | `Rkmt` (new; not JIVA's `Jiva`) | `PLUGIN_CODE` |
| VST3 category | `Instrument|Drum` (`IS_SYNTH`, `NEEDS_MIDI_INPUT`) | measured in the Linux bundle's `moduleinfo.json`: Sub Categories Instrument, Drum; Vendor RECORDMIXDIE; Name ROCK-MATE |
| VST3 class IDs | processor `ABCDEF019182FAEB526D6478526B6D74`, controller `ABCDEF011234ABCD526D6478526B6D74` | derived by JUCE from the two codes |
| Host parameter IDs | the table's ids: `rhythm bank run clock tempo volume solo solo_rate trim_gain trim_noise trim_bdvol trim_bdlen trim_bdpit trim_hhvol trim_teqk supply battery direct_mode velocity os_play os_render bypass`, version hint 1 | `RmParameter.h` |

Never change the two codes or the parameter ids after a release (sessions find the plugin and its automation by them).
The ids come from the engine's table: the reference engine's `RmParams.cpp` must keep them (contract request 4).

## 3. The engine and how to swap it

The stub (`engine-stub/`) implements rev. 3 at the interface level: the parameter table with plain / normalized / text /
typed entry; voices BD SD HH TOM (TOM `assumedIdentity`); the PANEL-READ ROM (lead's transcription; F = 12 steps, 3 per
beat); the fill SD + BD; a sequencer in HOST SYNC (step = floor(ppq x stepsPerBeat), sample-accurate edges) and FREE
(the TEMPO law of research S3/S4 placeholder, TEQK span, supply sag, unit tolerance); RUN, START restart, SOLO (parameter
OR MIDI) with SOLO RATE counted from the press and running the clock while stopped; ROM/USER banks; USER patterns staged
lock-free; triggers; the display seqlock; main = the mono sum through a tanh "stage" on both channels; four direct outs
(CLEAN or through the stage); bypass = 10 ms fade with the counter running. Its sound is deliberately trivial blips.

Swapping in the algo engineer's engine (nothing else changes):
```sh
RM_ENGINE_ROOT=/home/claude/rockmate-work scripts/assemble_from_workspace.sh          # kind REFERENCE (dsp/ + engine/RmParams.cpp or dsp/RmParams.cpp)
RM_ENGINE_ROOT=/home/claude/rockmate-work/cpu scripts/assemble_from_workspace.sh      # kind OPTIMISED
scripts/assemble_from_workspace.sh                                                     # back to the STUB
```
It mirrors the engine's `.cpp/.h` into `dsp/`, puts the table into `engine/RmParams.cpp`, checks that an engine copy of
`EngineAPI.h` equals the contract, and rewrites `engine/ENGINE_SOURCE.txt` (kind, origin, SHA-256 per file; the workflow
verifies the hashes and names the package after the kind). The engine's files are compiled `-O2 -ffp-contract=off` with
the engine warning set (as JIVA); the workflow checks the flag in `compile_commands.json`.

## 4. Buses (and Ableton Live)

`Main` stereo (enabled) + `BD`, `SD`, `HH`, `TOM` stereo (disabled by default), names from `voiceInfo(v).busName`.
`isBusesLayoutSupported`: no input; main exactly stereo; each aux stereo or disabled. When no aux is enabled the engine
gets `direct = nullptr`; when some are, the disabled ones write into preallocated scratch. Live: VST3 instruments with
default-off aux buses show one stereo output on the instrument track; another track's "Audio From" lists the plugin's
outputs and enabling one activates that bus (JUCE forum reports of this layout working in Live, and Live activating
buses on routing). **Not verified in Live by anyone on the team** (no DAW here); the bus behaviour itself is tested
(enable / disable / layouts, `rm_wrapper_tests`; pluginval's bus tests).

## 5. Parameters and host behaviour

- 22 host parameters in contract order, all automatable; the value text and typed entry are the engine table's
  (`RmParameter`, `ParamSpec`). Discrete parameters snap. `getBypassParameter()` = BYPASS: the panel's and the host's
  bypass are one switch. `processBlockBypassed` (never called by JUCE's VST3 wrapper when a bypass parameter exists)
  forces the engine's bypass for that block without touching the parameter.
- Changed parameters are pushed to the engine at the start of each block (`setParam`, plain value).
- `getTailLengthSeconds()` = +infinity (FREE mode sounds with no input); latency = `engine.latencySamples()`, re-reported
  by the message-thread timer when it changes (an OS change).
- `releaseResources()` and `reset()` do nothing to the engine (a transport stop must not restart the counter; HOST
  SYNC follows ppq anyway); `prepareToPlay` prepares the engine only on the first call, a new rate or a larger block.
- Host info per block: playing, bpm, ppq, bar start, time signature, `isNonRealtime()`. A block longer than the prepared
  size is processed in prepared-size pieces with the events split and ppq advanced.

## 6. Threads

The engine is called from the audio thread only (and from `prepareToPlay`). The message thread hands over: parameter
values (the parameters' atomics), the MIDI map (four atomics), the learn request (atomic), the unit seed (atomic; applied
by the audio thread at the next block, see contract request 2), pad hits and START restarts (a 256-slot SPSC queue),
USER patterns (`Engine::stageUserPatterns`, the engine's own lock-free staging). `processBlock` allocates, locks and logs
nothing (measured: 0 allocations over every test render, all block sizes, with a counting `operator new`). The editor
never calls the engine: it reads the parameters' atomics and the display seqlock.

MIDI-driven parameter changes (rhythm select, START/STOP note) store the value from the audio thread without notifying;
the processor's 20 Hz timer then calls `setValueNotifyingHost` on the message thread.

## 7. State (master ST01-ST03)

UTF-8 text, header `ROCKMATESTATE 1`, then `key=value` lines:

```
param.<id>=<8 hex: the bits of the normalised float>      every parameter except SOLO   (+ param.<id>.text for people)
user.<A..F>.length=16 / .spb=4 / .<BD|SD|HH|TOM>=<8 hex hit bits> / .<voice>.level=<64 hex, only if any level>
midi.<BD|SD|HH|TOM>=36                                     (+ .text "C1")
unit.seed=000001a1
ui.view=panel|inside        ui.scale=100                   (percent of 760 x 760, 79..150)
preset.kind=default|user|stock   preset.name=...           preset.param.<id>=...  (for the unsaved mark)
```

Unknown keys ignored, missing keys keep defaults, damaged lines skipped, out-of-range values refused, a foreign text
changes nothing; save -> load -> save is byte-identical (tested). Not saved: SOLO held, the counter position, sounding
voices (a reopened session starts at step 1, ST04). An explicit OS RENDER choice is kept (OS03, tested).

## 8. Presets (PS01-PS03, MN01-MN04)

One bar, one menu: Default first; USER (A-Z, or "NONE SAVED YET / SAVE WITH THE DISK ICON"); STOCK. Arrows walk that order
and wrap. A preset holds every parameter except RUN, CLOCK, SOLO, OS PLAY, OS RENDER and BYPASS (the transport and
the session's quality choices are not a sound); a USER preset also holds the six USER patterns and the unit seed. Default
and STOCK never touch the patterns or the unit. The floppy opens a name field in the box (pre-filled: the current USER
name or "User n"); Return writes, reads back and compares, then shows SAVED (floppy inverted) for 1.6 s, or the reason
in red ("NOT SAVED: EMPTY NAME / NO FOLDER / WRITE FAILED / READ-BACK"). A user preset may share a stock name; both stay.
Files: `~/Library/Application Support/RECORDMIXDIE/ROCK-MATE/Presets/<name>.rockmatepreset` (Linux `~/.config/...`);
the per-user interface size in `.../ROCK-MATE/Settings.txt`.

STOCK (from the real controls only; plain names; **values are the stub's laws and must be re-listened to with the
reference engine**): Fresh Battery (D, BATTERY 100 %), Tired Battery (F, slower, BATTERY 18 %), Low Bass Drum (B, BD PIT
22 %, BD LEN 70 %, BD VOL 62 %), Short Bass Drum (C, BD LEN 18 %, BD PIT 68 %), More Noise (E, NOISE 74 %, GAIN 66 %, HH
VOL 70 %), Direct Outs via Amp (A, VIA OUTPUT STAGE, VELOCITY on).

### The matrix rule and RESET TO ROM (lead decision, 15 Dec 2026)

USER slots start as copies of ROM. A diode click on the USER bank edits USER. On the ROM bank: if USER <letter> still
equals ROM <letter>, the ROM pattern is copied, the edit applied there and the bank switched to USER (the approved
behaviour); if USER <letter> already differs, the click is NOT applied, the bank switches to USER so the artist sees the
edits, and the strip under the matrix says "USER D HOLDS YOUR EDITS — SHOWN" for 3.5 s. With USER shown and edited, the
strip offers "RESET D TO ROM" (right end; right-click on the band arms it too): the first click arms it ("CLICK AGAIN TO
RESET D", red, 3 s), the second resets, then "USER D RESET TO ROM · UNDO" restores the previous pattern for 8 s (the
processor keeps the undo until a newer edit of that letter, a preset or a session load). No edit while SOLO is held
(the panel's SOLO or the MIDI SOLO note).

## 9. The editor

- **Two views** in one window: PANEL (`Faceplate.dc.html`, PANEL V2) and INSIDE THE TIN (`Inside.dc.html` + research
  changes). The view is saved with the session.
- **Coordinates**: the 760 x 760 artboard; every element is a component positioned in the mockups' own "inner" space
  (the artboard minus the 6 pt border), so the mockups' numbers are used verbatim. The window scales the whole tree with
  one transform: 600-1140 px, 1:1 fixed (JUCE constrainer), size remembered per user and per session, written once a
  resize has settled (400 ms).
- **Layers and repaint (PF03)**: `FaceStatic` / `InsideStatic` (everything that never changes) are siblings of the live
  controls and buffered to images, so live repaints never invalidate them. One 60 Hz editor timer polls a `UiModel`
  (parameters, display snapshot, patterns, preset name, MIDI map, seed) and each control repaints only when what it shows
  changed (the matrix repaints just the old and new step columns; pads repaint when their quantised glow changes; the
  RHYTHM pointer animates with its own short timer). Closed editor = no display work.
- **Fonts**: Archivo static instances at the mockups' (width, weight) pairs, placed as CSS places a line (line box
  ascent+descent, letter-spacing after every glyph); IBM Plex Mono unmodified (its OHM SIGN is drawn for the table's
  Greek omega). Measured against Chrome's render of the mockups (`tools/render_mockup.py`).
- **Notation** (`Notation.cpp`): a port of the mockup's `notate()` with the generalisation the lead asked for (`UX_CONTROLS.md`).
- **Menus** extend their box (one outline; same face, size, capitals, tracking), current choice red with a red tick,
  hover/keyboard focus highlighted, Escape / outside click / the box again dismiss, scroll when long.
- **Keyboard**: every control takes focus (dashed red focus ring); gestures in `UX_CONTROLS.md`.

## 10. Deviations from the approved mockups, and why

| Where | Mockup | Built | Why |
|---|---|---|---|
| PANEL default state | FREE selected, TEMPO 55 % | HOST SYNC, TEMPO 47 % | the contract's defaults (`kClock` 0, the table's TEMPO default) |
| TEMPO / SW·VOL values | none shown | a small value readout under the knob while hovered or dragged | UI04 asks for actual values; shown only transiently so the approved look is unchanged |
| Preset box caret | "▾" glyph (a browser fallback font) | a drawn triangle | Archivo has no U+25BE |
| Resize grip | none | three engraved lines on the bottom-right border | JUCE's resizer; styled to belong to the tin |
| INSIDE: voice 4 | VOICE 4 / V4 | TOM * with the footnote "* TOM: identity inferred from the panel notation; circuit assumed (tuned LC voice)"; buses / chain "TOM" | rev. 2 / lead |
| INSIDE: trimmer captions, OUTPUT box | draft captions, "sum · transformer?" | the lead's captions; "shared amp · 9 V" | research changes |
| INSIDE: value text | "5.0k / 10.0k" | "5.0k / 10k" | the engine table's format (contract example) |
| INSIDE: OVERSAMPLING | three pairs | the same three pairs; a non-matching pair set in the OS menu highlights none | OS01 independent selections live in the header's OS menu |
| Bass clef dots | drawn as 0.1-pt butt-capped strokes (practically invisible in the render) | two 2.2-pt dots | a bass clef has its dots; the mockup's intent, rendered |
| TEMPO value while hovered | — | "HOST 120.0" in HOST SYNC, the modelled BPM in FREE | as the brief asks for the TEMPO readout |
| No PROVISIONAL tag | (brief draft) | none | rev. 2: ROM patterns are PANEL-READ (`romPatternsAreProvisional()` false) |

## 11. Tests and evidence (Linux, measured 15 Dec 2026, STUB engine)

| Run | Result |
|---|---|
| Silence and onsets in the tests | thresholds, so an engine with a physical idle floor passes: silent = peak at or below -90 dBFS, onset = first sample above -60 dBFS (within 1 ms of the note); bypass after its fade stays EXACT zero; the bit-identity checks (block size, L = R, shell = direct engine) stay exact and assume a deterministic engine |
| `rm_shell_tests` (no JUCE): table round trips and texts, defaults (OS 1x/1x), session/preset subsets, ROM = the lead's table, matrix rule, MIDI map, note names, session and preset text (round trip, damaged / foreign), menu order and navigation, STOCK distinctness, the DRAG MIDI file parsed back | **895 checks, 0 failed** |
| `rm_wrapper_tests` (real processor and editor, xvfb): identity, buses and layouts; 22 parameters; SYNC steps on the 16th grid to the sample at block sizes 512, 509, 64, 2048 (BD of step 7 at sample 36000, step 9 at 48000); bit-identical output for 512- vs 509-sample blocks on all 10 channels; the shell's output = a directly driven engine's; zero allocations in `processBlock`; MIDI offsets (C1 at sample 100: the BD direct out is silent before it, onset above -60 dBFS within 1 ms; the stub's is at 101), rhythm select, SOLO, START/STOP, learn, velocity; matrix edit reaches the engine (BD at step 2 = sample 6000); bypass to exact silence, no click, counter running; the matrix rule (ROM click copies an unedited letter, shows USER when it holds edits) and RESET TO ROM with confirmation and UNDO, through the processor and through the panel; `processBlockBypassed`; state round trip and repeated recall; presets on disk; DRAG MIDI file; the editor's size, aspect, every control kind with its gestures, menus (open, extend the box, Escape, outside click, keyboard), typed entry, save from the floppy | **275 checks, 0 failed** with `--snapshots` (257 without) |
| pluginval 1.0.4 (Tracktion's Linux release binary), `--validate-in-process`, on the built Linux `ROCK-MATE.vst3`, xvfb | **SUCCESS at strictness 8 and at strictness 10** (25 test groups each, exit 0). One earlier run (strictness 8, with JUCE's generic editor in place of the panel) printed SUCCESS and then crashed in pluginval's own Linux run loop at exit (backtrace inside the pluginval binary, after the plugin was unloaded); it did not recur with the panel. |
| Snapshots `docs/snapshots/*_100.png`, `*_200.png` | panel default (playing, step 7), SOLO held, USER D edited, USER edits shown after a ROM click (notice + RESET D TO ROM), F (triplets, 12 columns), preset menu open, OS menu open, bypassed, inside view |
| Comparison with the mockups | `tools/compare_snapshots.py`: the panel default against Chrome's render of `Faceplate.dc.html` at the same step: 1.05 % of pixels differ by more than 40/255, all at anti-aliased edges, the knob values the two defaults set differently, and the CLOCK segment (state difference) |

Not tested here: macOS (CoreGraphics text, HiDPI, the window), Ableton Live (scan, buses, DRAG MIDI drop, automation),
the arm64 slice, sound (the stub).

## 12. Building (Linux team machine)

```sh
git clone --depth 1 --branch 8.0.8 https://github.com/juce-framework/JUCE vendor/JUCE    # or RM_JUCE_DIR=/path; default ../vendor/JUCE
CC=clang CXX=clang++ CXXFLAGS="-DJUCE_USE_XRANDR=0 -DJUCE_USE_XINERAMA=0 -DJUCE_USE_XCURSOR=0" \
  cmake -S . -B ../build-rm -G Ninja -DCMAKE_BUILD_TYPE=Release -DRM_LTO=OFF
cmake --build ../build-rm --target RockMate_VST3 rm_shell_tests rm_wrapper_tests --parallel 2
../build-rm/rm_shell_tests
xvfb-run -a -s "-screen 0 2560x1600x24" ../build-rm/rm_wrapper_tests_artefacts/Release/rm_wrapper_tests --snapshots docs/snapshots
xvfb-run -a pluginval --strictness-level 8 --validate-in-process --validate ../build-rm/RockMate_artefacts/Release/VST3/ROCK-MATE.vst3
tools/check_route.sh                       # bash -n / sh -n / shellcheck / actionlint / YAML / executable bits in git
python3 -I tools/render_mockup.py <ux/canvas/project> <Archivo[wdth,wght].ttf> resources/fonts/IBMPlexMono-Regular.ttf <out>
python3 -I tools/compare_snapshots.py docs/snapshots <out>
```
The machine has no XRandR/Xinerama/Xcursor/ALSA headers; the defines go in CXXFLAGS for the first configure (JUCE's
juceaide). Build trees stay outside the repository or under `build*/` (ignored).

## 13. Contract change requests (for the lead)

1. **Start/stop at a sample.** RUN is a parameter (block-rate); a MIDI START/STOP note is sample-accurate only for the
   restart (`kEvRestart`). Proposal: `kEvStart` / `kEvStop` events (the shell already knows the offset), or define that
   `kEvRestart` in a block where RUN turned on means "silent until this offset" (what the stub does).
2. **`setUnitSeed` thread rule.** It is "not real-time"; the shell must call it while audio may be running (NEW UNIT, a
   USER preset). The shell calls it from the audio thread at the next block start, which is safe only if it does not
   allocate. Proposal: make it real-time safe, or add `stageUnitSeed` like `stageUserPatterns`.
3. **TEMPO text depends on state.** `plainToText(kTempo)` cannot know TEQK, the supply or the unit, so the host's TEMPO
   text is the nominal law; the panel shows `DisplaySnapshot.freeBpm` instead. Proposal: document that the host text is
   nominal (9 V, TEQK mid), or add an engine-side text function with state.
4. **Parameter ids are frozen.** The reference engine's `RmParams.cpp` must keep the stub's ids (above) or tell the shell
   before 0.1.0 ships; sessions and automation bind to them.
5. **Display**: a `phase` (0..1 within the current step) would let the CLOCK lamp show the real clock half-period instead
   of the counter's ÷2 stage; optional.
6. **Accents**: the ROM accents are drawn from the rule in the transcription (the backbeat voice); if they ever become
   data (`Pattern.level`), the staff can read them directly.

## 14. Open risks

- The stub's sound is meaningless; the STOCK presets' values were chosen on the stub's laws.
- Live's handling of default-off aux buses and of the DRAG MIDI drop is unverified (no DAW).
- The panel has no beat lamp (PANEL V2 has none); the selected stave's playhead and the matrix column carry the beat.
- macOS-only paths (CoreGraphics text metrics, the resizer in Live's window, HiDPI) are first exercised by the workflow's
  snapshots; review `logs/snapshots/` from the first run (MN04).
