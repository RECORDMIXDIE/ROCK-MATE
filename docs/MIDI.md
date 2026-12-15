# ROCK-MATE — MIDI

ROCK-MATE (RECORDMIXDIE) is a VST3 instrument with one MIDI input. Every channel is accepted (omni). Note names follow
the convention of the brief and of Ableton Live: **60 = C3**, so 36 = C1 and 24 = C0.

Implementation: `plugin/MidiMap.{h,cpp}` (what a note does, no JUCE), `plugin/PluginProcessor.cpp` (`process`: every
MIDI message of a block becomes an `rm::Event` with the message's own sample offset, before the engine runs the block).
Tests: `tests/shell_tests.cpp` (`testMidi`), `tests/wrapper_tests.cpp` (`testMidi`: the offsets as handed to the engine,
and the audio of the BD direct out starting at the note's sample).

## Notes

| Note | Default | What it does | Engine event |
|---|---|---|---|
| BD (BASS) | 36 C1 | note-on strikes the voice | `kEvTrigger`, voice 0, value = velocity / 127 |
| SD (SNARE) | 38 D1 | note-on strikes the voice | `kEvTrigger`, voice 1 |
| HH (HI-HAT) | 42 F#1 | note-on strikes the voice | `kEvTrigger`, voice 2 |
| TOM | 41 F1 | note-on strikes the voice | `kEvTrigger`, voice 3 |
| Rhythm A..F | 24..29 (C0..F0) | note-on selects the rhythm; the RHYTHM parameter follows | `kEvSelectRhythm`, voice = 0..5 |
| SOLO | 30 (F#0) | held from note-on to note-off (OR-ed with the panel's SOLO) | `kEvSoloOn` / `kEvSoloOff` |
| START/STOP | 31 (G0) | each note-on toggles RUN at the note's own sample: a start puts the counter on step 1 there (silent before it), a stop halts there (a hit due earlier in the same block still sounds) | `kEvStart` / `kEvStop` (contract rev. 4) |

- The four voice notes are the contract's defaults (`rm::voiceInfo(v).defaultMidiNote`, EngineAPI.h rev. 3) and can be
  changed per instance (MIDI learn, below). The control notes 24..31 are fixed.
- **Voice notes win**: a voice learned onto 24..31 strikes the voice and the control does not act.
- **Two voices may share a note**: the key strikes both.
- **Velocity**: the panel's MIDI VELOCITY switch (`kVelocity`): FIXED (ORIGINAL), the default, ignores it (the
  original has fixed levels); VELOCITY scales the strike. On-screen pads strike at full velocity.
- **Note-off** matters only for SOLO. All Notes Off / All Sound Off release a MIDI-held SOLO.
- **Timing**: every note-on is sample-accurate (the event's offset in the block), START/STOP included (`kEvStart` /
  `kEvStop`, contract rev. 4; tested at odd offsets with 77-, 509-, 512- and 1031-sample blocks). The panel's START/STOP
  button acts at the start of the next block (its event is queued before the RUN parameter changes, so no block sees the
  parameter flip without the event).
- **The host sees the change**: a rhythm-select or START/STOP note changes the RHYTHM / RUN parameter on the audio thread
  (the value only); the processor's 20 Hz message-thread timer then tells the host (`setValueNotifyingHost`), so the host's
  display and a saved session follow. No gesture is opened, so a host does not record these as automation.
- CC, pitch bend and program change are ignored. The VST3 wrapper's "MIDI CC" emulation parameters are switched off
  (`JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0`), so a host sees exactly the contract's parameters.

## MIDI learn (INSIDE THE TIN view, MIDI IN · DIRECT OUTS)

Click a voice's note (it turns red, "LISTENING…"), then play a key: the next note-on of any channel becomes that voice's
note and does not itself strike. Click again, or Escape, to cancel. With keyboard focus on the note: Return starts or
cancels learning, Up / Down move the note by one semitone. The map is saved with the session (not with presets: it
belongs to the studio's routing, not the sound).

## DRAG MIDI (panel footer)

Drag from DRAG MIDI onto a track (Ableton Live: a MIDI track or the clip view) to drop the pattern in force (ROM or USER of
the selected letter; never the SOLO fill) as a one-bar Standard MIDI File:

- format 0, 96 ticks per quarter, channel 10; one note per hit at the voice's current MIDI note (so the clip plays back
  through ROCK-MATE's own map), velocity 100 (or the pattern's stored level), each note held for 75 % of a step;
- a step is 1 / stepsPerBeat of a quarter: 16ths for A..E, triplet 8ths for F (12 steps, time signature 12/8);
- exactly one cycle long (16 x 24 or 12 x 32 = 384 ticks), track name "ROCK-MATE <letter> <name>[ USER]", tempo meta =
  the host tempo (HOST SYNC) or the modelled FREE tempo.

The file is written to the temporary folder (`ROCK-MATE MIDI/`) when the drag starts and handed to the host with JUCE's
`performExternalDragDropOfFiles`. Tested: the file's bytes (notes, length, time signature) in `rm_shell_tests`; that the
file is written, in `rm_wrapper_tests`. Not tested: the drop into Ableton Live (no DAW on the build machines).

## Buses and the direct outs (for routing)

| Bus | Name | Channels | Default | Carries |
|---|---|---|---|---|
| 1 | Main | stereo | on | the machine's one mono AMP output (all voices through the shared output stage) on both channels |
| 2 | BD | stereo | off | BASS, CLEAN VOICE or VIA OUTPUT STAGE (INSIDE THE TIN · DIRECT OUTS) |
| 3 | SD | stereo | off | SNARE |
| 4 | HH | stereo | off | HI-HAT |
| 5 | TOM | stereo | off | TOM |

The panel's OUT·MIDI column shows "→bus note" for each voice (e.g. "→2 C1"). In Ableton Live a direct out is used by
creating an audio track and choosing ROCK-MATE's track and the bus ("BD", "SD", ...) in its "Audio From" chooser; Live
enables the bus when it is routed (see `SHELL_NOTES.md`, "Buses", for what is and is not verified).
