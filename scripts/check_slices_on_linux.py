#!/usr/bin/env python3
"""Editor-free sanity checks of a cross-built ROCK-MATE binary on Linux, with the LLVM tools (no Mac needed).

usage: python3 -I scripts/check_slices_on_linux.py "<ROCK-MATE.vst3>/Contents/MacOS/ROCK-MATE" [--imports-out <dir>]
                                                      [--compare <dir of another binary's imports-<arch>.txt>]

For each slice (llvm-lipo, llvm-nm, llvm-otool):
  - the VST3 entry points _GetPluginFactory, _bundleEntry, _bundleExit are exported;
  - LC_BUILD_VERSION: platform macOS, minos 11.0;
  - the linked libraries are exactly the set a native JUCE 8 VST3 of this catalogue links (EARSHOT 0.1.0, built natively
    with Xcode and known to load on the artist's macOS 12; the same 24 as JIVA 0.1.0 PREVIEW, docs/RELEASE.md);
  - the link-order lesson (JIVA's route): exp2 / log2 bound to libSystem, NSURLSession classes to Foundation;
  - the weak imports are listed (the deployment target makes anything newer than macOS 11 a weak import);
  - no LC_RPATH, no build path in the binary, the identity strings present.
--imports-out writes each slice's imports ("symbol<TAB>library") for a later comparison with another binary.
--compare reads such lists (e.g. of ROCK-MATE's own native build, linked by Apple's ld on the GitHub runner) and fails if
any symbol both binaries import is bound to a different library; the symbols only one of them imports are listed.
Exit 0 when every check passed. This is not Apple's verifier and loads nothing.
"""
import os, re, shutil, subprocess, sys

NAME = 'ROCK-MATE'
ENTRY = {'_GetPluginFactory', '_bundleEntry', '_bundleExit'}
STRINGS = [b'Instrument|Drum', b'ROCK-MATE', b'RECORDMIXDIE', b'com.recordmixdie.rockmate']
# the 24 libraries EARSHOT's native binary links (and JIVA's cross-built one; Metal and MetalKit weakly)
EXPECTED = {
    '/usr/lib/libSystem.B.dylib', '/usr/lib/libc++.1.dylib', '/usr/lib/libobjc.A.dylib',
    *('/System/Library/Frameworks/%s.framework/Versions/A/%s' % (f, f) for f in (
        'CoreFoundation', 'CoreAudio', 'CoreMIDI', 'AudioToolbox', 'Accelerate', 'QuartzCore', 'CoreImage',
        'CoreVideo', 'Cocoa', 'ApplicationServices', 'CoreGraphics', 'CoreServices', 'CoreText', 'ImageIO',
        'IOKit', 'Security', 'WebKit', 'Metal', 'MetalKit')),
    # Foundation and AppKit are version C in every macOS SDK
    '/System/Library/Frameworks/Foundation.framework/Versions/C/Foundation',
    '/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit',
}
WEAK_LIBS = {'Metal', 'MetalKit'}

fails = 0
def check(ok, what):
    global fails
    print(('pass  ' if ok else 'FAIL  ') + what)
    if not ok: fails += 1

def tool(*names):
    for n in names:
        p = shutil.which(n)
        if p: return p
    sys.exit('missing tool: ' + ' / '.join(names))

def run(*cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: raise RuntimeError('%s: %s' % (' '.join(cmd), r.stderr.strip()))
    return r.stdout

def short(lib):
    return os.path.basename(lib).split('.')[0]

def main():
    args = sys.argv[1:]
    if not args: print(__doc__); return 2
    binary = args[0]
    out_dir = args[args.index('--imports-out') + 1] if '--imports-out' in args else None
    cmp_dir = args[args.index('--compare') + 1] if '--compare' in args else None
    lipo, nm, otool = tool('llvm-lipo-18', 'llvm-lipo'), tool('llvm-nm-18', 'llvm-nm'), tool('llvm-otool-18', 'llvm-otool')
    archs = run(lipo, '-archs', binary).split()
    check(sorted(archs) == ['arm64', 'x86_64'], 'Universal: arm64 + x86_64 (%s)' % ' '.join(archs))
    blob = open(binary, 'rb').read()
    check(blob.count(b'/home/') == 0 and blob.count(b'/tmp/') == 0, 'no build path in the binary (/home/: %d, /tmp/: %d)' % (blob.count(b'/home/'), blob.count(b'/tmp/')))
    for s in STRINGS:
        check(s in blob, 'the binary carries "%s"' % s.decode())
    check(b'Fx|' not in blob, 'no effect category string ("Fx|...") in the binary')
    for arch in archs:
        print('---- ' + arch)
        defined = set(run(nm, '-arch', arch, '--extern-only', '--defined-only', '-j', binary).split())
        check(ENTRY <= defined, '%s: exports %s' % (arch, ', '.join(sorted(ENTRY))))
        lc = run(otool, '-arch', arch, '-l', binary)
        m = re.search(r'cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform (\S+)\s+sdk (\S+)\s+minos (\S+)', lc)
        check(m is not None and m.group(1) in ('1', 'MACOS', 'macos') and m.group(3) == '11.0',
              '%s: LC_BUILD_VERSION platform macOS, minos 11.0 (platform %s, sdk %s, minos %s)' % ((arch,) + (m.groups() if m else ('?', '?', 'none'))))
        check('LC_RPATH' not in lc, '%s: no LC_RPATH' % arch)
        weak_dylibs = set(re.findall(r'cmd LC_LOAD_WEAK_DYLIB\s+cmdsize \d+\s+name (\S+)', lc))
        libs = [l.split()[0] for l in run(otool, '-arch', arch, '-L', binary).splitlines()[1:] if l.strip()]
        got = set(libs)
        check(got == EXPECTED, '%s: links exactly the 24 libraries of a native JUCE 8 VST3 (missing %s, extra %s)'
              % (arch, sorted(short(x) for x in EXPECTED - got), sorted(short(x) for x in got - EXPECTED)))
        check({short(x) for x in weak_dylibs} == WEAK_LIBS, '%s: Metal and MetalKit linked weakly, nothing else (%s)' % (arch, sorted(short(x) for x in weak_dylibs)))
        imports = []
        for line in run(nm, '-arch', arch, '-m', '--undefined-only', binary).splitlines():
            mm = re.search(r'external (\S+) \(from ([^)]+)\)', line)
            if mm: imports.append((mm.group(1), mm.group(2), 'weak' in line))
        bound = {sym: lib for sym, lib, _ in imports}
        print('  %d imports, %d weak' % (len(imports), sum(1 for i in imports if i[2])))
        for sym in ('_exp2', '_log2'):
            if sym in bound: check(bound[sym] == 'libSystem', '%s: %s bound to libSystem (got %s)' % (arch, sym, bound[sym]))
        urls = {s: l for s, l in bound.items() if 'NSURLSession' in s}
        check(all(l == 'Foundation' for l in urls.values()), '%s: NSURLSession classes bound to Foundation (%s)' % (arch, sorted(set(urls.values())) or 'none imported'))
        weak = sorted('%s (%s)' % (s, l) for s, l, w in imports if w)
        print('  weak imports: ' + ', '.join(weak))
        # libc++'s (LLD marks them so), kIOMainPortDefault (IOKit, macOS 12, guarded by JUCE); in a native binary also
        # Apple's compiler runtime behind @available (_availability_version_check, dispatch_once_f)
        unexpected_weak = [w for w in weak if 'libc++' not in w and not w.startswith(('_kIOMainPortDefault ', '__availability_version_check ', '_dispatch_once_f '))]
        check(not unexpected_weak, '%s: weak imports are only libc++\'s, kIOMainPortDefault and the compiler runtime\'s (%s)' % (arch, unexpected_weak))
        if cmp_dir:
            other = {}
            with open(os.path.join(cmp_dir, 'imports-%s.txt' % arch)) as f:
                for line in f:
                    parts = line.rstrip('\n').split('\t'); other[parts[0]] = parts[1]
            shared = set(bound) & set(other)
            moved = sorted('%s (%s here, %s there)' % (x, bound[x], other[x]) for x in shared if bound[x] != other[x])
            check(not moved, '%s: all %d imports shared with the reference are bound to the same library (%s)' % (arch, len(shared), moved))
            print('  only here (%d): %s' % (len(set(bound) - shared), ', '.join('%s (%s)' % (x, bound[x]) for x in sorted(set(bound) - shared))))
            print('  only in the reference (%d): %s' % (len(set(other) - shared), ', '.join('%s (%s)' % (x, other[x]) for x in sorted(set(other) - shared))))
        if out_dir:
            os.makedirs(out_dir, exist_ok=True)
            with open(os.path.join(out_dir, 'imports-%s.txt' % arch), 'w') as f:
                for sym, lib, w in sorted(imports): f.write('%s\t%s%s\n' % (sym, lib, '\tweak' if w else ''))
    print('check_slices: %d failed' % fails)
    return 0 if fails == 0 else 1

if __name__ == '__main__':
    sys.exit(main())
