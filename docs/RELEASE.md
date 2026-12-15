# ROCK-MATE — the release route: workflow, installer, installation and host visibility

UX designer (owner of the shell and the macOS release route), 15 Dec 2026. Adapted from the JIVA route (whose native
workflow never ran) to the runner that starts for this public repository: **`macos-15-intel`** (lead's probe: macOS
15.8.3, x86_64, Intel Core i7-8700B; `macos-15` and `macos-14` jobs stayed queued). How to build and test on Linux:
`SHELL_NOTES.md` section 12. Nothing here says how ROCK-MATE sounds.

**Read this first.**

- **Status: written and checked statically on 15 Dec 2026, then run by the lead (below).** Static checks (YAML parse, actionlint
  1.7.12 with shellcheck 0.11.0 on every `run:` block, `bash -n` / `sh -n` and shellcheck on every script, and every
  shebang file under `scripts/` and `tools/` executable in git (mode 100755): `tools/check_route.sh` -> PASS).
  **Update (lead, 15 Dec 2026): run 49506504683 on commit 14ea8c7 is GREEN** (build, tests, pluginval strictness 8
  natively on x86_64, package, both slices inspected, install + verify, pluginval on the installed copy, published to
  `installers`), after two fixes: `otool -arch all` (it had read only the host slice) and the executable bit of
  `scripts/verify_install_macos.sh` in git (now checked by `tools/check_route.sh`).
- **The engine in the tree is the OPTIMISED engine** since cfab5db (`engine/ENGINE_SOURCE.txt` "kind: OPTIMISED"). A
  package built now is named `RECORDMIXDIE_ROCK-MATE_0.1.0_macOS_Universal_PREVIEW.pkg`: an engineering preview, which
  goes to the user only when the lead says so (four review passes first).
- **Intel runner**: the x86_64 slice is built, tested, validated (pluginval) and loaded natively on real Intel hardware.
  **The arm64 slice is compiled and inspected (lipo, otool, nm, codesign), never executed.** Nothing runs on macOS 12
  (the artist's version) or in a DAW.
- **Signing**: ad hoc only (`codesign --sign -`), no Developer ID, not notarised; the package is unsigned (master BR05).
  On macOS 12 a double-click on a downloaded copy is refused by Gatekeeper: right-click (Control-click) > Open > Open.

## 1. Identity of what is delivered

| Item | Value | Set in |
|---|---|---|
| Product, bundle, executable | `ROCK-MATE`, `ROCK-MATE.vst3`, `Contents/MacOS/ROCK-MATE` | `CMakeLists.txt` `PRODUCT_NAME` |
| Vendor | `RECORDMIXDIE` | `COMPANY_NAME` |
| Version | `0.1.0` | `project(ROCKMATE VERSION …)`; the workflow reads it |
| Bundle / package identifier | `com.recordmixdie.rockmate` / `com.recordmixdie.rockmate.vst3.pkg` | CMake / `scripts/make_installer_macos.sh` |
| VST3 category | `Instrument|Drum` | `VST3_CATEGORIES Instrument Drum`, `IS_SYNTH TRUE` |
| Installed at | `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/ROCK-MATE.vst3` (master BR03) | package install location |
| Architectures, minimum macOS | Universal `arm64` + `x86_64`, 11.0 | `CMAKE_OSX_ARCHITECTURES`, `CMAKE_OSX_DEPLOYMENT_TARGET` |
| Package file | `RECORDMIXDIE_ROCK-MATE_<version>_macOS_Universal_<PREVIEW | REFERENCE_ENGINE_ROUTE_TEST | STUB_ENGINE_ROUTE_TEST>.pkg` | the workflow, from `engine/ENGINE_SOURCE.txt` |
| Bundle resources | `moduleinfo.json` (JUCE), `ENGINE.txt` (kind), `EDITOR.txt` (FULL), `ENGINE_SOURCE.txt` (copied in by the installer script), `OFL-archivo.txt`, `OFL-ibmplexmono.txt` | CMake, installer |

## 2. Which engine a package carries

`scripts/assemble_from_workspace.sh` writes `engine/ENGINE_SOURCE.txt`: `kind:` STUB / REFERENCE / OPTIMISED, the origin,
and a SHA-256 for every file in `dsp/` and `engine/`. The workflow checks the hashes against the files and that the file
count matches, names the package and the evidence file after the kind, and `make_installer_macos.sh` refuses anything
but OPTIMISED + FULL editor unless `RM_ROUTE_TEST=1` (which the workflow sets only for STUB and REFERENCE), checks that
the bundle's `ENGINE.txt` equals the record's kind, and copies the record into the bundle.

| kind | Suffix | Evidence file | Meaning |
|---|---|---|---|
| STUB | `STUB_ENGINE_ROUTE_TEST` | `INSTALL_EVIDENCE_STUB_ENGINE_NOT_FOR_USER.txt` | the shell owner's stub (trivial blips): tests the route only |
| REFERENCE | `REFERENCE_ENGINE_ROUTE_TEST` | `INSTALL_EVIDENCE_REFERENCE_ENGINE_NOT_FOR_USER.txt` | the algo engineer's reference engine |
| OPTIMISED | `PREVIEW` | `INSTALL_EVIDENCE.txt` | the CPU expert's drop-in: an engineering preview |

## 3. The workflow (`.github/workflows/macos-installer.yml`)

On every push except to `installers`, and on demand. Job `build` on `macos-15-intel`:

| Step | What it does | Fails the run when |
|---|---|---|
| Record toolchain | macOS, Xcode, CMake, CPU, `uname -m`, JUCE tag, commit, the engine record | the runner is not x86_64; the engine files are not the recorded ones |
| Version, kind | version from `CMakeLists.txt`, kind from the record | no kind |
| Configure, build | Release, `arm64;x86_64`, 11.0, `compile_commands.json`; `RockMate_VST3` | bundle or executable missing; an engine source compiled without `-ffp-contract=off` |
| Headless tests | `rm_shell_tests`, `rm_wrapper_tests --snapshots logs/snapshots`, built for x86_64 and run natively | any check fails |
| Information only (never fail the run) | `rm_cpu_bench` (the engine's CPU, `logs/cpu-bench.txt`); `rm_wrapper_tests --editor-cost` (the editor's tick and repaints drawn with CoreGraphics at 1x and 2x, playing and idle, `logs/editor-cost.txt`) | — |
| pluginval | Tracktion's **v1.0.4** release (pinned; SHA-256 recorded, enforced when `PLUGINVAL_SHA256` is set), strictness 8, in process, on the built bundle, natively. If the release binary has no x86_64 slice, the same tag is built from source on the runner. | never itself (evidence is collected); the job fails later at "Required: pluginval ran and passed" unless it passed |
| Package | `scripts/make_installer_macos.sh` (section 4) | any of its checks |
| Inspect (both slices) | the expanded package: `lipo` both slices; `minos 11.0` in both; `MH_BUNDLE` in both; `GetPluginFactory`, `bundleEntry`, `bundleExit` exported by both; system libraries only; each slice's signature and the bundle's verify; `Info.plist`, `PkgInfo`; `moduleinfo.json` says ROCK-MATE / RECORDMIXDIE / Instrument, Drum; install location, identifier, payload path, not relocatable | any of these |
| **Install and verify** | `scripts/verify_install_macos.sh` (section 5) | any of its checks, a missing pluginval included |
| Required: pluginval | the last required check | pluginval's result is not `passed` |
| Manifest, uploads | `logs/MANIFEST.txt` with the final status; artifact `RockMate-macOS-logs` always; `RockMate-macOS-installer` **only when every step passed** | — |

Job `publish` (Ubuntu; the only job with write permission) commits to branch `installers`, folder `<commit>/`, and
`latest/<branch>.txt`; the package only when the build job's result is `success` (otherwise `NO_PACKAGE.txt`); never a
force-push; retries from the new tip. Read it back:

```sh
git fetch origin installers
git show origin/installers:latest/main.txt
git archive origin/installers <commit>/ | tar -x -C /some/empty/folder
```

## 4. The installer (`scripts/make_installer_macos.sh`, `scripts/pkg/`)

`pkgbuild` component package (as JIVA's): not relocatable, strict identifier, install location
`/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE`, ownership `recommended`. Staging: `ditto`, `ENGINE_SOURCE.txt` added,
`xattr -cr`, modes 755 / 644 (binary 755), version written into `Info.plist`, **ad hoc bundle signature**
(`codesign --force --deep --sign -`) verified `--deep --strict` before packaging. Both scripts log to `/var/log/install.log`
and `/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log` and never fail the installation.

- **preinstall** (new for ROCK-MATE, master BR03): (1) on a case-insensitive volume a vendor folder spelled e.g.
  "RecordMixDie" IS the install folder and would keep its spelling: it is renamed to `RECORDMIXDIE` in two steps (other
  RECORDMIXDIE plug-ins move with it); (2) removes the previous `ROCK-MATE.vst3` at the install path (no stale file is
  sealed into the new bundle); (3) removes stray `ROCK-MATE.vst3` copies in other vendor folders spelled like RECORDMIXDIE
  ("RECORD MIX DIE", "Record-Mix-Die", other case on a case-sensitive volume) and directly in
  `/Library/Audio/Plug-Ins/VST3`, and removes such a folder only if it is then empty. User folders and presets are never
  touched.
- **postinstall** (JIVA's, renamed): owner `root:wheel`, readable by all, writable by root only, `xattr -cr`, `touch`
  (hosts rescan); **verifies** the installed bundle (`codesign --verify --deep --strict`; normal path "ARRIVED SEALED", signs
  nothing); only if that fails, an ad hoc re-sign and a second verification; logs the binary's architectures, this Mac's,
  the engine kind, the vendor folder's on-disk spelling, and any other copy a host could load; last line
  `postinstall finished: OK (0 errors)` or `... WITH n ERROR(S)`.

## 5. Installation and host visibility (the artist's standing requirement)

The user's prior failure: a cross-built HARTMAN LIMITER bundle did not show up in Live. ROCK-MATE is **built natively** on
a Mac runner and sealed there by `codesign`; every known way of failing is prevented and checked on the INSTALLED bundle:

| Risk | Prevention | Checked on the runner (`verify_install_macos.sh`) | Diagnosis on the artist's Mac |
|---|---|---|---|
| Cross-built / unsealed bundle (HARTMAN LIMITER) | native build on macOS; `codesign` seals before packaging; postinstall verifies, re-signs only as a fallback | `codesign --verify --deep --strict`; `Sealed Resources`; each slice's signature; the install log says ARRIVED SEALED | `/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log` |
| Installed somewhere else (relocation) | not relocatable | at the install path; the receipt's location; exactly one copy under `/Library` and `~/Library` `Audio/Plug-Ins` | `pkgutil --pkg-info com.recordmixdie.rockmate.vst3.pkg` |
| Vendor folder with the wrong spelling (BR03) | preinstall renames a case variant to `RECORDMIXDIE`; removes copies in other spellings | the runner renames the folder to "RecordMixDie" and plants copies in "Record Mix Die/" and in `VST3/` before installing: after installing the folder reads `RECORDMIXDIE`, the strays and the empty folder are gone | the install log's "renamed" / "removed a stray copy" lines |
| An older copy not replaced cleanly | preinstall removes it | a planted broken older copy (junk binary, stale files, wrong owner, world-writable, quarantined) is gone; installed files equal the payload; Mach-O UUIDs equal; a second install over a spoiled copy, from a quarantined package file, is clean | the "removed the previous copy" line |
| Quarantine attribute | `xattr -cr` when staging and after installing | no `com.apple.quarantine` anywhere in the bundle | `xattr -lr` |
| Wrong owner / permissions | modes when staging; postinstall | `root:wheel`; nothing group/other-writable; readable by any user; vendor folder enterable | `ls -lR` |
| No Intel slice / a slice needing macOS > 12 | Universal build, 11.0 | both slices present; `minos 11.0` each; the x86_64 slice LOADED (JUCE's VST3 helper queries its factory) and pluginval-validated natively; the arm64 slice inspected (not executed) | the install log lists the architectures |
| Incomplete bundle | JUCE layout; installer script refuses gaps | `Info.plist` (executable, identifier, name, `BNDL`, version), `PkgInfo`, `moduleinfo.json`, resources incl. both OFL texts, exactly one file in `Contents/MacOS` | — |
| Entry points / non-system library | — | `nm` and `otool -L` per slice | — |
| Listed as an effect or under another vendor/name | `Instrument|Drum`, `IS_SYNTH`, `RECORDMIXDIE` | `moduleinfo.json` as installed and as the loaded slice reports it: Name ROCK-MATE, Vendor RECORDMIXDIE, sub-categories Instrument, Drum, not Fx | — |
| Host keeps an old scan | postinstall touches the bundle | — | Live: Settings > Plug-Ins > Rescan (Option-click Rescan for a full rescan) |
| An older copy elsewhere shadows the new one | preinstall removes strays under `/Library/.../VST3`; postinstall lists others (user folders) | exactly one copy found | the install log's NOTE lines |

`scripts/verify_install_macos.sh --installed-only <version> <evidence file>` runs the inspection on whatever is installed
on a Mac (no sudo, installs nothing; needs `lipo`/`otool`/`nm`, i.e. the developer tools).

Diagnosing an installation on the artist's Mac without the repository or the developer tools (every command is part of
macOS; writes a report to the Desktop):

```sh
B="/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/ROCK-MATE.vst3"; { sw_vers; uname -m; echo "--- INSTALL LOG"; cat "/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log"; echo "--- VENDOR FOLDERS"; ls -la /Library/Audio/Plug-Ins/VST3; echo "--- FILES"; ls -lR@ "/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE"; echo "--- BINARY"; file "$B/Contents/MacOS/ROCK-MATE"; echo "--- SIGNATURE"; codesign -dv --verbose=4 "$B"; codesign --verify --deep --strict --verbose=2 "$B"; echo "--- ATTRIBUTES"; xattr -lr "$B"; echo "--- RECEIPT"; pkgutil --pkg-info com.recordmixdie.rockmate.vst3.pkg; echo "--- COPIES"; find /Library/Audio/Plug-Ins ~/Library/Audio/Plug-Ins -iname "ROCK*MATE*.vst3" 2>/dev/null; } > ~/Desktop/ROCK-MATE-install-report.txt 2>&1; open -R ~/Desktop/ROCK-MATE-install-report.txt
```

**What the runner cannot show**: Gatekeeper's dialog for a browser-downloaded package; macOS 12; the arm64 slice running;
Ableton Live's scan, browser, buses and DRAG MIDI drop; playback, CPU and sound.

## 6. Open risks for the first macOS run

1. **pluginval's macOS release binary on Intel.** If `pluginval_macOS.zip` v1.0.4 has no x86_64 slice, the workflow
   builds the tag from source (`--recurse-submodules`: pluginval's own JUCE submodule): slower (about 10 min) and never
   exercised. Pin `PLUGINVAL_SHA256` after the first run.
2. **The wrapper tests on a macOS runner** open real windows (editor tests, snapshots); the runner has a window server,
   but a headless session could refuse. If so, the snapshots step needs `--no-editor`-style splitting.
3. **Universal build time** on a 4-core Intel runner: JUCE twice (bundle Universal + tests x86_64); the job timeout is 150
   min.
4. **`juce_vst3_helper`** is found by name in the build tree; JUCE 8.0.8 builds it for the manifest step. If it is built
   for one architecture only, the load check of the x86_64 slice still works (native).
5. **The vendor-folder rename** on the runner assumes `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE` does not exist before
   the first install (the planted "older copy" creates it first, then the test renames it). If the runner image already
   holds RECORDMIXDIE plug-ins (it does not), they move with the rename.
6. **`compile_commands.json`** is produced by the Makefile generator (the default); with Xcode it would not be.
7. Everything about the first real run (paths, timing, permissions) is unobserved: read `logs/` on the `installers`
   branch, fix, push.
