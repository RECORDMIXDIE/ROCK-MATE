# ROCK-MATE — RECORDMIXDIE

A VST3 instrument after the 1966 Keio Gijutsu Kenkyujo rhythm machine on board P48B (sold in the US as the Olson
Rockmate): its six rhythms as printed on its own faceplate and its SOLO, its voices (bass drum, snare, hi-hat, tom)
through the machine's shared output stage, per-voice direct outs, MIDI in per drum, host sync or its own free-running
clock. JUCE 8.0.8, C++17, macOS Universal (Apple silicon + Intel, macOS 11.0+).

**Status, 15 December 2026: in review. No installer for the user yet.** The tree holds the shell, the panel, the
release route and the OPTIMISED engine (`engine/ENGINE_SOURCE.txt` "kind: OPTIMISED"); a package built from it is named
`..._PREVIEW.pkg` and goes to the user only when the lead releases it. Engines are swapped with
`scripts/assemble_from_workspace.sh` (the stub stays in `engine-stub/`).

## The installer

**Since 15 Dec 2026 (the user's decision) the package is cross-built on Linux**: one command,
`scripts/release_cross_on_linux.sh <MacOSX.sdk>`, builds both slices, seals the bundle, checks the slices, makes the
`.pkg` and reads it back (`docs/RELEASE.md` section 7; the macOS SDK the user supplied stays outside the repository).

The native route, kept for reference: every push to `main` runs `.github/workflows/macos-installer.yml` on a GitHub `macos-15-intel` runner: Universal build,
headless tests and pluginval natively on x86_64 (the arm64 slice is compiled and inspected, not executed), a `.pkg` that
installs `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/ROCK-MATE.vst3`, installed and verified on the runner; logs always,
the package only when every check passed, published to the branch `installers`:

```sh
git fetch origin installers && git show origin/installers:latest/main.txt
```

Ad hoc signed, not notarised (right-click > Open on macOS 12). Details and the install / visibility failure table:
`docs/RELEASE.md`.

## Layout

| Path | What |
|---|---|
| `engine/`, `dsp/`, `engine-stub/` | the contract (`EngineAPI.h`), the engine's table (`RmParams.cpp`) and record (`ENGINE_SOURCE.txt`); the engine's sources; the stub |
| `plugin/`, `editor/`, `resources/` | the shell (processor, state, presets, MIDI), the panel (PANEL on the faceplate, INSIDE THE TIN), fonts and licences |
| `tests/`, `tools/` | headless tests and snapshots; mockup rendering and comparison, font instancing, route checks |
| `scripts/`, `.github/workflows/` | engine assembly, packaging, install verification; the workflow |
| `docs/` | `SHELL_NOTES.md` (architecture, state, tests, building), `RELEASE.md`, `MIDI.md`, `UX_CONTROLS.md`, `snapshots/` |
