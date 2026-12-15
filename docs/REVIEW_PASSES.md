# ROCK-MATE 0.1.0 PREVIEW — the four review passes (master QA01)

Lead engineer's record. Each pass reassessed the result of the one before it. Sound changes: none after the reference
was accepted; every engine change below was null-tested against the reference (≤ −100 dBFS peak on every bus; achieved
within one float LSB, worst −136.5 dBFS). Listening: not done by the team (no one can hear); the user's ears decide.

| Pass | Commit | Found (by) | Changed | Verified |
|---|---|---|---|---|
| 0 (baseline) | cfab5db | independent verifier #1: 7 FAILs, no blocker | — | 21 spec items, rhythms vs the faceplate, RT safety, rates/blocks, state, MIDI, UI |
| 1 | ddfb13a, 4f31aae | verifier #1: thumps from SUPPLY/BATTERY CHARGE/BD PIT (−41…−52 dBFS), VOLUME zipper (−40 dB), MIDI STOP at block start, exit crash 1/24 | glides + operating-point tracking for every control; per-sample smoothing; kEvStart/kEvStop at the note's sample; STOCK presets retuned on the real engine; crash traced to pluginval's own Linux run loop (ASan, no plug-in frame) | worst idle step −95.5 dBFS after 20 Hz HP; zipper −83 dB; 305/305 nulls; tests 895 + 310 |
| 2 | 4ca7a4c, e7021fc (engine) | lead: idle cost 87 % of playing; buffer growth restarted the sound; window could open taller than the screen | exact rest-state stepping (idle 55 %); engine prepared once per rate (blocks to max(host, 4096)); window ≤ 90 % of screen height; USER_NOTES.md | 465/465 nulls (−136.5); tests 895 + 299; pluginval strictness 10 |
| 3 | e7021fc | Intel Mac runner: editor 8.6–13.5 % of a core under CoreGraphics while playing | cached per-state images, no per-frame shapes or text, opaque pads, 30 Hz glow decay, two-strip stave repaints | Linux 1.36 → 0.51 % (760 pt @2x); Mac figure not re-measured (runners unavailable) |
| 4 | this commit | independent verifier #2: SYNC events on a step boundary applied after the step (START on the beat lost it); render latency wrong until the timer ran | events at sample n applied before the step on n (both engines); `latencySamplesForMode` reported at prepare and in setNonRealtime; Linux cross-build route (macOS 13.3 SDK) after GitHub's macOS runners stopped being acquired | 420/420 boundary cases; 465/465 nulls; tests 895 + 300; pluginval strictness 10 ×3; package inspection (see RELEASE.md §7) |

Accepted, documented departures: BD PIT sweeps ≈ 64–80 Hz (one trim in one twin-T leg; the spec's 50–150 Hz assumed both
legs); clock bleed when stopped in FREE is −92 dBFS at VOLUME 100 % (−98 at the default); HH/SD decays are the model's
(placeholders were not retuned without listening); in 3/4 the 16-step rhythms restart every bar; extreme trims can exceed
0 dBFS (float, not clipped).
