# ROCK-MATE — notes for use

RECORDMIXDIE ROCK-MATE 0.1.0, a VST3 instrument for macOS 11 or later (Intel and Apple silicon). A model of a 1966
transistor rhythm machine: six rhythms (A SWING TROT, B DOWN BEAT, C JAZZ ROCK, D ROCK BEAT, E FOUR BEAT, F SLOW BALLAD),
four voices (bass drum, snare, hi-hat, tom), its own clock or your host's, and the inside of the tin to adjust.

## Install

1. The package is not signed by Apple. On macOS 12 a double-click is refused: **Control-click (or right-click) the .pkg >
   Open > Open**, then follow the installer (it asks for your password).
2. It installs one file: `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/ROCK-MATE.vst3`. The installer's log is
   `/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log`.
3. In Live: **Settings (Preferences) > Plug-Ins**, turn on **Use VST3 Plug-In System Folders**, then **Rescan**. ROCK-MATE
   appears under **Plug-Ins > VST3 > RECORDMIXDIE**.
4. If it does not appear after a rescan, paste this line into Terminal (it only reads, and writes
   `ROCK-MATE-install-report.txt` to your Desktop) and send that file:

```sh
B="/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/ROCK-MATE.vst3"; { sw_vers; uname -m; echo "--- INSTALL LOG"; cat "/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log"; echo "--- VENDOR FOLDERS"; ls -la /Library/Audio/Plug-Ins/VST3; echo "--- FILES"; ls -lR@ "/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE"; echo "--- BINARY"; file "$B/Contents/MacOS/ROCK-MATE"; echo "--- SIGNATURE"; codesign -dv --verbose=4 "$B"; codesign --verify --deep --strict --verbose=2 "$B"; echo "--- ATTRIBUTES"; xattr -lr "$B"; echo "--- RECEIPT"; pkgutil --pkg-info com.recordmixdie.rockmate.vst3.pkg; echo "--- COPIES"; find /Library/Audio/Plug-Ins ~/Library/Audio/Plug-Ins -iname "ROCK*MATE*.vst3" 2>/dev/null; } > ~/Desktop/ROCK-MATE-install-report.txt 2>&1; open -R ~/Desktop/ROCK-MATE-install-report.txt
```

Your own presets are kept in `~/Library/Application Support/RECORDMIXDIE/ROCK-MATE/Presets`. Uninstalling or
reinstalling never touches them.

## Set-up in Live

- Put ROCK-MATE on a **MIDI track**. Its main output is the machine's single output with every voice through the shared
  output stage, on both channels.
- **Separate outputs (BD, SD, HH, TOM)**: make an audio track per voice. In its **Audio From**, choose the ROCK-MATE
  track, then in the second chooser **BD**, **SD**, **HH** or **TOM**. Set the audio track's **Monitor** to **In**. The main
  output still carries every voice, so turn the ROCK-MATE track down (or route it to Sends Only) to avoid doubling.
  These outputs start switched off and are switched on when a track takes them. **Not yet checked in Live:** that Live
  switches them on, and the exact names in its chooser. If a voice's track stays silent, please report it.
- Everything (panel, inside, patterns, MIDI notes, the unit, the window size and view) is saved with the Live Set.

## Playing it

- **START/STOP** (red) runs the machine. **CLOCK** in the footer:
  - **HOST SYNC** (default) follows Live: it plays when Live plays **and** START is on, its steps are locked to Live's grid,
    and Live's tempo sets the speed;
  - **FREE** runs on the machine's own clock at the **TEMPO** knob (SLOW .. QUICK), whatever Live does. The footer shows the
    beat's tempo (F's triplet beat reads 4/3 of the clock).
- **RHYTHM**: click a letter or a stave box, click the dial to step, or drag on it.
- **SW·VOL** is the machine's volume (OFF .. MAX). The **power icon** (top right) bypasses with a short fade.
- **SOLO** (white): hold it for the machine's snare-and-bass-drum fill, also while stopped. The three boxes under it choose
  its rate: quarters, 8ths, or 16ths (the original).
- Knobs: drag up/down (Shift = fine), double-click = default, Cmd-click or Alt-click = type a value.

## MIDI

Note names as in Live (C3 = 60). Any channel.

| Note | Does |
|---|---|
| C1 bass drum, D1 snare, F#1 hi-hat, F1 tom | strike the voice |
| C0, C#0, D0, D#0, E0, F0 | select rhythm A, B, C, D, E, F |
| F#0 | SOLO while held |
| G0 | START/STOP (each note toggles, on the note's own sample) |

**Learn** a voice's note in INSIDE THE TIN > MIDI IN · DIRECT OUTS: click the voice's note (it shows LISTENING…), then play
a key. Velocity is ignored unless MIDI VELOCITY is set to VELOCITY (inside).

## The matrix (four rows under the rhythms)

- **ROM** is the machine's six rhythms; **USER** is your own copy of each. Clicking a cell toggles a hit. On ROM, the first
  click copies that letter into USER, makes the change there and switches BANK to USER. If the USER copy already holds
  edits, the first click only shows them (a red note says so).
- **RESET D TO ROM** (under the matrix, right, when USER is edited): click, then click again within 3 s. **UNDO** is offered
  for 8 s.
- The pads (BASS, SNARE, HI-HAT, TOM) strike the voices and glow with them.
- **DRAG MIDI**: drag it onto a MIDI track for a one-bar clip of the pattern playing (it uses ROCK-MATE's own notes, so the
  clip plays the machine). Not yet checked in Live.
- **Presets**: ‹ › step through Default, your USER presets and STOCK; the floppy saves a USER preset (type a name, Return).
  A red `*` means the sound differs from the preset.

## INSIDE THE TIN (footer link; ‹ CLOSE THE LID returns)

- **Trimmers**: GAIN (noise amplifier gain), NOISE (noise source), BD VOL, BD LEN (bass drum decay; longer is also a little
  lower), BD PIT (bass drum pitch), HH VOL (also takes level from the other voices, as on the circuit), TEQK (the TEMPO
  knob's range). The red mark over each is the factory position; double-click returns to it.
- **SUPPLY**: 9 V ADAPTER, or BATTERY with BATTERY CHARGE. A run-down battery is quieter, with a shorter bass drum and a
  weaker snare; below about 20 % the noise voices fade out.
- **DIRECT OUTS**: CLEAN VOICE (each voice straight from its circuit) or VIA OUTPUT STAGE (coloured as the main output).
- **MIDI VELOCITY**: FIXED (ORIGINAL), as the machine, or VELOCITY.
- **OVERSAMPLING**: the pairs are playback · rendering (1×·1×, 2×·4×, 4×·8×); the OS box in the header sets them separately.
- **UNIT №** and **NEW UNIT**: each unit has its own component tolerances; NEW UNIT picks another. Saved with the Set and
  with USER presets.

## CPU

- Keep **playback oversampling at 1×**, especially at 88.2 or 96 kHz. Use 2× or 4× for **rendering**, which applies when
  the host renders offline (Live's Export). Not yet confirmed in Live that its export uses the rendering setting.
- Changing Live's buffer size does not restart or retune the machine; changing the sample rate restarts it.
- The open window's animation costs a little CPU while playing. Closing it saves that.

## Known limits of this preview

This package was built on Linux for the Mac (cross-compiled, sealed and checked there). Earlier builds of the same
code were built, tested, validated and installed on a GitHub Intel Mac runner. Not yet tested in Live, on macOS 12, or
on Apple silicon. No one has compared it by ear with a real machine.
