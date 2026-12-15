# ROCK-MATE — shell and editor notes

UX designer (shell, editor and macOS release route), 15 Dec 2026, for the lead engineer. ROCK-MATE 0.1.0, RECORDMIXDIE.
Contract: `engine/EngineAPI.h` **rev. 4**. Engine in this tree since cfab5db: the CPU expert's **OPTIMISED** engine
(`engine/ENGINE_SOURCE.txt`); the stub stays in `engine-stub/`. Numbers marked "measured" were produced on the Linux team machine by the programs named; nothing
in this file has been compiled, loaded or installed on a Mac (the workflow does that: `RELEASE.md`).

Contents: 1 what exists · 2 identity · 3 the engine and how to swap it · 4 buses · 5 parameters and host behaviour ·
6 threads · 7 state · 8 presets · 9 the editor · 10 deviations from the mockups · 11 tests and evidence · 12 building ·
13 contract change requests · 14 open risks.

## 1. What exists

| Path | What |
|---|---|
| `CMakeLists.txt` | JUCE 8.0.8, C++17, VST3 instrument `ROCK-MATE`, Universal `arm64;x86_64`, macOS 11.0; tests |
| `engine/` | `EngineAPI.h` (the lead's contract, unchanged), `RmParams.cpp` (the engine's parameter table, voices, ROM), `ENGINE_SOURCE.txt` (kind + SHA-256 of every engine file) |
| `dsp/` | the engine's sources as assembled (now the OPTIMISED engine: `RmEngine.cpp`, `RmAnalog.h`, `RmMna.h`, `RmClock.h`, ...) |
| `engine-stub/` | the stub kept permanently: `StubEngine.cpp`, `RmParams.cpp` |
| `plugin/` | the shell: `PluginProcessor` (AudioProcessor), `RmParameter` (host parameter), `ParamSpec` (shell view of the table), `Patterns` (USER bank, matrix rule, MIDI clip writer), `MidiMap`, `StateCodec`, `PresetModel`, `PresetStore`, `SpscQueue`, `Identity.h` |
| `editor/` | `PluginEditor` (window, scale, views, timer), `Faceplate` (PANEL), `InsideView`, `Notation` (stave renderer), `Controls` (knobs, switches, text buttons), `Menus` (preset bar, OS, bypass, overlay menus, typed entry), `Fonts`, `Theme.h`, `Model.h`, `editor.cmake` |
| `resources/fonts/` | eleven static Archivo instances (`tools/make_font_instances.py`), IBM Plex Mono Regular (unmodified); `licences/OFL-archivo.txt`, `OFL-ibmplexmono.txt` (shipped in `Contents/Resources`) |
| `tests/` | `shell_tests.cpp` (no JUCE), `wrapper_tests.cpp` (the real processor and editor; `--snapshots`; `--stress N`; `--editor-cost`) |
| `tools/` | `make_font_instances.py`, `render_mockup.py` + `mockup_shim.js` (renders the approved mockups in headless Chrome with the plugin's fonts, writes element boxes as JSON), `compare_snapshots.py`, `check_route.sh`, `measure_presets.cpp` (measures the STOCK presets through the engine API), `pluginval_loop.sh` (N pluginval runs under gdb, keeps crash evidence) |
| `scripts/` | `assemble_from_workspace.sh`, `make_installer_macos.sh`, `verify_install_macos.sh`, `pkg/preinstall`, `pkg/postinstall` |
| `.github/workflows/macos-installer.yml` | the release route on `macos-15-intel` (`RELEASE.md`); the runner probe is deleted |
| `docs/` | this file, `RELEASE.md`, `MIDI.md`, `UX_CONTROLS.md`, `USER_NOTES.md` (for the delivery), `snapshots/` (+ `mockup_reference/`) |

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
- Changed parameters are pushed to the engine at the start of each block (`setParam`, plain value). Parameters and the
  unit go to the engine BEFORE `prepare()` (the engine settles its circuits for them there; lead, 0a61517).
- START/STOP (contract rev. 4): a MIDI START/STOP note becomes `kEvStart` / `kEvStop` at the note's own sample (the RUN
  parameter flips in the same block; the engine applies the flip at the event). The panel's button queues the event
  (offset 0 of the next block) BEFORE it changes RUN. Tested: a MIDI STOP after a hit in the same block keeps the hit and
  silences the next; a STOP 5 samples before a hit silences it; a MIDI START at an odd offset fires step 1 on that
  sample with silence before it; blocks of 77, 509, 512 and 1031 samples; the panel's START and STOP at the block start.
- `getTailLengthSeconds()` = +infinity (FREE mode sounds with no input); latency = `engine.latencySamples()`, re-reported
  by the message-thread timer when it changes (an OS change).
- `releaseResources()` and `reset()` do nothing to the engine (a transport stop must not restart the counter; HOST
  SYNC follows ppq anyway). `prepareToPlay` prepares the engine only on the first call and on a new sample rate, for
  blocks of up to max(host block, 4096): a host changing its buffer size (Live's preferences, an offline render) never
  restarts the sound or re-settles the circuits (review pass 2; tested: 512 -> 2048 -> 8192 -> 256 is bit-identical to
  512 throughout on all 10 channels, the counter's clock runs on, no allocation; a new rate does re-prepare; the test
  fails on the old rule).
- Host info per block: playing, bpm, ppq, bar start, time signature, `isNonRealtime()`. A block longer than the prepared
  size is processed in prepared-size pieces with the events split and ppq advanced.

## 6. Threads

The engine is called from the audio thread only (and from `prepareToPlay`). The message thread hands over: parameter
values (the parameters' atomics), the MIDI map (four atomics), the learn request (atomic), the unit seed (atomic; applied
by the audio thread at the next block: `setUnitSeed` is real-time safe from rev. 4), pad hits and the panel's START / STOP (a 256-slot SPSC queue),
USER patterns (`Engine::stageUserPatterns`, the engine's own lock-free staging). `processBlock` allocates, locks and logs
nothing (measured: 0 allocations over every test render, all block sizes, with a counting `operator new`). The editor
never calls the engine: it reads the parameters' atomics and the display seqlock.

MIDI-driven parameter changes (rhythm select, START/STOP note) store the value from the audio thread without notifying;
the processor's 20 Hz timer then calls `setValueNotifyingHost` on the message thread.

Lifetimes: the editor's timers stop in its destructor; the overlay's `callAsync` holds a `SafePointer`; the typefaces live
in a JUCE `DeletedAtShutdown` singleton (`Fonts`), released at JUCE's shutdown rather than by a C++ static destructor when
the module unloads (hygiene: the old function-local static did not trip ASan either). Checked by `rm_wrapper_tests --stress
N` built with ASan + UBSan + LeakSanitizer: an audio thread processes blocks with MIDI notes and START / STOP while the
editor is created twice per cycle (on and off the desktop), its menus, typed entry, views, matrix, RESET, DRAG MIDI file,
pads, new unit, state round trip and resize are used, and it is destroyed with the audio running.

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

STOCK, from the real controls only, plain names. **Checked against the OPTIMISED engine through its API**
(`tools/measure_presets.cpp`: transport stopped, FREE, settled 1 s at 48 kHz, each voice struck once on its CLEAN direct
out; 15 Dec 2026). TEMPO values are multiples of 100/1024 % (exact as the host's float) on the even law (TEMPO 0 = 68,
100 = 236 BPM at TEQK mid); VOLUME 75 % = the table's default.

| Preset | Sets | Measured (Default: 9.01 V, 120.0 BPM, BD 71.1 Hz / 266 ms to -40 dB / -19.2 dBFS, SD rms -34.0, HH pk -23.5 / rms -42.0, main -12.5 dBFS) |
|---|---|---|
| Fresh Battery | D, TEMPO 45.703125 %, SUPPLY BATTERY, charge 100 % | rail 8.80 V, 120.0 BPM |
| Tired Battery | F, TEMPO 0 % (slowest clock), BATTERY 25 % | rail 6.51 V; beat 91.4 BPM (clock 68.5, F's beat x 4/3); main -19.8 dBFS (-7.3 dB), BD decay 184 ms, SD rms -37.8 |
| Low Bass Drum | B, TEMPO 31.0546875 % (100 BPM), BD PIT 0, BD LEN 75, BD VOL 60 | BD f0 61.5 Hz (-13.5 %), 421 ms, -16.5 dBFS |
| Short Bass Drum | C, TEMPO 53.3203125 % (132 BPM), BD LEN 5, BD PIT 60, BD VOL 55 | BD 150 ms, f0 79.3 Hz |
| More Noise | E, TEMPO 58.10546875 % (140 BPM), NOISE 100, GAIN 85, HH VOL 60 | HH pk -19.5 / rms -38.4 (+4.0 / +3.6 dB), SD rms -32.9 (+1.1 dB) |
| Direct Outs via Amp | A, TEMPO 40.13671875 % (112 BPM), VIA OUTPUT STAGE, VELOCITY | 112.0 BPM; levels as Default |

What the sweeps showed (and the earlier stub-era values got wrong): the BATTERY rail does not move the clock on this
engine (120.0 BPM from 15 % to 100 %), so "Tired Battery" is slow by its TEMPO, not by the sag; below about 20 % the
noise voices collapse (HH -44.6 dBFS peak at 15 %), so 25 % is the lowest musical charge; BD LEN also lowers BD f0
(78 -> 66 Hz across its travel); NOISE and GAIN raise the noise voices only modestly (+3.1 / +0.9 dB HH at 100 %); HH VOL
loads the shared mix node (at 100 % the other voices drop about 6 dB). Nobody has listened: these are measurements.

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
- **Cost (review pass 2, PF03)**: `rm_wrapper_tests --editor-cost [file]` measures the 60 Hz tick and the repaints it
  causes (a parent's `CachedComponentImage` collects the invalidated areas as a peer would; each frame is painted clipped
  to them, in device pixels, at 1x or 2x: JUCE's software renderer on Linux, CoreGraphics on the Mac via
  `NativeImageType`; the workflow writes `logs/editor-cost.txt` on the Intel runner). Linux, playing D at 120 BPM, editor
  open (paint + tick, share of one core), before -> after this pass:

  | Window x display scale | Before | After | Full repaint before -> after |
  |---|---|---|---|
  | 760 pt x1 | 1.70 % | 0.62 % | 4.0 -> 2.4 ms |
  | 760 pt x2 (Retina, the user's 13" MacBook Pro) | 3.01 % | 1.52 % | 12.0 -> 5.1 ms |
  | 1140 pt x2 (largest) | 4.22 % | 2.32 % | 24.3 -> 11.0 ms |
  | idle (stopped), any size | 0.16-0.19 % (tick only, 11 allocations a tick) | 0.08 % (no allocation) | no paint |

  Changes: the matrix draws only the pads / cells / texts its clip touches (a pad's glow repaints one pad at up to 60 Hz;
  before, every repaint drew all 64 cells); both static layers paint the tin under themselves and are opaque, so their
  cached image is copied rather than blended and the tin and window beneath them are not painted at all; the text cache
  is keyed by the text as asked (no key string, case conversion or copy per draw; tracking applied once); every
  formatted text (knob readouts, TEMPO footer, the inside's values, step counter, matrix strip, preset name) is rebuilt
  only when its inputs change, keyed on the figure as shown. The snapshots are unchanged within 1/255 on a few dozen
  anti-aliased glyph pixels. What remains per painted frame are JUCE's own allocations (saved states, glyph runs).
- **CoreGraphics (review pass 3)**: the Intel runner measured about 6x the Linux cost (760 pt at 2x playing: 8.6 % of
  a core, SOLO 13.5 %, a 79 ms frame; 190-570 allocations per painted frame). Two reasons found in JUCE 8.0.8: its
  CoreGraphics context answers "does the clip touch this?" from the clip's **bounding box**, so every component inside
  the box spanning a frame's dirty rectangles (pads at the left, matrix columns, stave box D) is painted, and with it
  every stroke, shape and text of the neighbouring stave boxes, the RHYTHM selector and a SOLO box; and CoreGraphics
  charges per drawing operation. The harness now counts the operations per painted frame with clip tests answered the
  CoreGraphics way (`--editor-cost`, last four columns). Changes:
  - `SpriteCache` (Controls.h): each animated element is drawn once per state and per physical scale into an image with
    its own drawing code and then copied (stave boxes per step, matrix columns per state, pads per glow level, SOLO
    boxes, the round buttons, the RHYTHM selector without its pointer, the inside's lamps and step counter). Areas are
    integer panel coordinates, so at 760 and 1140 pt on Retina the copy is pixel-for-pixel what direct drawing gives
    (snapshots within 1/255; the mockup comparison unchanged).
  - The pads are their own opaque components with the plain panel under them baked in: a glow frame paints the pads
    alone (JUCE skips the static layer and the matrix under an opaque sibling). Glow decays follow at 30 Hz on the
    timer's ticks; a strike shows at once; a direct `tick()` (tests, view switch) shows the current state.
  - A step repaints two 18 pt strips of the stave box, not the box (`staveStepX`; `testStaveStrips` proves over every
    ROM rhythm and 24 random patterns that nothing changes outside them, and fails if the strips are narrowed).
  - The matrix strip's text and hit area are built when its state changes, not per paint.

  Per painted frame, PANEL playing (CoreGraphics-style traversal, Linux renderer): vector shapes 69 -> 0, text runs
  3.5 -> 0, image copies 1 -> 3.3, saved states 15 -> 15, allocations 124-136 -> about 40 (JUCE's saved graphics states:
  one heap object per component painted; not ours to remove), dirty area 6888 -> 5350 pt^2, painted frames 499 -> 314
  per 10 s. Linux, one core: 760 pt x2 1.36 -> 0.51 %, SOLO 1.53 -> 0.57 %, 1140 pt x2 2.05 -> 1.38 %, INSIDE x2
  0.49 -> 0.30 %. Memory for the images: about 19 MB at 760 pt x2, about 40 MB at 1140 pt x2 (freed with the window).
  Not taken: `JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS` (JUCE's Metal-layer path that paints each dirty
  rectangle separately), which changes how the window is presented in every host and is not testable here.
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

## 11. Tests and evidence (Linux, measured 15 Dec 2026, OPTIMISED engine, review pass 2)

| Run | Result |
|---|---|
| Silence and onsets in the tests | thresholds, so an engine with a physical idle floor passes: silent = peak at or below -90 dBFS, onset = first sample above -60 dBFS (within 1 ms of the note); bypass after its fade stays EXACT zero; the bit-identity checks (block size, L = R, shell = direct engine) stay exact and assume a deterministic engine |
| `rm_shell_tests` (no JUCE): table round trips and texts, defaults (OS 1x/1x), session/preset subsets, ROM = the lead's table, matrix rule, MIDI map, note names, session and preset text (round trip, damaged / foreign), menu order and navigation, STOCK distinctness, the DRAG MIDI file parsed back | **895 checks, 0 failed** |
| `rm_wrapper_tests` (real processor and editor, xvfb): identity, buses and layouts; 22 parameters; SYNC steps on the 16th grid to the sample at block sizes 512, 509, 64, 2048 (BD of step 7 at sample 36000, step 9 at 48000); bit-identical output for 512- vs 509-sample blocks on all 10 channels; the shell's output = a directly driven engine's; zero allocations in `processBlock`; MIDI offsets (C1 at sample 100: the BD direct out is silent before it, onset above -60 dBFS within 1 ms), rhythm select, SOLO, START/STOP as `kEvStart`/`kEvStop` at the note's sample (a STOP after a hit in the same block keeps the hit; a STOP 5 samples before it silences it; a START at an odd offset fires on that sample; blocks of 77, 509, 512, 1031; the panel's START/STOP at the block start), learn, velocity; SYNC at 44.1, 88.2, 96, 176.4 and 192 kHz (BD of step 7 at 0.75 s, no allocations); matrix edit reaches the engine (BD at step 2 = sample 6000); bypass to exact silence, no click, counter running; the matrix rule (ROM click copies an unedited letter, shows USER when it holds edits) and RESET TO ROM with confirmation and UNDO, through the processor and through the panel; `processBlockBypassed`; state round trip and repeated recall; presets on disk; DRAG MIDI file; the editor's size, aspect, every control kind with its gestures, menus (open, extend the box, Escape, outside click, keyboard), typed entry, save from the floppy | **318 checks, 0 failed** with `--snapshots` (300 without); the buffer-growth checks are in `testBufferGrowth`, the stave strips in `testStaveStrips` |
| pluginval 1.0.4 (Tracktion's Linux release binary), `--validate-in-process`, strictness 10, xvfb, on the Release `ROCK-MATE.vst3` | **SUCCESS** (25 test groups, exit 0); `tools/pluginval_loop.sh` (under gdb): **50 / 50 passed** with the GUI tests |
| ASan + UBSan build (GCC 13, `-fsanitize=address,undefined -fno-sanitize-recover=undefined`, `../build-asan`) | `rm_wrapper_tests` 292 checks, 0 failed, no ASan / UBSan / LeakSanitizer report; `--stress 40` (80 editors) clean; Release `--stress 150` clean. pluginval strictness 10 on the ASan bundle (libasan preloaded, under gdb): GUI tests on **48 / 50 passed, 2 crashed**; `--skip-gui-tests` **50 / 50 passed**, no ASan / UBSan report in any of the 100 runs |
| The exit crash (2 of 50 above; 1 of 24 in the lead's runs) | **pluginval's own (its JUCE 8.0.8 VST3 host), Linux only.** gdb, both crashes: SIGSEGV on pluginval's message thread in `juce::RunLoop::Impl::registerEventHandler`'s fd lambda (`unordered_map::operator[]`), called from `InternalRunLoop::dispatchPendingEvents`, while the test thread is in or just past `deletePluginAsync` after the last test. pluginval rebuilt from its source with ASan (`../build-pluginval-asan`), 85 short runs: **3 x heap-use-after-free**, all identical: READ in that lambda of a `RunLoop::Impl` that was *freed in the same dispatch round* by pluginval's `AsyncDeleter` (`PluginTests.cpp:34`) -> `~VST3PluginInstance` -> `~DLLHandle` (the module's factory released, `ExitModule`, `dlclose`) -> the last `VST3HostContext::release()`. `dispatchPendingEvents` copies the due fd callbacks before calling them; the host's lambda captures a raw `this`, so when the module unloads in one callback, the next copied callback (one of the plug-in's fds that was readable) reads the dead host object. No plug-in code is on the faulting stack, and no plug-in-side ASan / UBSan report in any run. macOS hosts (Live) never use the Linux `IRunLoop`. Logs: `/home/claude/pvloop-B-asan-gui/run_15.txt`, `run_26.txt`, `/home/claude/pvloop-E-asanhost-s1/hit_*.txt` |
| Snapshots `docs/snapshots/*_100.png`, `*_200.png` | panel default (playing, step 7), SOLO held, USER D edited, USER edits shown after a ROM click (notice + RESET D TO ROM), F (triplets, 12 columns), preset menu open, OS menu open, bypassed, inside view |
| Comparison with the mockups | `tools/compare_snapshots.py`: the panel default against Chrome's render of `Faceplate.dc.html` at the same step: 1.05 % of pixels differ by more than 40/255, all at anti-aliased edges, the knob values the two defaults set differently, and the CLOCK segment (state difference) |

Not tested here: macOS (CoreGraphics text, HiDPI, the window), Ableton Live (scan, buses, DRAG MIDI drop, automation),
the arm64 slice, listening.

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
xvfb-run -a ../build-rm/rm_wrapper_tests_artefacts/Release/rm_wrapper_tests --stress 150       # lifetime stress loop
tools/pluginval_loop.sh <pluginval> <ROCK-MATE.vst3> 10 50 <out dir> [--skip-gui-tests]          # crash evidence
clang++ -std=c++17 -O2 -ffp-contract=off -Iengine -Idsp -Iplugin tools/measure_presets.cpp dsp/*.cpp engine/RmParams.cpp \
  plugin/ParamSpec.cpp plugin/Patterns.cpp plugin/MidiMap.cpp plugin/StateCodec.cpp plugin/PresetModel.cpp -o /tmp/measure_presets
```
ASan + UBSan (clang here has no sanitizer runtime; GCC does): `CC=gcc CXX=g++ CXXFLAGS="-fsanitize=address,undefined
-fno-omit-frame-pointer -fno-sanitize-recover=undefined -g <the three defines>" LDFLAGS=-fsanitize=address,undefined
cmake ... -DCMAKE_BUILD_TYPE=RelWithDebInfo -DRM_LTO=OFF`; build with `ASAN_OPTIONS=detect_leaks=0` (juceaide runs). A
non-ASan host needs `LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libasan.so.8` and `ASAN_OPTIONS=verify_asan_link_order=0`
(`PV_PRELOAD=` for the loop script). Without a window manager, Xvfb answers some of JUCE's window-property requests with
BadAtom; a host ignores them, so `--stress` installs a logging handler as a host does.
The machine has no XRandR/Xinerama/Xcursor/ALSA headers; the defines go in CXXFLAGS for the first configure (JUCE's
juceaide). Build trees stay outside the repository or under `build*/` (ignored).

## 13. Contract change requests

Rev. 4 answered 1 (sample-accurate start/stop: `kEvStart` / `kEvStop`, used), 2 (`setUnitSeed` real-time safe), 4 (ids
frozen) and 5 (`stepPhase`, not yet used by the panel: the CLOCK lamp still shows the counter's ÷2 stage). Open:
3. The host's TEMPO text is the nominal law (9 V, TEQK mid, unit 0); the panel shows `freeBpm`. Fine as documented.
6. Accents are drawn from the transcription's rule (the backbeat voice); if they become data (`Pattern.level`), the staff
   can read them directly.

## 14. Open risks, and reliability risks for Live on macOS 12 Intel (listed, not acted on)

- **Buses in Live**: default-off direct outs are expected to be enabled by Live when routed; unverified (no DAW here).
- **DRAG MIDI into Live**: `performExternalDragDropOfFiles` from a plug-in window; unverified.
- ~~Engine re-prepare on a larger block~~: fixed in review pass 2 (only a new sample rate re-prepares; section 5).
- **MIDI-driven RHYTHM / RUN changes** are reported to the host without a gesture; whether Live records them as
  automation while arming is unverified.
- **Keyboard in Live**: Live may take keystrokes (computer MIDI keyboard, Space = transport) unless the plug-in window has
  focus; typed entry and preset naming depend on that.
- **Editor cost on the user's Intel MacBook Pro (13", 2020, Iris Plus, Retina)**: reduced and measured on Linux at 2x
  (section 9: 1.5 % of one core at 760 pt playing, 2.3 % at 1140 pt); the workflow measures CoreGraphics on the Intel
  runner (`logs/editor-cost.txt`, information only). The window server's compositing on Iris is not measured.
- **A window larger than the screen**: the default is 760 pt (fits the 13" MacBook Pro's 1440 x 900 pt default with Live's
  title bar); a session saved at a larger size on a larger display would open taller than the laptop's screen, with the
  resize corner out of reach. A cheap fix (shrink to the display once the window is shown) touches host window
  negotiation, so it is listed, not made.
- **Infinite tail**: hosts keep processing ROCK-MATE while it is silent (needed for FREE); CPU is spent even when idle.
- **Gatekeeper**: the package is unsigned (right-click > Open on macOS 12); the bundle is ad hoc signed (loads on Intel
  without a Developer ID).
- **Live's VST3 folder setting**: Live must have "Use VST3 Plug-In System Folders" on (its default) to scan
  `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE`.
- **pluginval's Linux exit crash**: see section 11 (evidence that it is pluginval's own run loop, not the plug-in).
- macOS-only paths (CoreGraphics text metrics, the resizer in Live's window, HiDPI) are exercised only by the workflow's
  snapshots; review `logs/snapshots/` (MN04).
