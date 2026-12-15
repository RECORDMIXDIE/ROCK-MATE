#!/usr/bin/env bash
# The checks deliberately pass a test's status to check() ("[ ... ]; check $? text"), and the vendor folder's exact
# spelling can only be read from a directory listing (ls | grep -x on one known name):
# shellcheck disable=SC2319,SC2010,SC2012,SC2181
# Installs the ROCK-MATE package on THIS Mac and verifies the INSTALLED result (the GitHub workflow runs this on its runner).
# RECORDMIXDIE. Adapted from the JIVA route for a NATIVE Intel runner (macos-15-intel): the x86_64 slice is loaded and
# validated natively; the arm64 slice is compiled and inspected (lipo, otool, nm, codesign) but cannot be executed there.
#
#   scripts/verify_install_macos.sh "<package.pkg>" <version> "<evidence.txt>" "<juce_vst3_helper>" "<pluginval binary>"
#   scripts/verify_install_macos.sh --installed-only <version> "<evidence.txt>" ["<juce_vst3_helper>" ["<pluginval>"]]
#
# The first form needs sudo without a password (a CI runner). The pluginval argument must be given, but the file need
# not exist: without it every other check still runs and "pluginval available" is counted as a FAILED check (a missing
# validator must never pass for a validated plug-in, and must never hide the rest of the evidence). It
#   1. plants a deliberately broken "older copy" at the install path (wrong owner, a stale file, a junk binary, a
#      quarantine attribute), so that the installation has something to replace; renames the vendor folder to a wrong
#      case ("RecordMixDie") and plants stray copies in a misspelled vendor folder ("Record Mix Die") and directly in
#      /Library/Audio/Plug-Ins/VST3, as earlier hand installations might have left them (master BR03);
#   2. installs the package with /usr/sbin/installer;
#   3. checks the installed bundle: place, owner and permissions, no stale file, no quarantine attribute, complete
#      structure, Info.plist, both architectures and each slice's minimum macOS, system libraries only, VST3 entry
#      points, resource seal (codesign --verify --deep --strict), the category in moduleinfo.json, the receipt, and that
#      no second copy exists where a host would look;
#   4. LOADS the slice of this machine's architecture of the installed bundle with JUCE's VST3 manifest helper, which
#      opens the bundle, asks its factory for the classes and prints them (name, vendor, sub-categories as the slice
#      itself reports them); the other slice is inspected only;
#   5. runs pluginval (strictness 8) on the installed copy, natively;
#   (2b) reads the package scripts' own log (/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log): the postinstall's re-sign of
#      the installed bundle must be reported there as done, verified and without any ERROR line;
#   6. spoils the installed copy and installs again from a copy of the package that carries a quarantine attribute (as a
#      browser download would), and checks again that the result is clean.
# The second form installs nothing and needs no sudo: it runs steps 3 to 5 on whatever is installed (for diagnosing a Mac)
# and reads the install log of the last installation on that Mac in the same way (a failed re-sign there is a FAILED check).
#
# Everything is written to the evidence file and to standard output. Exit status 0 only when every check passed.
# What this cannot show: Gatekeeper's dialog on a downloaded package, macOS 12, the arm64 slice running, any DAW.
set -uo pipefail

NAME="ROCK-MATE"
BUNDLE_NAME="$NAME.vst3"
BUNDLE_ID="com.recordmixdie.rockmate"
PKG_IDENTIFIER="com.recordmixdie.rockmate.vst3.pkg"
VENDOR_DIR="/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE"
DEST="$VENDOR_DIR/$BUNDLE_NAME"
BIN="$DEST/Contents/MacOS/$NAME"
MAX_MINOS_MAJOR=12            # the artist's Mac runs macOS 12: no slice may ask for more
WANT_MINOS="11.0"             # what the build sets (CMAKE_OSX_DEPLOYMENT_TARGET)
STRICTNESS=8

INSTALL=1
if [ "${1:-}" = "--installed-only" ]; then INSTALL=0; PKG=""; shift
else PKG="${1:-}"; shift || true; fi
VERSION="${1:-}"; EVIDENCE="${2:-}"; HELPER="${3:-}"; PLUGINVAL="${4:-}"
if [ -z "$VERSION" ] || [ -z "$EVIDENCE" ] || { [ $INSTALL -eq 1 ] && { [ -z "$PKG" ] || [ -z "$HELPER" ] || [ -z "$PLUGINVAL" ]; }; }; then
    sed -n '2,6p' "$0" >&2; exit 2
fi
[ "$(uname -s)" = "Darwin" ] || { echo "verify_install: macOS only" >&2; exit 2; }
if [ $INSTALL -eq 1 ]; then
    [ -f "$PKG" ] || { echo "verify_install: no package at $PKG" >&2; exit 2; }
    [ -x "$HELPER" ] || { echo "verify_install: no VST3 helper at $HELPER" >&2; exit 2; }
    [ -x "$PLUGINVAL" ] || echo "verify_install: no pluginval at $PLUGINVAL: the other checks run, the pluginval check FAILS" >&2
fi

mkdir -p "$(dirname "$EVIDENCE")"
: > "$EVIDENCE"
EVDIR="$(cd "$(dirname "$EVIDENCE")" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
FAILS=0
say()   { printf '%s\n' "$*" | tee -a "$EVIDENCE"; }
head1() { say ""; say "==== $*"; }
check() { # check <status> <text>
    if [ "$1" -eq 0 ]; then say "pass  $2"; else say "FAIL  $2"; FAILS=$((FAILS + 1)); fi
}
run()   { # run <command...>: the command and its output go to the evidence
    say "\$ $*"
    "$@" 2>&1 | tee -a "$EVIDENCE"
    return "${PIPESTATUS[0]}"
}

NATIVE="$(uname -m)"
say "ROCK-MATE $VERSION (RECORDMIXDIE): installation check on $(sw_vers -productName) $(sw_vers -productVersion) ($(sw_vers -buildVersion)), $NATIVE"
say "processor: $(sysctl -n machdep.cpu.brand_string 2>/dev/null)"
say "date (UTC): $(date -u '+%Y-%m-%d %H:%M:%S')"
say "native architecture: $NATIVE (the other slice of the Universal binary is inspected, not executed)"
if [ $INSTALL -eq 1 ]; then
    say "package: $PKG"
    say "package sha256: $(shasum -a 256 "$PKG" | cut -d' ' -f1)"
fi

# ---------------------------------------------------------------------------------------------------------------------
verify_installed() { # verify_installed <label> ; uses $PAYLOAD (an expanded payload bundle to compare with) when set
    local label="$1" x

    head1 "$label: place, owner, permissions"
    [ -d "$DEST" ]; check $? "the bundle is at $DEST"
    [ -d "$DEST" ] || return
    run ls -ld /Library/Audio/Plug-Ins /Library/Audio/Plug-Ins/VST3 "$VENDOR_DIR" "$DEST"
    run ls -lR "$DEST"
    x="$(find "$DEST" \( ! -user root -o ! -group wheel \) -print)"
    [ -z "$x" ]; check $? "every file and folder of the bundle is owned by root:wheel${x:+ (not: $x)}"
    x="$(find "$DEST" -perm +022 -print)"
    [ -z "$x" ]; check $? "nothing in the bundle is writable by group or others${x:+ (writable: $x)}"
    x="$(find "$DEST" -type f ! -perm -444 -print; find "$DEST" -type d ! -perm -555 -print)"
    [ -z "$x" ]; check $? "every file is readable and every folder searchable by any user${x:+ (not: $x)}"
    [ "$(stat -f '%Sp' "$BIN")" = "-rwxr-xr-x" ]; check $? "the binary's mode is rwxr-xr-x ($(stat -f '%Sp %Su:%Sg' "$BIN"))"
    x="$(stat -f '%Sp' "$VENDOR_DIR")"
    case "$x" in d??x??x??x) check 0 "the vendor folder can be entered by any user ($x $(stat -f '%Su:%Sg' "$VENDOR_DIR"))" ;;
                 *) check 1 "the vendor folder can be entered by any user ($x)" ;; esac
    sudo -n -u nobody /bin/cat "$BIN" > /dev/null 2>&1 || /bin/cat "$BIN" > /dev/null 2>&1
    check $? "the binary can be read without privileges"

    head1 "$label: nothing left over, no quarantine"
    x="$(find "$DEST" -name 'STALE*' -print)"
    [ -z "$x" ]; check $? "no file of the previous copy is left inside the bundle${x:+ (left: $x)}"
    say "\$ xattr -lr \"$DEST\"   (extended attributes; nothing below means none)"
    xattr -lr "$DEST" 2>&1 | tee -a "$EVIDENCE" > "$WORK/xattr.txt"
    ! grep -q "com.apple.quarantine" "$WORK/xattr.txt"; check $? "no com.apple.quarantine attribute anywhere in the bundle"
    if [ -s "$WORK/xattr.txt" ]; then say "note  the bundle has extended attributes other than quarantine (listed above; for information)"
    else say "note  the bundle has no extended attributes at all"; fi

    head1 "$label: structure"
    for x in Contents/Info.plist Contents/PkgInfo "Contents/MacOS/$NAME" Contents/Resources/moduleinfo.json \
             Contents/Resources/ENGINE.txt Contents/Resources/EDITOR.txt Contents/Resources/ENGINE_SOURCE.txt \
             Contents/Resources/OFL-archivo.txt Contents/Resources/OFL-ibmplexmono.txt \
             Contents/_CodeSignature/CodeResources; do
        [ -f "$DEST/$x" ]; check $? "has $x"
    done
    x="$(cat "$DEST/Contents/PkgInfo" 2>/dev/null)"
    [ "$x" = "BNDL????" ]; check $? "PkgInfo reads BNDL???? (\"$x\")"
    x="$(cd "$DEST/Contents" && find . -type f | LC_ALL=C sort | tr '\n' ' ')"
    say "files: $x"
    [ "$(find "$DEST/Contents/MacOS" -type f | wc -l | tr -d ' ')" = "1" ]; check $? "Contents/MacOS holds exactly one file"
    say "engine: $(cat "$DEST/Contents/Resources/ENGINE.txt" 2>/dev/null)  editor: $(cat "$DEST/Contents/Resources/EDITOR.txt" 2>/dev/null)  engine source: $(sed -n 's/^kind: *//p' "$DEST/Contents/Resources/ENGINE_SOURCE.txt" 2>/dev/null)"
    if [ -n "${PAYLOAD:-}" ] && [ -d "$PAYLOAD" ]; then
        run diff -r -x "$NAME" -x _CodeSignature "$PAYLOAD" "$DEST"
        check $? "every installed file outside the binary and the seal equals the package's payload byte for byte"
        if cmp -s "$PAYLOAD/Contents/MacOS/$NAME" "$BIN"; then say "note  the installed binary is byte-identical to the payload's (the postinstall's re-seal reproduced the same signature)"
        else say "note  the installed binary differs from the payload's in its signature bytes only if the checks below pass (the postinstall re-seals it)"; fi
        x="$(dwarfdump --uuid "$PAYLOAD/Contents/MacOS/$NAME" 2>/dev/null | awk '{print $2, $3}' | LC_ALL=C sort)"
        [ -n "$x" ] && [ "$x" = "$(dwarfdump --uuid "$BIN" 2>/dev/null | awk '{print $2, $3}' | LC_ALL=C sort)" ]
        check $? "the installed binary's Mach-O UUIDs are the payload's ($(echo "$x" | tr '\n' ' '))"
    fi

    head1 "$label: Info.plist"
    run plutil -p "$DEST/Contents/Info.plist"
    pl() { /usr/libexec/PlistBuddy -c "Print :$1" "$DEST/Contents/Info.plist" 2>/dev/null; }
    [ "$(pl CFBundleExecutable)" = "$NAME" ]; check $? "CFBundleExecutable = $NAME"
    [ "$(pl CFBundleIdentifier)" = "$BUNDLE_ID" ]; check $? "CFBundleIdentifier = $BUNDLE_ID"
    [ "$(pl CFBundleName)" = "$NAME" ]; check $? "CFBundleName = $NAME"
    [ "$(pl CFBundlePackageType)" = "BNDL" ]; check $? "CFBundlePackageType = BNDL"
    [ "$(pl CFBundleShortVersionString)" = "$VERSION" ] && [ "$(pl CFBundleVersion)" = "$VERSION" ]
    check $? "CFBundleShortVersionString and CFBundleVersion = $VERSION ($(pl CFBundleShortVersionString), $(pl CFBundleVersion))"
    x="$(pl LSMinimumSystemVersion)"
    if [ -n "$x" ]; then
        [ "${x%%.*}" -le "$MAX_MINOS_MAJOR" ]; check $? "LSMinimumSystemVersion $x is not above macOS $MAX_MINOS_MAJOR"
    else say "note  Info.plist has no LSMinimumSystemVersion (the Mach-O load commands below carry the minimum)"; fi

    head1 "$label: the binary"
    run file "$BIN"
    local archs; archs="$(lipo -archs "$BIN" 2>&1)"
    say "lipo -archs: $archs"
    case " $archs " in *" x86_64 "*) check 0 "x86_64 (Intel) slice present" ;; *) check 1 "x86_64 (Intel) slice present" ;; esac
    case " $archs " in *" arm64 "*) check 0 "arm64 (Apple silicon) slice present" ;; *) check 1 "arm64 (Apple silicon) slice present" ;; esac
    local a minos
    for a in x86_64 arm64; do
        case " $archs " in *" $a "*) ;; *) continue ;; esac
        minos="$(otool -arch "$a" -l "$BIN" | awk '/LC_BUILD_VERSION/{b=1} b && /minos/{print $2; exit} /LC_VERSION_MIN_MACOSX/{v=1} v && /^ *version/{print $2; exit}')"
        say "$a: minimum macOS $minos; $(otool -arch "$a" -l "$BIN" | awk '/LC_BUILD_VERSION/{b=1} b && /sdk/{print "built with SDK " $2; exit}')"
        [ "$minos" = "$WANT_MINOS" ]; check $? "$a: minimum macOS is $WANT_MINOS (got $minos)"
        [ -n "$minos" ] && [ "${minos%%.*}" -le "$MAX_MINOS_MAJOR" ]; check $? "$a: loads on macOS $MAX_MINOS_MAJOR (minimum $minos is not above $MAX_MINOS_MAJOR.0)"
        [ "$(otool -arch "$a" -hv "$BIN" | awk 'END{print $5}')" = "BUNDLE" ]; check $? "$a: Mach-O file type is BUNDLE (a loadable plug-in)"
        say "\$ otool -arch $a -L"
        otool -arch "$a" -L "$BIN" 2>&1 | tail -n +2 | tee -a "$EVIDENCE" > "$WORK/libs.txt"
        ! grep -E '^[[:space:]]' "$WORK/libs.txt" | grep -v -E '^[[:space:]]+(/System/Library/|/usr/lib/)' | grep -q .
        check $? "$a: links only system libraries ($(grep -c . "$WORK/libs.txt"))"
        for x in _GetPluginFactory _bundleEntry _bundleExit; do
            nm -gU -arch "$a" "$BIN" 2>/dev/null | grep -q " $x\$"; check $? "$a: exports $x"
        done
    done

    head1 "$label: signature"
    run codesign -dv --verbose=4 "$DEST"
    codesign -dv --verbose=4 "$DEST" > "$WORK/cs.txt" 2>&1
    grep -q "^Signature=adhoc" "$WORK/cs.txt"; check $? "the bundle's signature is ad hoc (no Developer ID; not notarised)"
    grep -q "^Identifier=$BUNDLE_ID\$" "$WORK/cs.txt"; check $? "signing identifier is $BUNDLE_ID"
    grep -q "Sealed Resources version=2" "$WORK/cs.txt"; check $? "the bundle carries a resource seal (bundle-level signature, not only the linker's per-binary one)"
    run codesign --verify --deep --strict --verbose=2 "$DEST"
    check $? "codesign --verify --deep --strict accepts the installed bundle"
    for a in x86_64 arm64; do
        case " $archs " in *" $a "*) ;; *) continue ;; esac
        codesign --verify --strict --architecture "$a" "$DEST" > /dev/null 2>&1; check $? "$a: slice signature verifies"
    done
    say "\$ spctl --assess --type install <package>   (information only: an unsigned package is expected to be rejected by Gatekeeper's assessment)"
    if [ -n "$PKG" ]; then spctl --assess --type install -vv "$PKG" 2>&1 | tee -a "$EVIDENCE"; fi

    head1 "$label: category (moduleinfo.json as installed)"
    run cat "$DEST/Contents/Resources/moduleinfo.json"
    say ""
    check_moduleinfo "$DEST/Contents/Resources/moduleinfo.json" "installed moduleinfo.json"

    head1 "$label: receipt and other copies"
    if [ $INSTALL -eq 1 ]; then
        run pkgutil --pkg-info "$PKG_IDENTIFIER"
        pkgutil --pkg-info "$PKG_IDENTIFIER" > "$WORK/receipt.txt" 2>&1
        grep -q "^version: $VERSION\$" "$WORK/receipt.txt"; check $? "receipt $PKG_IDENTIFIER, version $VERSION"
        grep -q -E "^location: /?Library/Audio/Plug-Ins/VST3/RECORDMIXDIE/?\$" "$WORK/receipt.txt" && grep -q "^volume: /\$" "$WORK/receipt.txt"
        check $? "receipt location /Library/Audio/Plug-Ins/VST3/RECORDMIXDIE"
        pkgutil --files "$PKG_IDENTIFIER" | grep -qxF "$BUNDLE_NAME/Contents/MacOS/$NAME"; check $? "the receipt lists $BUNDLE_NAME/Contents/MacOS/$NAME"
    else
        run pkgutil --pkg-info "$PKG_IDENTIFIER" || say "note  no receipt for $PKG_IDENTIFIER"
    fi
    say "\$ find /Library/Audio/Plug-Ins ~/Library/Audio/Plug-Ins -name '$NAME*.vst3'   (every copy a host could scan)"
    find /Library/Audio/Plug-Ins "$HOME/Library/Audio/Plug-Ins" -name "$NAME*.vst3" -maxdepth 4 2>/dev/null | tee -a "$EVIDENCE" > "$WORK/copies.txt"
    [ "$(cat "$WORK/copies.txt")" = "$DEST" ]; check $? "exactly one copy exists where hosts look, and it is the installed one"
}

check_moduleinfo() { # check_moduleinfo <file> <label>: the audio class is an instrument
    local f="$1" label="$2" flat audio
    flat="$(tr -d ' \n\r\t' < "$f" 2>/dev/null)"
    # the first class block: the audio module class
    audio="$(printf '%s' "$flat" | sed -n 's/.*\({"CID":"[0-9A-F]*","Category":"AudioModuleClass"[^}]*\)}.*/\1/p')"
    [ -n "$audio" ]; check $? "$label: has an Audio Module Class"
    case "$audio" in *'"Name":"ROCK-MATE"'*) check 0 "$label: the audio class is named ROCK-MATE" ;; *) check 1 "$label: the audio class is named ROCK-MATE" ;; esac
    case "$audio" in *'"Vendor":"RECORDMIXDIE"'*) check 0 "$label: vendor RECORDMIXDIE" ;; *) check 1 "$label: vendor RECORDMIXDIE" ;; esac
    case "$audio" in *'"SubCategories":["Instrument","Drum"'*) check 0 "$label: sub-categories Instrument, Drum (an INSTRUMENT, not an effect)" ;;
                     *) check 1 "$label: sub-categories Instrument, Drum (got: $(printf '%s' "$audio" | sed -n 's/.*\("SubCategories":\[[^]]*\]\).*/\1/p'))" ;; esac
    case "$audio" in *'"Fx"'*) check 1 "$label: not categorised as Fx" ;; *) check 0 "$label: not categorised as Fx" ;; esac
    case "$audio" in *"\"Version\":\"$VERSION\""*) check 0 "$label: class version $VERSION" ;; *) check 1 "$label: class version $VERSION" ;; esac
}

load_slices() { # the installed bundle is opened by a process of this machine's architecture, which asks its factory for the classes
    local label="$1" a out other
    head1 "$label: loading the INSTALLED bundle (JUCE's VST3 manifest helper opens it and queries its factory)"
    if [ -z "$HELPER" ] || [ ! -x "$HELPER" ]; then say "note  no VST3 helper given: the bundle was NOT loaded"; [ $INSTALL -eq 0 ]; check $? "VST3 helper available"; return; fi
    say "helper: $HELPER ($(lipo -archs "$HELPER" 2>&1))"
    a="$NATIVE"
    other=arm64; [ "$a" = arm64 ] && other=x86_64
    out="$WORK/moduleinfo.$a.json"; rm -f "$out"
    if ! lipo -archs "$HELPER" 2>/dev/null | grep -qw "$a"; then check 1 "$a: the helper has a $a slice"; return; fi
    say "\$ arch -$a juce_vst3_helper -create -version $VERSION -path \"$DEST\" -output moduleinfo.$a.json"
    /usr/bin/arch "-$a" "$HELPER" -create -version "$VERSION" -path "$DEST" -output "$out" 2>&1 | tee -a "$EVIDENCE"
    [ "${PIPESTATUS[0]}" -eq 0 ] && [ -s "$out" ]; check $? "$a: the installed bundle loaded in a $a process and its factory answered"
    if [ -s "$out" ]; then
        say "$a reports: $(tr -d ' \n\r\t' < "$out" | sed -n 's/.*"Category":"AudioModuleClass","Name":"\([^"]*\)","Vendor":"\([^"]*\)","Version":"\([^"]*\)","SDKVersion":"\([^"]*\)","SubCategories":\[\([^]]*\)\].*/name \1, vendor \2, version \3, SDK \4, sub-categories \5/p')"
        check_moduleinfo "$out" "$a slice, as loaded"
        cmp -s "$out" "$DEST/Contents/Resources/moduleinfo.json"; check $? "$a: what the loaded slice reports equals the installed moduleinfo.json"
    fi
    say "note  $other: this machine is $NATIVE; the $other slice was compiled and is inspected above (lipo, otool, nm, codesign) but NOT executed here"
}

run_pluginval() { # pluginval on the installed copy, natively (this machine's architecture)
    local label="$1" log code
    head1 "$label: pluginval (strictness $STRICTNESS) on the INSTALLED copy"
    if [ -z "$PLUGINVAL" ] || [ ! -x "$PLUGINVAL" ]; then
        say "note  no pluginval at \"$PLUGINVAL\": pluginval was NOT RUN on the installed copy"
        [ $INSTALL -eq 0 ]; check $? "pluginval available (NOT RUN: the installed copy was not validated by pluginval)"; return
    fi
    say "pluginval: $("$PLUGINVAL" --version 2>&1 | head -n 1) ($(lipo -archs "$PLUGINVAL" 2>&1))"
    log="$EVDIR/pluginval-installed-$NATIVE.txt"
    say "\$ pluginval --strictness-level $STRICTNESS --validate-in-process --timeout-ms 300000 --validate \"$DEST\"   (full log: $(basename "$log"))"
    "$PLUGINVAL" --strictness-level "$STRICTNESS" --validate-in-process --timeout-ms 300000 \
        --output-dir "$EVDIR/pluginval-installed-$NATIVE" --validate "$DEST" > "$log" 2>&1
    code=$?
    grep -E "^(Started validating|Num plugins found|Testing plugin|SUCCESS|FAIL|!!!)" "$log" | head -n 20 | tee -a "$EVIDENCE"
    say "... $(grep -c '^Completed tests in' "$log") test groups completed; last line: $(tail -n 1 "$log")"
    [ $code -eq 0 ]; check $? "pluginval ($NATIVE, strictness $STRICTNESS) passed on the installed copy (exit $code)"
}

check_install_log() { # check_install_log <label>: what the package's own scripts reported during the LAST installation
    local label="$1" log="/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log" from
    head1 "$label: the package scripts' log ($log)"
    if [ ! -r "$log" ]; then
        say "note  no readable install log at $log"
        check 1 "the install log exists (without it, whether the postinstall's re-sign succeeded is NOT KNOWN)"; return
    fi
    # the last installation = from the last "preinstall started" line to the end
    from="$(grep -n "preinstall started" "$log" | tail -n 1 | cut -d: -f1)"
    tail -n "+${from:-1}" "$log" 2>&1 | tee -a "$EVIDENCE" > "$WORK/installlog.txt"
    grep -q "postinstall started" "$WORK/installlog.txt"; check $? "the postinstall ran"
    # The package carries the bundle sealed, so the normal path verifies and signs nothing; a re-sign is the fallback.
    if grep -q "path taken: ARRIVED SEALED" "$WORK/installlog.txt"; then
        check 0 "the bundle arrived sealed and the postinstall signed nothing (its log says: path taken: ARRIVED SEALED)"
    else
        grep -q "re-sign: OK (codesign exit 0): bundle sealed (ad hoc): $DEST" "$WORK/installlog.txt"
        check $? "the bundle did not verify as installed and the postinstall re-signed it (its log says: re-sign: OK)"
    fi
    grep -q "verify: OK (codesign exit 0): the installed bundle verifies" "$WORK/installlog.txt"
    check $? "the postinstall verified the installed bundle (its log says: verify: OK)"
    ! grep -q "RE-SIGN FAILED" "$WORK/installlog.txt"; check $? "the install log holds no RE-SIGN FAILED line"
    ! grep -q "ERROR" "$WORK/installlog.txt"; check $? "the install log holds no ERROR line"
    grep -q "postinstall finished: OK (0 errors)" "$WORK/installlog.txt"; check $? "the postinstall's last line is: postinstall finished: OK (0 errors)"
}

# ---------------------------------------------------------------------------------------------------------------------
if [ $INSTALL -eq 0 ]; then
    PAYLOAD=""
    check_install_log "INSTALLED COPY"
    verify_installed "INSTALLED COPY"
    load_slices "INSTALLED COPY"
    run_pluginval "INSTALLED COPY"
    head1 "RESULT"
    say "$FAILS check(s) failed"
    [ $FAILS -eq 0 ]; exit $?
fi

head1 "the package"
run pkgutil --expand-full "$PKG" "$WORK/expanded"
check $? "the package expands"
PAYLOAD="$(find "$WORK/expanded" -type d -name "$BUNDLE_NAME" | head -n 1)"
[ -n "$PAYLOAD" ] && [ -f "$PAYLOAD/Contents/MacOS/$NAME" ]; check $? "its payload holds $BUNDLE_NAME/Contents/MacOS/$NAME"
run cat "$WORK/expanded/PackageInfo"
say "scripts in the package: $(ls "$WORK/expanded/Scripts" 2>/dev/null | tr '\n' ' ')"
run pkgutil --check-signature "$PKG" || say "note  the package is not signed (expected: no Developer ID Installer certificate is used)"

head1 "BEFORE: a deliberately broken older copy is planted at the install path"
run ls -ld /Library/Audio/Plug-Ins /Library/Audio/Plug-Ins/VST3 "$VENDOR_DIR"
sudo -n true 2>/dev/null; check $? "sudo works without a password (needed to install)"
sudo rm -rf "$DEST"
sudo mkdir -p "$DEST/Contents/MacOS" "$DEST/Contents/Resources"
printf 'this is not a plug-in\n' | sudo tee "$DEST/Contents/MacOS/$NAME" > /dev/null
printf 'left over from an older version\n' | sudo tee "$DEST/Contents/Resources/STALE_FROM_OLD_VERSION.txt" > /dev/null
sudo mkdir -p "$DEST/Contents/Resources/STALE_FOLDER"
printf 'x\n' | sudo tee "$DEST/Contents/Resources/STALE_FOLDER/STALE.txt" > /dev/null
sudo /usr/libexec/PlistBuddy -c "Add :CFBundleShortVersionString string 0.0.1" -c "Add :CFBundleIdentifier string $BUNDLE_ID" \
    -c "Add :CFBundleExecutable string $NAME" "$DEST/Contents/Info.plist" > /dev/null
sudo chown -R "$(id -un):staff" "$DEST"
sudo chmod -R a+rwX "$DEST"
sudo xattr -w com.apple.quarantine "0083;00000000;Safari;" "$DEST" "$DEST/Contents/MacOS/$NAME" "$DEST/Contents/Info.plist"
run ls -lR@ "$DEST"
[ -f "$DEST/Contents/Resources/STALE_FROM_OLD_VERSION.txt" ] && xattr -p com.apple.quarantine "$DEST" > /dev/null 2>&1
check $? "(setup) the planted copy is there: version 0.0.1, owner $(id -un):staff, world-writable, quarantined, with stale files"

head1 "BEFORE: a wrong-case vendor folder and stray copies in misspelled places (master BR03)"
CASE_INSENSITIVE=0
if [ -d "/Library/Audio/Plug-Ins/VST3/recordmixdie" ]; then CASE_INSENSITIVE=1; fi
say "this volume is case-$([ $CASE_INSENSITIVE -eq 1 ] && echo INsensitive || echo sensitive)"
if [ $CASE_INSENSITIVE -eq 1 ]; then
    sudo mv "$VENDOR_DIR" "/Library/Audio/Plug-Ins/VST3/.rmd-tmp" && sudo mv "/Library/Audio/Plug-Ins/VST3/.rmd-tmp" "/Library/Audio/Plug-Ins/VST3/RecordMixDie"
    [ "$(ls /Library/Audio/Plug-Ins/VST3 | grep -i -x recordmixdie)" = "RecordMixDie" ]; check $? "(setup) the vendor folder is now spelled RecordMixDie"
fi
STRAY_DIR="/Library/Audio/Plug-Ins/VST3/Record Mix Die"
for stray in "$STRAY_DIR/$BUNDLE_NAME" "/Library/Audio/Plug-Ins/VST3/$BUNDLE_NAME"; do
    sudo mkdir -p "$stray/Contents/MacOS"
    printf 'stray old copy\n' | sudo tee "$stray/Contents/MacOS/$NAME" > /dev/null
done
run ls -la /Library/Audio/Plug-Ins/VST3
[ -d "$STRAY_DIR/$BUNDLE_NAME" ] && [ -d "/Library/Audio/Plug-Ins/VST3/$BUNDLE_NAME" ]; check $? "(setup) stray copies planted"

head1 "INSTALL 1: sudo installer -pkg <package> -target /   (over the planted copy)"
run sudo installer -pkg "$PKG" -target / -verbose
check $? "installer finished without error"
check_install_log "AFTER INSTALL 1"
grep -q "removed the previous copy at $DEST (version 0.0.1)" "$WORK/installlog.txt"; check $? "the preinstall removed the older copy (version 0.0.1)"
! grep -q "NOTE: another copy" "$WORK/installlog.txt"; check $? "the postinstall found no other copy of the plug-in"

[ "$(ls /Library/Audio/Plug-Ins/VST3 | grep -i -x recordmixdie)" = "RECORDMIXDIE" ]; check $? "the vendor folder is spelled exactly RECORDMIXDIE after installing ($(ls /Library/Audio/Plug-Ins/VST3 | grep -i -x recordmixdie | tr '\n' ' '))"
if [ $CASE_INSENSITIVE -eq 1 ]; then grep -q 'renamed the vendor folder "RecordMixDie" to RECORDMIXDIE' "$WORK/installlog.txt"; check $? "the preinstall renamed RecordMixDie to RECORDMIXDIE"; fi
[ ! -e "$STRAY_DIR/$BUNDLE_NAME" ] && [ ! -e "$STRAY_DIR" ]; check $? "the stray copy in \"Record Mix Die\" and the then-empty folder are gone"
[ ! -e "/Library/Audio/Plug-Ins/VST3/$BUNDLE_NAME" ]; check $? "the stray copy directly in the VST3 folder is gone"

verify_installed "AFTER INSTALL 1"
load_slices "AFTER INSTALL 1"
run_pluginval "AFTER INSTALL 1"

head1 "INSTALL 2: the installed copy is spoiled, then the package is installed again from a QUARANTINED copy of the file"
sudo touch "$DEST/Contents/Resources/STALE_AFTER_FIRST_INSTALL.txt"
sudo xattr -w com.apple.quarantine "0083;00000000;Safari;" "$DEST"
sudo chmod -R go+w "$DEST"
codesign --verify --deep --strict "$DEST" > /dev/null 2>&1
[ $? -ne 0 ]; check $? "(setup) the spoiled copy no longer verifies (a file was added inside the seal)"
cp "$PKG" "$WORK/downloaded.pkg"
xattr -w com.apple.quarantine "0083;00000000;Safari;" "$WORK/downloaded.pkg"
run xattr -l "$WORK/downloaded.pkg"
sudo rm -f "/Library/Logs/RECORDMIXDIE/ROCK-MATE install.log"
run sudo installer -pkg "$WORK/downloaded.pkg" -target / -verbose
code=$?
if [ $code -ne 0 ]; then
    say "note  installer refused the quarantined copy (exit $code); installing the plain file instead. Gatekeeper's handling of a downloaded package is NOT covered by this check."
    run sudo installer -pkg "$PKG" -target / -verbose
    code=$?
fi
check $code "the second installation finished without error"
check_install_log "AFTER INSTALL 2"
grep -q "removed the previous copy at $DEST (version $VERSION)" "$WORK/installlog.txt"; check $? "the preinstall removed the previous copy (version $VERSION)"
verify_installed "AFTER INSTALL 2"
load_slices "AFTER INSTALL 2"
say ""
say "(pluginval is not repeated after the second installation: the files are the same as after the first, as checked above)"

head1 "RESULT"
say "installed: $DEST"
say "$FAILS check(s) failed"
say "NOT covered here: Gatekeeper's dialog for a package downloaded in a browser, macOS 12 (the runner is macOS 15), the arm64"
say "slice running (it was inspected, not executed: the runner is Intel), Ableton Live or any other DAW, and how it sounds."
[ $FAILS -eq 0 ]
