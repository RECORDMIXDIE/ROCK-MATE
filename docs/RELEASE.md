# ROCK-MATE — the release route: workflow, installer, installation and host visibility

UX designer (owner of the shell and the macOS release route), 15 Dec 2026. Adapted from the JIVA route (whose native
workflow never ran) to the runner that starts for this public repository: **`macos-15-intel`** (lead's probe: macOS
15.8.3, x86_64, Intel Core i7-8700B; `macos-15` and `macos-14` jobs stayed queued). How to build and test on Linux:
`SHELL_NOTES.md` section 12. Nothing here says how ROCK-MATE sounds.

**Read this first.**

- **Route changed (user's decision, 15 Dec 2026): the package is cross-built on Linux (section 7)**, as JIVA 0.1.0
  PREVIEW was; GitHub's macOS runners stopped being acquired. Sections 3 and 6 describe the native workflow, kept for
  reference (it ran green on 14ea8c7 and measured the editor's cost on the Intel runner at 1d7d018).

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

## 7. Cross-build route (Linux; the user's decision of 15 Dec 2026: "Just build it here, forget Github")

GitHub's macOS runners stopped being acquired. ROCK-MATE is now cross-built on the Linux team machine exactly as JIVA
0.1.0 PREVIEW was (JIVA `docs/RELEASE.md` section 7): the same toolchain file, availability shim, seal, packager and
inspector, renamed. The macOS SDK is the one the user supplied (macOS 13.3), unpacked outside the repository
(`/home/claude/sdk/MacOSX13.3.sdk`); it is never copied or committed.

```sh
# tools: Ubuntu clang / LLD 18.1.3 (clang-18 finds ld64.lld in /usr/lib/llvm-18/bin), llvm-lipo/nm/otool 18, CMake, Ninja,
#        Python 3, JUCE 8.0.8 (../vendor/JUCE or RM_JUCE_DIR), bomutils (github.com/hogliux/bomutils, commit c247002,
#        built with make in ../bomutils) for mkbom / ls4mkbom / dumpbom
scripts/release_cross_on_linux.sh /home/claude/sdk/MacOSX13.3.sdk            # -> ../deliver/<package> and <package>.logs/
```

One command runs, in order (each step stops the run on a failure):

| Step | Script | What it does / checks |
|---|---|---|
| Build | `scripts/cross_build_macos_on_linux.sh` with `cmake/toolchain-macos-cross.cmake` | one tree per architecture (`x86_64-apple-macos11.0`, `arm64-apple-macos11.0`), Release, LTO on, the engine `-O2 -ffp-contract=off` (the repository's CMake, unchanged), LLD with `-adhoc_codesign`, **`-lSystem -framework Foundation` first** (JIVA's link-order lesson: otherwise LLD binds `exp2` / `log2` to CoreServices and the `NSURLSession` classes to CFNetwork, where Apple's linker binds them to libSystem and Foundation). JUCE's `moduleinfo.json` step is off (it runs a Mac program); `cmake/compat/macos_availability_shim.c` supplies the two functions behind `@available`. `llvm-lipo -create` joins the slices; `ENGINE_SOURCE.txt` is copied into `Contents/Resources`; the two slices' bundles must agree outside the binary |
| Seal | `scripts/adhoc_seal_bundle_on_linux.py` (JIVA's, unchanged but for its usage line) | replaces the linker's signature in each slice with a bundle-level ad hoc signature (CodeDirectory 0x20400, SHA-256, identifier `com.recordmixdie.rockmate`, special slots Info.plist / requirements / CodeResources) and writes `Contents/_CodeSignature/CodeResources`. Validated byte-identical against Apple's `codesign` on EARSHOT's seven bundles (JIVA's notes); it refuses a layout it was not validated for |
| Slices | `scripts/check_slices_on_linux.py` (LLVM tools) | per slice: `_GetPluginFactory`, `_bundleEntry`, `_bundleExit` exported; `LC_BUILD_VERSION` macOS, minos 11.0; exactly the 24 libraries a native JUCE 8 VST3 links (EARSHOT's set, as JIVA's: libSystem, libc++, libobjc and 21 frameworks, Metal and MetalKit weakly); `exp2` / `log2` bound to libSystem and `NSURLSession` to Foundation; weak imports only libc++'s and `kIOMainPortDefault`; no `LC_RPATH`, no build path; `Instrument|Drum`, `ROCK-MATE`, `RECORDMIXDIE` and the bundle id in the binary. Writes each slice's imports (symbol, library) for comparison |
| Package | `scripts/package_installer_on_linux.sh` + `scripts/make_pkg_on_linux.py` + bomutils' `mkbom` | refuses an unsealed bundle, an ENGINE.txt that disagrees with ENGINE_SOURCE.txt, a non-OPTIMISED engine (unless `RM_ROUTE_TEST=1`), a FULL editor without the font licences. Payload `ROCK-MATE.vst3` (root:wheel, 755/644), install location `/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE`, identifier `com.recordmixdie.rockmate.vst3.pkg`, not relocatable (no `<bundle>` element), the **same** `scripts/pkg/preinstall` and `postinstall` as the native route |
| Inspect | `scripts/inspect_pkg_on_linux.py` | the package read back: xar header and checksums, the four members, PackageInfo (identifier, version, install location, root, not relocatable, scripts), both scripts byte-identical to `scripts/pkg/*`, `sh -n`, never failing the install, the preinstall removing only the bundle and name-guarded stray copies, the postinstall verifying first and re-signing only as the fallback; payload paths, owners, modes; Info.plist; ENGINE.txt = the recorded kind, EDITOR FULL, both licences; each slice (MH_BUNDLE, minos 11.0, entry points, system libraries only); the signature arithmetic (every code-page hash, the three bound hashes, every file of the resource seal); the payload equal to the built bundle byte for byte; the Bom (two readers) |

**Comparison with ROCK-MATE's own native build.** The `installers` branch holds packages the GitHub workflow built
natively (Xcode, Apple's `ld`, codesign-verified, loaded by pluginval on the Intel runner). The newest (1d7d018) serves
as the reference for the imports; once per reference:

```sh
git fetch origin installers
git show "origin/installers:1d7d0182495dc3fcca1b0170440ecf4a343b5c58/dist/RECORDMIXDIE_ROCK-MATE_0.1.0_macOS_Universal_PREVIEW.pkg" > ../native-ref/native.pkg
python3 -I scripts/inspect_pkg_on_linux.py ../native-ref/native.pkg ../native-ref/x --version 0.1.0          # 0 failed on it too
python3 -I scripts/check_slices_on_linux.py ../native-ref/x/payload/ROCK-MATE.vst3/Contents/MacOS/ROCK-MATE --imports-out ../native-ref/native-imports
RM_NATIVE_IMPORTS=$PWD/../native-ref/native-imports scripts/release_cross_on_linux.sh /home/claude/sdk/MacOSX13.3.sdk
```

**Route test, 15 Dec 2026** (a `git archive` of e7021fc plus these route files; the working tree itself did not link
then: contract rev. 5's `Engine::latencySamplesForMode` is declared and used by the shell, implemented by the stub, not yet
by the OPTIMISED engine in `dsp/`): both architectures compiled and linked with no warning; sealed (cdhash x86_64
`8d49aa0f…`, arm64 `2832c016…`); slice checks 0 failed (24 libraries, the native set; minos 11.0; entry points; weak
imports libc++'s and `kIOMainPortDefault` only); **every import shared with the native build is bound to the same
library: 836 of 845 (x86_64), 832 of 840 (arm64)**. Only in the cross build: two libc++ `std::string` constructors (as
JIVA) and C99 maths in libSystem (`atanf`, `cbrt`, `log1p`, `logb`, `lroundf`, `scalbn`, `__exp10f`); only in the native
build: Apple Clang's compiler-runtime and Objective-C helpers (`objc_opt_*`, `___chkstk_darwin`,
`_availability_version_check`, ...). Package inspection: **107 checks, 0 failed**. Logs beside the package
(`<package>.logs/`).

**What Linux cannot check** (nothing built here runs here):
- `codesign --verify` by macOS itself, Gatekeeper and the kernel's acceptance of the seal (the inspector does the
  arithmetic of `codesign --verify`, not Apple's verifier). If macOS rejects the seal, the postinstall re-signs ad hoc
  and logs "path taken: RE-SIGN ATTEMPT".
- Loading: dyld resolving the imports on macOS 12, the VST3 factory, Live's scan, the editor drawing, the sound. The
  import comparison stands on EARSHOT's native binary having loaded on the artist's Mac (JIVA's evidence).
- `Contents/Resources/moduleinfo.json` is absent (JUCE writes it by running a Mac program): a host then asks the
  plug-in's factory, as for the catalogue's other cross-built plug-ins.
- The arm64 slice is compiled and inspected only (as on the native route).
- The differences from a native package (Mach-O laid out by LLD and SDK 13.3; xar members stored uncompressed; no
  `<bundle>` element in PackageInfo) are JIVA's, listed in its `docs/RELEASE.md` section 7.

**Diagnosing an installation on the artist's Mac**: the report command of section 5 (also in `USER_NOTES.md`) works for
a cross-built package unchanged; its install log names the path the postinstall took.
