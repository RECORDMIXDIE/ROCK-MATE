# ROCK-MATE — the controls (the DSP contract as seen from the panel)

UX designer, 15 Dec 2026. Panel: PANEL V2 built on the faceplate (`ux/canvas/project/Faceplate.dc.html`, approved by the
user 15 Dec 2026); second view INSIDE THE TIN (`Inside.dc.html`, approved, with the research changes). Contract:
`engine/EngineAPI.h` rev. 4. Ranges, defaults, value text and typed entry come from the engine's table
(`engine/RmParams.cpp`, now the OPTIMISED engine's); **the numbers marked (stub) were the stub's**: where the engine's
table differs (TEMPO default 45.703125 % = 120 BPM on the even law, 68 .. 236 BPM; VOLUME default 75 %; BATTERY 0 % = 3.8 V
.. 100 % = 8.8 V), the table wins and the panel shows it.

## Gestures (master UI04)

| Control kind | Gestures |
|---|---|
| Knob / trimmer | vertical drag (up = more); **Shift** while dragging = fine (x 0.1, re-anchored so nothing jumps); mouse wheel = one step per notch (Shift = fine); **double-click** = default; **Cmd-click or Alt-click** = typed entry at the control (Return applies, Escape or a click elsewhere cancels; a text that does not parse keeps the field open); with keyboard focus: Up/Right +1 step, Down/Left -1 step (Shift = fine), Delete/Backspace = default, Return = typed entry. While hovered or dragged the panel knobs show their value beside them. |
| Segmented switch | click a segment; with focus Left/Right, Space/Return steps |
| Round buttons | START/STOP: click (or Space/Return) toggles; SOLO: press and hold (mouse or Space/Return held); losing focus releases |
| RHYTHM | click a letter circle or a stave box; click the dial = next rhythm; drag on the dial (24 pt per position, up = later letter); wheel; with focus Left/Right/Up/Down or the letter keys A-F |
| Menus (preset, OS) | click the box; Up/Down move, Return/Space choose, Escape or a click outside closes; the box again closes |
| Matrix | click a cell toggles it; click a pad strikes the voice |

One wheel / arrow step = 1 % of a continuous range, one position of a choice. Drag travel for the full range: 160 pt for
TEMPO and SW·VOL (the mockup's 170 pt rounded to the house value), 200 pt for the trimmers and BATTERY CHARGE (mockup).
Every gesture is a host gesture (begin / set / end), so hosts record and undo it as one edit.

## PANEL (faceplate)

| Control | Parameter (id) | Range, steps | Taper / law | Unit shown | Default | Notes |
|---|---|---|---|---|---|---|
| TEMPO knob (SLOW .. QUICK, wedge scale lit to the value) | `tempo` | 0..100 % pot rotation | rev. 3: 0 = SLOW, 100 = QUICK; an even (exponential) law: equal turn = equal tempo ratio (engine: 68 .. 236 BPM at TEQK mid, 9 V). The wedges, widening toward SLOW, read as the period scale | BPM | 45.703125 % (120 BPM; a multiple of 100/1024, exact as the host's float) | FREE clock only. The hover / drag readout and the footer show the engine's live modelled tempo (`DisplaySnapshot.freeBpm`, supply and unit tolerance included) as the BEAT's tempo (F: x 4/3); in HOST SYNC both show "HOST" and the host's tempo |
| SW·VOL knob (OFF .. MAX, ticks + arc lit to the value) | `volume` | 0..100 % | rev. 3: 0 = OFF; engine law: an audio-taper pot (`taperA`) in the output divider (`volumeGainNominal`) | dB re 100 % (-inf at 0) | 75 % | the original's power switch is not modelled as off |
| RHYTHM dial + letters A-F + stave boxes | `rhythm` | 6 choices A..F | — | letter, name | D ROCK BEAT | red pointer animates (140 ms ease-out) to the selected letter |
| START STOP (red round button) | `run` | off / on | — | — | on | FREE: plays while on. HOST SYNC: plays while on AND the host plays. A start puts the counter on step 1 at the next block's first sample (`kEvStart`); a stop halts there (`kEvStop`) |
| SOLO (white round button, red ring while held) | `solo` | off / on, momentary | — | — | off | SD + BD on the clock while held, also while stopped (rev. 2/3); never saved held |
| SOLO boxes (quarter / 8ths / 16ths under SOLO) | `solo_rate` | QUARTER, EIGHTH, SIXTEENTH | — | the selected box has a 2 pt white border; its notes turn red while SOLO is held | SIXTEENTH (the original) | rev. 3 extension: fires every 4 / 2 / 1 clock steps counted from the press |
| Matrix pads BASS SNARE HI-HAT TOM | (no parameter) | — | — | the pad glows with the engine's own envelope of that voice | — | strike at full velocity (MIDI VELOCITY applies only to MIDI) |
| Matrix cells (4 rows x 16 or 12 columns) | the USER patterns (state) | hit on/off | — | diode glyph white when set, red on the current step | ROM copies | USER bank: the cell toggles. ROM bank: if USER <letter> still equals ROM, it is copied, the cell toggled there and BANK switched to USER; if USER <letter> holds edits, the click is not applied, BANK switches to USER and the strip says "USER D HOLDS YOUR EDITS — SHOWN" (3.5 s). No edit while SOLO is held |
| RESET <letter> TO ROM (strip under the matrix, right) | the USER pattern (state) | — | — | shown while USER is shown and edited; red "CLICK AGAIN TO RESET D" when armed; then "USER D RESET TO ROM · UNDO" | — | click arms (3 s), click again resets; UNDO for 8 s restores; right-click on the band arms it too |
| OUT·MIDI column | (state) | — | — | "→bus note", e.g. "→2 C1" | — | follows MIDI learn |
| CLOCK HOST SYNC / FREE | `clock` | 2 choices | — | — | HOST SYNC | |
| BANK ROM / USER | `bank` | 2 choices | — | — | ROM | |
| DRAG MIDI | — | — | — | — | — | drag out a one-bar .mid of the pattern in force (`MIDI.md`) |
| TEMPO readout (footer) | — | — | — | "TEMPO 132.4 BPM" (FREE: the beat's tempo = the modelled clock x 4 / stepsPerBeat, so F's triplet beat reads 4/3 higher) or "TEMPO HOST 120.0" (SYNC) | — | |
| INSIDE THE TIN › | view (state) | — | — | — | PANEL | the open view is saved with the session |
| Preset bar ‹ NAME ▾ › + floppy | presets (state) | Default, USER A-Z, STOCK | — | name in capitals, a red "*" when the preset's parameters (or a USER preset's patterns / unit) differ | Default | the floppy opens a name field in the box; Return saves, reads back and shows SAVED (floppy inverted) for 1.6 s, or the reason in red |
| OS box "OS 1× · 1×" | `os_play`, `os_render` | LIVE 1x 2x 4x; RENDER 1x 2x 4x 8x | — | the selected values in the box | 1x / 1x (master OS02) | menu extends from the box (MN01) |
| Bypass (power icon) | `bypass` | off / on | — | border and icon red when bypassed | off | also the host's bypass (`getBypassParameter`); a 10 ms fade to exact silence, the counter keeps going |

## INSIDE THE TIN

| Control | Parameter (id) | Range | Law | Unit shown | Default | Notes |
|---|---|---|---|---|---|---|
| GAIN trimmer | `trim_gain` | 0..100 % wiper | linear wiper | "5.0k / 10k" (wiper resistance / full) | 50 % (factory estimate) | caption "noise amp gain" |
| NOISE trimmer | `trim_noise` | 0..100 % | linear | "5.0k / 10k" | 50 % | "noise source" |
| BD VOL trimmer | `trim_bdvol` | 0..100 % | linear | "250k / 500k" | 50 % | "bass drum level" |
| BD LEN trimmer | `trim_bdlen` | 0..100 % | linear | "250Ω / 500Ω" | 50 % | "bass drum decay" |
| BD PIT trimmer | `trim_bdpit` | 0..100 % | linear | "5.0k / 10k" | 50 % | "bass drum pitch" |
| HH VOL trimmer | `trim_hhvol` | 0..100 % | linear | "50.0k / 100k" | 50 % | "hi-hat level" |
| TEQK trimmer | `trim_teqk` | 0..100 % | linear | "50.0k / 100k" | 50 % | "tempo range" (sets the TEMPO span, research S3) |
| (red mark above each trimmer) | — | — | — | — | — | the factory position (12 o'clock = the estimate) |
| SUPPLY 9 V ADAPTER / BATTERY | `supply` | 2 choices | — | — | 9 V ADAPTER (reference) | |
| DIRECT OUTS CLEAN VOICE / VIA OUTPUT STAGE | `direct_mode` | 2 choices | — | — | CLEAN VOICE | main out is always through the shared stage |
| MIDI VELOCITY FIXED (ORIGINAL) / VELOCITY | `velocity` | 2 choices | — | — | FIXED | |
| OVERSAMPLING 1×·1× / 2×·4× / 4×·8× | `os_play` + `os_render` | three approved pairs | — | the matching pair highlighted; a pair set elsewhere that is none of these highlights none (the header's OS box shows the exact values) | 1× · 1× | |
| MIDI IN · DIRECT OUTS cards: note button | MIDI map (state) | 0..127 | — | note name, "LISTENING…" while learning | C1 D1 F#1 F1 | `MIDI.md` |
| BATTERY CHARGE knob | `battery` | 0..100 % | engine: 3.8 V (0 %) .. 8.8 V (100 %); below about 20 % the noise voices collapse | volts (the modelled rail now) + fresh / used / tired | 85 % | the slot is dim while SUPPLY = ADAPTER |
| UNIT № + NEW UNIT | unit seed (state) | 1..9999 | — | "UNIT № 0417" | 0417 | component tolerances of this instance; saved with the session and with USER presets |
| Signal path lamps CLOCK COUNTER MATRIX VOICES OUTPUT | — | — | — | lamps | — | truthful (UI06): CLOCK = the counter's ÷2 stage while the clock runs; COUNTER = running, with "step n / length"; MATRIX = a trigger in the last 60 ms; VOICES = any envelope above 5 %; OUTPUT = main-out block peak above -36 dBFS |
| ‹ CLOSE THE LID | view (state) | — | — | — | — | |

## What the panel shows and where it comes from (UI06)

| Display | Source |
|---|---|
| Stave boxes (notation) | the pattern in force for each letter: USER on the USER bank, else ROM; accents only while the pattern is the ROM's |
| Selected box playhead, red current notes; matrix red column | `DisplaySnapshot.step` while `running` and not bypassed |
| Pad glow | `DisplaySnapshot.envelope[v]` (the voice's own output envelope), x 1.6, quantised to 1/24 |
| START button lit | the RUN parameter |
| SOLO button lit, SOLO box notes red | the SOLO parameter OR the engine's `soloActive` (a MIDI-held SOLO) |
| TEMPO readout | `freeBpm` (FREE) or the host's tempo (SYNC) |
| BATTERY volts | `supplyVolts` once the engine has run, else the parameter's text |
