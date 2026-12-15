#!/usr/bin/env python3
"""Read back a ROCK-MATE .pkg on Linux (no Mac tools needed) and check everything that can be checked without a Mac.

usage: python3 -I scripts/inspect_pkg_on_linux.py <package.pkg> <extract-dir>
           [--version 0.1.0] [--route-test] [--bundle "<ROCK-MATE.vst3 it was made from>"] [--bomutils <bin dir>]

Works on both kinds of package this repository makes: the one pkgbuild writes on a Mac (the GitHub workflow) and the
one scripts/package_installer_on_linux.sh writes.

Package: xar magic and header, TOC checksum, every member's archived checksum, members (Bom, Payload, Scripts,
PackageInfo), whether the package itself is signed, PackageInfo (identifier, version, install-location, auth, scripts,
not relocatable), the preinstall and postinstall texts (equal to scripts/pkg/* of this repository; the preinstall
removes the installed path and, guarded by name, stray copies of ROCK-MATE.vst3 elsewhere under the VST3 folder; the
postinstall seals exactly the installed path), the Payload's cpio entries (paths, modes,
owners), optionally their bytes against a source bundle, and the Bom.
Bundle in the payload: structure (Info.plist, PkgInfo, the executable, moduleinfo.json, ENGINE.txt, EDITOR.txt,
ENGINE_SOURCE.txt, font licences, the resource seal), Info.plist (executable, identifier, name, package type,
versions), the VST3 category (Instrument|Drum: an instrument, not an effect), and each Mach-O slice
of the binary: Universal x86_64 + arm64, MH_BUNDLE, minimum macOS 11.0 (never above 12), the VST3 entry points
exported, only system libraries linked.
Signature, as far as Linux can read it: for each slice the embedded signature's code directories (identifier, flags: ad
hoc / linker-signed / hardened runtime, team identifier, whether a certificate chain (CMS) is present), every code
page's hash recomputed, the Info.plist and CodeResources hashes the code directory binds recomputed from the payload,
and every file of the resource seal (_CodeSignature/CodeResources, files2) recomputed. That is the arithmetic of
`codesign --verify`; it is not Gatekeeper, and it says nothing about notarisation (there is none).
ENGINE.txt must equal ENGINE_SOURCE.txt's "kind:"; a kind other than OPTIMISED is accepted only with --route-test.
JIVA 0.1.0 PREVIEW's inspector (15 Dec 2026), renamed for ROCK-MATE: docs/RELEASE.md, "Cross-build route".
Writes the expanded members and the payload tree into <extract-dir>. Exit 0 when every check passed.
"""
import bz2, gzip, hashlib, os, plistlib, re, stat, struct, subprocess, sys, zlib
import xml.etree.ElementTree as ET

NAME = "ROCK-MATE"
VENDOR = "RECORDMIXDIE"
BUNDLE_NAME = NAME + ".vst3"
INSTALL_LOCATION = '/Library/Audio/Plug-Ins/VST3/RECORDMIXDIE'
IDENTIFIER = 'com.recordmixdie.rockmate.vst3.pkg'
BUNDLE_ID = 'com.recordmixdie.rockmate'
WANT_MINOS = '11.0.0'
MAX_MINOS_MAJOR = 12          # the artist's Mac runs macOS 12
LICENCES = ['OFL-archivo.txt', 'OFL-ibmplexmono.txt']
SUBCATEGORIES = ['Instrument', 'Drum']
NORM_BUNDLE = re.sub(r'[^a-z0-9]', '', BUNDLE_NAME.lower())    # 'rockmatevst3': the preinstall's stray-copy guard

fails = 0
warnings = []
def check(ok, what):
    global fails
    print(('pass  ' if ok else 'FAIL  ') + what)
    if not ok: fails += 1
def note(what): print('note  ' + what)

def read_cpio_odc(data):
    out, pos = [], 0
    while pos < len(data):
        if data[pos:pos + 6] != b'070707': raise ValueError('bad cpio magic at %d' % pos)
        h = data[pos:pos + 76].decode()
        mode = int(h[18:24], 8); uid = int(h[24:30], 8); gid = int(h[30:36], 8)
        namesize = int(h[59:65], 8); filesize = int(h[65:76], 8)
        name = data[pos + 76:pos + 76 + namesize - 1].decode()
        body = data[pos + 76 + namesize:pos + 76 + namesize + filesize]
        pos += 76 + namesize + filesize
        if name == 'TRAILER!!!': break
        out.append((name, mode, uid, gid, body))
    return out

def unpack_archive(blob, what):
    """Payload / Scripts: a gzip-compressed cpio (odc) archive in both kinds of package."""
    if blob[:2] == b'\x1f\x8b': return read_cpio_odc(gzip.decompress(blob))
    if blob[:6] == b'070707': return read_cpio_odc(blob)
    raise ValueError('%s is neither gzip nor cpio (starts %r)' % (what, blob[:4]))

# ---- Mach-O ---------------------------------------------------------------------------------------------------------
CPU = {0x01000007: 'x86_64', 0x0100000C: 'arm64'}
LC_LOAD_DYLIB, LC_UUID, LC_CODE_SIGNATURE, LC_VERSION_MIN_MACOSX, LC_BUILD_VERSION = 0xC, 0x1B, 0x1D, 0x24, 0x32
LC_DYLD_INFO_ONLY, LC_DYLD_EXPORTS_TRIE, LC_LOAD_WEAK_DYLIB = 0x80000022, 0x80000033, 0x80000018
CS_ADHOC, CS_RUNTIME, CS_LINKER_SIGNED = 0x2, 0x10000, 0x20000
HASHES = {1: ('sha1', 20), 2: ('sha256', 32), 3: ('sha256', 20), 4: ('sha384', 48)}

def uleb(b, p):
    r = s = 0
    while True:
        c = b[p]; p += 1
        r |= (c & 0x7f) << s; s += 7
        if c < 0x80: return r, p

def trie_symbols(b, start, size):
    out, stack, seen = [], [(0, '')], set()
    while stack:
        off, prefix = stack.pop()
        if off in seen or off >= size: continue
        seen.add(off)
        p = start + off
        term, p = uleb(b, p)
        if term: out.append(prefix)
        p += term
        n = b[p]; p += 1
        for _ in range(n):
            e = b.index(b'\0', p); label = b[p:e].decode('utf-8', 'replace'); p = e + 1
            child, p = uleb(b, p)
            stack.append((child, prefix + label))
    return out

def version_str(v): return '%d.%d.%d' % (v >> 16, (v >> 8) & 0xff, v & 0xff)

def parse_code_directory(b, o):
    magic, length, version, flags, hash_off, ident_off, n_special, n_code, code_limit, hash_size, hash_type, _platform, page_shift, _spare = \
        struct.unpack_from('>IIIIIIIIIBBBBI', b, o)
    cd = {'version': version, 'flags': flags, 'nSpecial': n_special, 'nCode': n_code, 'codeLimit': code_limit,
          'hashSize': hash_size, 'hashType': hash_type, 'pageSize': (1 << page_shift) if page_shift else 0,
          'ident': b[o + ident_off:b.index(b'\0', o + ident_off)].decode('utf-8', 'replace'), 'team': None,
          'raw': b[o:o + length]}
    if version >= 0x20200:
        team_off = struct.unpack_from('>I', b, o + 48)[0]
        if team_off: cd['team'] = b[o + team_off:b.index(b'\0', o + team_off)].decode('utf-8', 'replace')
    if version >= 0x20300:
        limit64 = struct.unpack_from('>Q', b, o + 56)[0]
        if limit64: cd['codeLimit'] = limit64
    cd['special'] = {i: b[o + hash_off - i * hash_size:o + hash_off - (i - 1) * hash_size] for i in range(1, n_special + 1)}
    cd['code'] = [b[o + hash_off + i * hash_size:o + hash_off + (i + 1) * hash_size] for i in range(n_code)]
    return cd

def parse_signature(b, o):
    """The embedded signature SuperBlob of one slice."""
    sig = {'dirs': [], 'cms': None, 'req': None, 'slots': []}
    magic, _length, count = struct.unpack_from('>III', b, o)
    if magic != 0xfade0cc0: return sig
    for i in range(count):
        typ, boff = struct.unpack_from('>II', b, o + 12 + 8 * i)
        bmagic, blen = struct.unpack_from('>II', b, o + boff)
        sig['slots'].append(typ)
        if bmagic == 0xfade0c02: sig['dirs'].append(parse_code_directory(b, o + boff))
        elif typ == 2: sig['req'] = bytes(b[o + boff:o + boff + blen])   # the internal requirements blob
        elif typ == 0x10000: sig['cms'] = blen - 8            # BlobWrapper: 8 bytes of header, then the CMS data
    return sig

def parse_slice(b):
    info = {'dylibs': [], 'exports': [], 'minos': None, 'sig': None, 'filetype': None, 'uuid': None, 'bytes': b}
    magic, cputype, _, filetype, ncmds, _, _ = struct.unpack_from('<IiiIIII', b, 0)
    if magic != 0xfeedfacf: raise ValueError('not a 64-bit Mach-O slice')
    info['cpu'] = CPU.get(cputype, hex(cputype)); info['filetype'] = filetype
    p = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', b, p)
        if cmd == LC_BUILD_VERSION:
            platform, minos, sdk = struct.unpack_from('<III', b, p + 8)
            info['minos'] = version_str(minos); info['sdk'] = version_str(sdk); info['platform'] = platform
        elif cmd == LC_VERSION_MIN_MACOSX:
            v, sdk = struct.unpack_from('<II', b, p + 8); info['minos'] = version_str(v); info['sdk'] = version_str(sdk)
        elif cmd == LC_UUID:
            info['uuid'] = b[p + 8:p + 24].hex().upper()
        elif cmd in (LC_LOAD_DYLIB, LC_LOAD_WEAK_DYLIB):
            off = struct.unpack_from('<I', b, p + 8)[0]
            e = b.index(b'\0', p + off); info['dylibs'].append(b[p + off:e].decode())
        elif cmd == LC_DYLD_EXPORTS_TRIE:
            o, s = struct.unpack_from('<II', b, p + 8); info['exports'] += trie_symbols(b, o, s)
        elif cmd == LC_DYLD_INFO_ONLY:
            o, s = struct.unpack_from('<II', b, p + 40)
            if s: info['exports'] += trie_symbols(b, o, s)
        elif cmd == LC_CODE_SIGNATURE:
            o, s = struct.unpack_from('<II', b, p + 8)
            info['sig'] = parse_signature(b, o)
        p += size
    return info

def parse_macho(b):
    magic = struct.unpack_from('>I', b, 0)[0]
    if magic in (0xcafebabe, 0xcafebabf):
        n = struct.unpack_from('>I', b, 4)[0]
        slices = []
        for i in range(n):
            if magic == 0xcafebabe: cputype, _, off, size, _ = struct.unpack_from('>iiIII', b, 8 + 20 * i)
            else: cputype, _, off, size, _, _ = struct.unpack_from('>iiQQII', b, 8 + 32 * i)
            s = parse_slice(b[off:off + size]); s['fatcpu'] = CPU.get(cputype, hex(cputype)); slices.append(s)
        return slices
    return [parse_slice(b)]

def hash_with(hash_type, data):
    name, size = HASHES[hash_type]
    return hashlib.new(name, data).digest()[:size]

# ---- Bom (BOMStore layout, big-endian) ----------------------------------------------------------------------------------
def read_bom(b):
    """Returns [(path, mode, uid, gid, size)] from a Bom: the file list Installer records for the package."""
    if b[:8] != b'BOMStore': raise ValueError('not a BOMStore')
    _, nblocks, idx_off, _, vars_off, _ = struct.unpack_from('>IIIIII', b, 8)
    count = struct.unpack_from('>I', b, idx_off)[0]
    blocks = [struct.unpack_from('>II', b, idx_off + 4 + 8 * i) for i in range(count)]
    def block(i): a, l = blocks[i]; return b[a:a + l]
    nvars = struct.unpack_from('>I', b, vars_off)[0]
    p, var = vars_off + 4, {}
    for _ in range(nvars):
        index, ln = struct.unpack_from('>IB', b, p); var[b[p + 5:p + 5 + ln].decode()] = index; p += 5 + ln
    tree = block(var['Paths'])
    if tree[:4] != b'tree': raise ValueError('Paths is not a tree')
    child, _, path_count = struct.unpack_from('>III', tree, 8)
    node = block(child)
    while struct.unpack_from('>H', node, 0)[0] == 0:                      # descend to the first leaf
        node = block(struct.unpack_from('>I', node, 12)[0])
    entries = {}
    while True:
        is_leaf, n, forward, _ = struct.unpack_from('>HHII', node, 0)
        for i in range(n):
            i0, i1 = struct.unpack_from('>II', node, 12 + 8 * i)
            f = block(i1); parent = struct.unpack_from('>I', f, 0)[0]; name = f[4:f.index(b'\0', 4)].decode()
            info1 = block(i0); fid, i2 = struct.unpack_from('>II', info1, 0)
            info2 = block(i2); _, _, _, mode, uid, gid, _, size = struct.unpack_from('>BBHHIIII', info2, 0)
            entries[fid] = (parent, name, mode, uid, gid, size)
        if not forward: break
        node = block(forward)
    def full(fid):
        parent, name = entries[fid][0], entries[fid][1]
        return name if parent == 0 or parent not in entries else full(parent) + '/' + name
    out = [(full(fid),) + entries[fid][2:] for fid in entries]
    return out, path_count

def flat(text): return re.sub(r'\s+', '', text)

def main():
    args = sys.argv[1:]
    route_test = '--route-test' in args
    opts = {}
    for key in ('--version', '--bomutils', '--bundle'):
        if key in args: opts[key] = args[args.index(key) + 1]
    pos = [a for i, a in enumerate(args) if not a.startswith('--') and (i == 0 or args[i - 1] not in ('--version', '--bomutils', '--bundle'))]
    if len(pos) < 2:
        print(__doc__); return 2
    pkg, outdir = pos[:2]
    version = opts.get('--version'); bomutils = opts.get('--bomutils'); bundle = opts.get('--bundle')
    here = os.path.dirname(os.path.abspath(__file__))

    # ---- the xar container ---------------------------------------------------------------------------------------------
    print('package: ' + pkg)
    raw = open(pkg, 'rb').read()
    print('size %d bytes, sha256 %s' % (len(raw), hashlib.sha256(raw).hexdigest()))
    check(raw[:4] == b'xar!', 'xar magic')
    hsize, ver, toc_c, toc_u, ck = struct.unpack('>HHQQI', raw[4:28])
    check(hsize >= 28 and ver == 1, 'xar header (size %d, version %d, checksum algorithm %d)' % (hsize, ver, ck))
    ztoc = raw[hsize:hsize + toc_c]
    toc = zlib.decompress(ztoc)
    check(len(toc) == toc_u, 'TOC length')
    heap = raw[hsize + toc_c:]
    root = ET.fromstring(toc)
    cks = root.find('toc/checksum')
    style = cks.get('style')
    off, size = int(cks.find('offset').text), int(cks.find('size').text)
    check(style in hashlib.algorithms_available and heap[off:off + size] == hashlib.new(style, ztoc).digest(), 'TOC checksum (%s)' % style)
    signed = root.find('toc/signature') is not None or root.find('toc/x-signature') is not None
    print('package signature: ' + ('PRESENT (a certificate chain is in the TOC; not validated here)' if signed else 'none (the package is not signed)'))
    members = {}
    os.makedirs(outdir, exist_ok=True)
    for f in root.find('toc').findall('file'):
        name = f.find('name').text
        d = f.find('data')
        o, l = int(d.find('offset').text), int(d.find('length').text)
        blob = heap[o:o + l]
        ac = d.find('archived-checksum')
        check(hashlib.new(ac.get('style'), blob).hexdigest() == ac.text, 'member %s archived checksum (%s)' % (name, ac.get('style')))
        enc = d.find('encoding').get('style') if d.find('encoding') is not None else 'application/octet-stream'
        if enc == 'application/x-gzip': data = zlib.decompress(blob)
        elif enc == 'application/x-bzip2': data = bz2.decompress(blob)
        else: data = blob
        ec = d.find('extracted-checksum')
        if ec is not None and data is not blob:
            check(hashlib.new(ec.get('style'), data).hexdigest() == ec.text, 'member %s extracted checksum' % name)
        members[name] = data
        open(os.path.join(outdir, name), 'wb').write(data)
    check(set(members) == {'Bom', 'Payload', 'Scripts', 'PackageInfo'}, 'members: Bom, Payload, Scripts, PackageInfo (got %s)' % sorted(members))

    # ---- PackageInfo -----------------------------------------------------------------------------------------------------
    info = members['PackageInfo'].decode()
    print('---- PackageInfo\n' + info.strip() + '\n----')
    pi = ET.fromstring(info)
    native = pi.find('bundle') is not None        # pkgbuild lists the bundle; the Linux packager writes none
    print('made by: %s (%s)' % (pi.get('generator-version'), 'pkgbuild on a Mac' if native else 'the Linux packager'))
    check(pi.get('install-location') == INSTALL_LOCATION, 'install-location ' + INSTALL_LOCATION)
    check(pi.get('identifier') == IDENTIFIER, 'package identifier ' + IDENTIFIER)
    if version: check(pi.get('version') == version, 'package version ' + version)
    check(pi.get('auth') == 'root', 'auth root (installs as root)')
    rel = pi.find('relocate')
    check((rel is None or rel.find('bundle') is None) and pi.get('relocatable') in (None, 'false'),
          'not relocatable: no <bundle> inside <relocate> (Installer never redirects the install to a copy found elsewhere)')
    if native:
        b = pi.find('bundle')
        check(b.get('path') == './' + BUNDLE_NAME and b.get('id') == BUNDLE_ID, 'PackageInfo lists the bundle ./%s with id %s' % (BUNDLE_NAME, BUNDLE_ID))
        if version: check(b.get('CFBundleShortVersionString') == version, 'PackageInfo bundle version ' + version)
    declared = {s.tag: s.get('file') for s in pi.find('scripts')} if pi.find('scripts') is not None else {}
    check(declared == {'preinstall': './preinstall', 'postinstall': './postinstall'}, 'scripts declared: preinstall and postinstall (got %s)' % declared)

    # ---- Scripts ---------------------------------------------------------------------------------------------------------
    scripts = unpack_archive(members['Scripts'], 'Scripts')
    print('---- scripts in the package'); [print('  %o %d:%d %7d %s' % (m, u, g, len(b), n)) for n, m, u, g, b in scripts]
    names_in_scripts = sorted(n for n, m, u, g, b in scripts if not stat.S_ISDIR(m))
    check(names_in_scripts == ['./postinstall', './preinstall'], 'Scripts holds exactly preinstall and postinstall (got %s)' % names_in_scripts)
    installed = INSTALL_LOCATION + '/' + BUNDLE_NAME
    for sname in ('preinstall', 'postinstall'):
        entry = [e for e in scripts if e[0] == './' + sname]
        check(len(entry) == 1 and (entry[0][1] & 0o111) != 0, 'Scripts holds an executable ./' + sname)
        if not entry: continue
        text = entry[0][4].decode()
        open(os.path.join(outdir, sname), 'w').write(text)
        repo_copy = os.path.join(here, 'pkg', sname)
        if os.path.isfile(repo_copy):
            check(open(repo_copy, 'rb').read() == entry[0][4], '%s in the package equals scripts/pkg/%s of this checkout byte for byte' % (sname, sname))
        code = '\n'.join(re.sub(r'"(?:[^"\\]|\\.)*"', '""', l) for l in text.splitlines() if not l.lstrip().startswith('#'))
        exits = re.findall(r'\bexit +([^\s;}]+)', code)        # exit statements, with quoted text taken out
        last = text.rstrip().splitlines()[-1].strip()
        check(text.startswith('#!/bin/sh') and exits and all(e == '0' for e in exits) and last in ('exit 0', 'finish'),
              '%s is /bin/sh and never fails the install (every exit is "exit 0": %d of them; last line "%s")' % (sname, len(exits), last))
        vendor = INSTALL_LOCATION.rsplit('/', 1)
        built = ('VST3="%s"' % vendor[0]) in text and ('V="$VST3/%s"' % vendor[1]) in text and ('B="$V/%s"' % BUNDLE_NAME) in text
        check(('B="%s"' % installed) in text or built, '%s works on "%s"' % (sname, installed))
        if sname == 'preinstall':
            nocomment = '\n'.join(l for l in text.splitlines() if not l.lstrip().startswith('#'))
            rms = sorted(set(r.strip() for r in re.findall(r'\brm\b[^\n;&|]*', nocomment)))
            check(rms == ['rm -rf "$B"', 'rm -rf "$d"', 'rm -rf "$s"'],
                  'preinstall removes only the bundle at the install path and the two kinds of stray copy (%s)' % rms)
            guards = re.findall(r'case "\$\(norm [^\n]*\)" in ([a-z0-9]+)\)\s*\n\s*/bin/rm -rf "\$([ds])"', text)
            check(sorted(guards) == [(NORM_BUNDLE, 'd'), (NORM_BUNDLE, 's')],
                  'preinstall removes a stray copy only when its name reads "%s" once case, spaces and punctuation are ignored (%s)' % (NORM_BUNDLE, guards))
            check(re.search(r'/bin/rmdir "\$d"', text) is not None and 'rm -rf "$V"' not in text and 'rm -rf "$VST3"' not in text,
                  'preinstall never removes the vendor folder or the VST3 folder (a misspelled vendor folder only with rmdir, i.e. when empty)')
        else:
            vpos, spos = text.find('codesign --verify --deep --strict "$B"'), text.find('codesign --force --deep --sign - "$B"')
            check(0 <= vpos < spos, 'postinstall verifies the installed bundle first and holds an ad hoc re-sign only as the fallback after it')
            check('path taken: ARRIVED SEALED' in text and 'path taken: RE-SIGN ATTEMPT' in text, 'postinstall logs which path was taken')
            check('xcode-select' not in code and 'lipo' not in code, 'postinstall runs neither xcode-select nor lipo')
            check('chown -R root:wheel "$B"' in text and 'xattr -cr "$B"' in text and 'go-w "$B"' in text, 'postinstall sets root:wheel, removes group/other write access and clears extended attributes (quarantine)')
        try:
            r = subprocess.run(['sh', '-n', os.path.join(outdir, sname)], capture_output=True, text=True)
            check(r.returncode == 0, '%s parses (sh -n)' % sname)
        except FileNotFoundError:
            pass

    # ---- Payload ---------------------------------------------------------------------------------------------------------
    payload = unpack_archive(members['Payload'], 'Payload')
    names = [e[0] for e in payload]
    print('---- payload entries'); [print('  %o %d:%d %9d %s' % (m, u, g, len(b), n)) for n, m, u, g, b in payload]
    owners = sorted({(u, g) for _, _, u, g, _ in payload})
    check(all(u == 0 and g in (0, 80) for u, g in owners), 'payload owned by root (uid 0; gid 0 wheel or 80 admin): %s; the postinstall sets root:wheel' % owners)
    top = sorted({n.split('/')[1] for n in names if n.count('/') >= 1 and n != '.'})
    check(top == [BUNDLE_NAME], 'payload holds exactly one top-level item: "%s" (got %s)' % (BUNDLE_NAME, top))
    check(not any(os.path.basename(n).startswith('._') or os.path.basename(n) == '.DS_Store' for n in names), 'no AppleDouble (._*) or .DS_Store files in the payload')
    check(not any(stat.S_ISLNK(m) for _, m, _, _, _ in payload), 'no symbolic links in the payload')
    binpath = './%s/Contents/MacOS/%s' % (BUNDLE_NAME, NAME)
    check(binpath in names, 'payload has "%s/Contents/MacOS/%s" (installs to %s/%s/Contents/MacOS/%s)' % (BUNDLE_NAME, NAME, INSTALL_LOCATION, BUNDLE_NAME, NAME))
    byname = {n: (m, b) for n, m, u, g, b in payload}
    contents = './%s/Contents/' % BUNDLE_NAME
    files = {n[len(contents):]: b for n, m, u, g, b in payload if n.startswith(contents) and stat.S_ISREG(m)}
    check(all((m & 0o022) == 0 for _, m, _, _, _ in payload), 'nothing in the payload is writable by group or others')
    check(all((m & 0o444) == 0o444 for _, m, _, _, _ in payload) and all((m & 0o555) == 0o555 for _, m, _, _, _ in payload if stat.S_ISDIR(m)),
          'every payload file is readable and every folder searchable by any user')
    ptree = os.path.join(outdir, 'payload')
    for n, m, u, g, b in payload:
        dest = os.path.join(ptree, n)
        if stat.S_ISDIR(m): os.makedirs(dest, exist_ok=True); continue
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        open(dest, 'wb').write(b)

    # ---- bundle structure -----------------------------------------------------------------------------------------------
    print('---- bundle structure')
    required = ['Info.plist', 'PkgInfo', 'MacOS/' + NAME, 'Resources/ENGINE.txt', 'Resources/EDITOR.txt', 'Resources/ENGINE_SOURCE.txt'] \
               + ['Resources/' + l for l in LICENCES]
    required += ['_CodeSignature/CodeResources']        # both routes deliver the bundle sealed
    if native: required += ['Resources/moduleinfo.json']
    for r in required: check(r in files, 'bundle has Contents/' + r)
    extra = sorted(set(files) - set(required) - {'Resources/moduleinfo.json', '_CodeSignature/CodeResources'})
    check(not extra, 'no unexpected file in the bundle (%s)' % extra)
    check([f for f in files if f.startswith('MacOS/')] == ['MacOS/' + NAME], 'Contents/MacOS holds exactly the executable "%s"' % NAME)
    if 'PkgInfo' in files: check(files['PkgInfo'] == b'BNDL????', 'PkgInfo reads BNDL???? (%r)' % files['PkgInfo'])

    p = {}
    if 'Info.plist' in files:
        p = plistlib.loads(files['Info.plist'])
        print('---- Info.plist'); [print('  %s = %r' % (k, p[k])) for k in sorted(p)]
        check(p.get('CFBundleExecutable') == NAME, 'CFBundleExecutable "%s"' % NAME)
        check(p.get('CFBundleIdentifier') == BUNDLE_ID, 'CFBundleIdentifier ' + BUNDLE_ID)
        check(p.get('CFBundleName') == NAME and p.get('CFBundleDisplayName', NAME) == NAME, 'CFBundleName "%s" (and CFBundleDisplayName where present)' % NAME)
        check(p.get('CFBundlePackageType') == 'BNDL', 'CFBundlePackageType BNDL')
        if version:
            check(p.get('CFBundleShortVersionString') == version and str(p.get('CFBundleVersion')) == version, 'bundle version %s (short %r, build %r)' % (version, p.get('CFBundleShortVersionString'), p.get('CFBundleVersion')))
        if 'LSMinimumSystemVersion' in p:
            check(int(str(p['LSMinimumSystemVersion']).split('.')[0]) <= MAX_MINOS_MAJOR, 'LSMinimumSystemVersion %s is not above macOS %d' % (p['LSMinimumSystemVersion'], MAX_MINOS_MAJOR))
        else:
            note('Info.plist has no LSMinimumSystemVersion (the Mach-O load commands carry the minimum)')
        if 'NSHumanReadableCopyright' in p: print('  (copyright: %r)' % p['NSHumanReadableCopyright'])

    engine = files.get('Resources/ENGINE.txt', b'missing').decode().strip()
    editor = files.get('Resources/EDITOR.txt', b'missing').decode().strip()
    source = files.get('Resources/ENGINE_SOURCE.txt', b'').decode()
    kind = (re.findall(r'^kind: *(\S+)', source, re.M) or ['missing'])[0]
    print('engine: %s (%s), editor: %s' % (engine, kind, editor))
    if source: print('---- ENGINE_SOURCE.txt\n' + source.strip() + '\n----')
    check(engine == kind, 'ENGINE.txt (%s) equals ENGINE_SOURCE.txt kind (%s): the bundle was built from this record' % (engine, kind))
    check(editor == 'FULL', 'EDITOR.txt = FULL')
    if route_test:
        check(kind in ('REFERENCE', 'OPTIMISED'), 'engine kind recorded (route test): ' + kind)
        if kind != 'OPTIMISED': warnings.append('ROUTE TEST: %s engine (cannot play in real time) — NOT FOR THE USER' % kind)
    else:
        check(kind == 'OPTIMISED', 'ENGINE_SOURCE.txt kind: OPTIMISED (got %s; REFERENCE is a route test, pass --route-test)' % kind)

    # ---- category ----------------------------------------------------------------------------------------------------------
    if 'Resources/moduleinfo.json' in files:
        mj = flat(files['Resources/moduleinfo.json'].decode())
        m = re.search(r'\{"CID":"([0-9A-F]+)","Category":"AudioModuleClass","Name":"([^"]*)","Vendor":"([^"]*)","Version":"([^"]*)","SDKVersion":"([^"]*)","SubCategories":\[([^\]]*)\]', mj)
        check(m is not None, 'moduleinfo.json has an Audio Module Class')
        if m:
            cid, cname, cvendor, cver, sdk, sub = m.groups()
            subs = [s.strip('"') for s in sub.split(',') if s]
            print('---- VST3 class (moduleinfo.json): name %s, vendor %s, version %s, %s, sub-categories %s, class ID %s' % (cname, cvendor, cver, sdk, '|'.join(subs), cid))
            check(cname == NAME and cvendor == VENDOR, 'VST3 class name "%s", vendor "%s"' % (NAME, VENDOR))
            check(subs == SUBCATEGORIES, 'VST3 sub-categories %s: an INSTRUMENT, not an effect (got %s)' % ('|'.join(SUBCATEGORIES), '|'.join(subs)))
            if version: check(cver == version, 'VST3 class version ' + version)
        fm = re.search(r'"FactoryInfo":\{"Vendor":"([^"]*)"', mj)
        check(fm is not None and fm.group(1) == VENDOR, 'VST3 factory vendor "%s"' % VENDOR)
    else:
        note('no moduleinfo.json (cross-built route: JUCE writes it by running a Mac program)')
    if binpath in byname:
        blob = byname[binpath][1]
        check('|'.join(SUBCATEGORIES).encode() in blob, 'the binary itself carries the sub-category string "%s"' % '|'.join(SUBCATEGORIES))

    # ---- the binary -------------------------------------------------------------------------------------------------------
    slices = []
    if binpath in byname:
        mode, blob = byname[binpath]
        print('---- binary: %d bytes, sha256 %s' % (len(blob), hashlib.sha256(blob).hexdigest()))
        check((mode & 0o777) == 0o755, 'binary mode 755')
        try:
            slices = parse_macho(blob)
        except Exception as e:
            check(False, 'binary parses as Mach-O (%s)' % e)
        archs = sorted(s['cpu'] for s in slices)
        check(archs == ['arm64', 'x86_64'], 'Universal: arm64 + x86_64 (got %s)' % archs)
        for s in slices:
            c = s['cpu']
            print('  %s: %d bytes, UUID %s, sdk %s, %d libraries: %s' % (c, len(s['bytes']), s['uuid'], s.get('sdk'), len(s['dylibs']), ', '.join(os.path.basename(d) for d in s['dylibs'])))
            check(s['filetype'] == 8, '%s: MH_BUNDLE (a loadable plug-in)' % c)
            check(s['minos'] == WANT_MINOS, '%s: minimum macOS %s (want %s)' % (c, s['minos'], WANT_MINOS))
            check(s['minos'] is not None and int(s['minos'].split('.')[0]) <= MAX_MINOS_MAJOR, '%s: loads on macOS %d (minimum %s is not above %d.0)' % (c, MAX_MINOS_MAJOR, s['minos'], MAX_MINOS_MAJOR))
            ex = set(s['exports'])
            check({'_GetPluginFactory', '_bundleEntry', '_bundleExit'} <= ex, '%s: exports GetPluginFactory, bundleEntry, bundleExit (%d exported: %s)' % (c, len(ex), ' '.join(sorted(ex))[:120]))
            bad = [d for d in s['dylibs'] if not (d.startswith('/System/Library/') or d.startswith('/usr/lib/'))]
            check(not bad, '%s: links only system libraries (%d; outside: %s)' % (c, len(s['dylibs']), bad))

    # ---- signature, as far as Linux can read it ---------------------------------------------------------------------------
    print('---- signature (read on Linux: the arithmetic of codesign --verify, not Gatekeeper)')
    seal = files.get('_CodeSignature/CodeResources')
    for s in slices:
        c = s['cpu']; sig = s['sig']
        check(sig is not None and len(sig['dirs']) > 0, '%s: embedded code signature present' % c)
        if not sig or not sig['dirs']: continue
        cms = sig['cms']
        for cd in sig['dirs']:
            fl = cd['flags']
            words = [w for bit, w in ((CS_ADHOC, 'adhoc'), (CS_LINKER_SIGNED, 'linker-signed'), (CS_RUNTIME, 'hardened-runtime')) if fl & bit]
            print('  %s: code directory v%x, identifier %s, flags 0x%x (%s), hash %s, %d code pages of %d bytes, %d special slots, team %s'
                  % (c, cd['version'], cd['ident'], fl, ', '.join(words) or 'none', HASHES.get(cd['hashType'], ('?',))[0], cd['nCode'], cd['pageSize'], cd['nSpecial'], cd['team'] or 'not set'))
            # Both routes deliver a bundle-level ad hoc signature: codesign's on a Mac, scripts/adhoc_seal_bundle_on_linux.py's
            # on Linux (the linker's own signature, flags adhoc + linker-signed and no special slots, is not enough).
            check(cd['ident'] == BUNDLE_ID, '%s: signing identifier %s (got %s)' % (c, BUNDLE_ID, cd['ident']))
            check(fl == CS_ADHOC, '%s: flags are exactly adhoc (0x2): a bundle-level ad hoc signature, not the linker\'s (got 0x%x)' % (c, fl))
            check(cd['version'] == 0x20400 and cd['hashType'] == 2 and cd['pageSize'] == 4096, '%s: code directory version 0x20400, SHA-256, 4096-byte pages' % c)
            check(cd['nSpecial'] == 3, '%s: three special slots (Info.plist, requirements, resource seal); got %d' % (c, cd['nSpecial']))
            if cd['hashType'] not in HASHES or not cd['pageSize']:
                check(False, '%s: code directory uses a known hash and page size' % c); continue
            data = s['bytes']; ps = cd['pageSize']; limit = cd['codeLimit']
            bad_pages = sum(1 for i in range(cd['nCode']) if hash_with(cd['hashType'], data[i * ps:min((i + 1) * ps, limit)]) != cd['code'][i])
            check(bad_pages == 0 and cd['nCode'] == (limit + ps - 1) // ps, '%s: all %d code-page hashes match the slice\'s bytes' % (c, cd['nCode']))
            check(1 in cd['special'] and 'Info.plist' in files and hash_with(cd['hashType'], files['Info.plist']) == cd['special'][1],
                  '%s: the signature binds this Info.plist (special slot 1 matches)' % c)
            check(2 in cd['special'] and sig['req'] is not None and hash_with(cd['hashType'], sig['req']) == cd['special'][2],
                  '%s: the signature binds its requirements blob (special slot 2 matches)' % c)
            check(3 in cd['special'] and seal is not None and hash_with(cd['hashType'], seal) == cd['special'][3],
                  '%s: the signature binds this resource seal, _CodeSignature/CodeResources (special slot 3 matches)' % c)
            print('  %s: cdhash %s' % (c, hashlib.sha256(cd['raw']).hexdigest()[:40]))
        check(len(sig['dirs']) == 1 and sig['slots'] == [0, 2, 0x10000], '%s: the signature holds a code directory, requirements and a signature wrapper (slots %s)' % (c, [hex(x) for x in sig['slots']]))
        check(sig['req'] == struct.pack('>III', 0xfade0c01, 12, 0), '%s: the requirements are the empty set (12 bytes)' % c)
        check(cms == 0, '%s: the signature wrapper is empty (CMS %s): ad hoc, no certificate chain, NOT Developer ID signed' % (c, 'absent' if cms is None else '%d bytes' % cms))
        check(all(cd['team'] is None for cd in sig['dirs']), '%s: no team identifier' % c)
    if seal is not None:
        res = plistlib.loads(seal)
        files2 = res.get('files2', {})
        sealed_ok = True; listed = set()
        for rel_path, v in files2.items():
            listed.add(rel_path)
            want = v.get('hash2') if isinstance(v, dict) else None
            if rel_path not in files or want is None or hashlib.sha256(files[rel_path]).digest() != want:
                sealed_ok = False; print('  seal mismatch: ' + rel_path)
        unsealed = sorted(set(files) - listed - {'Info.plist', 'PkgInfo', 'MacOS/' + NAME, '_CodeSignature/CodeResources'})
        print('  resource seal lists %d files: %s' % (len(files2), ', '.join(sorted(files2))))
        check(sealed_ok and len(files2) > 0, 'resource seal: every one of its %d files has the SHA-256 the seal records' % len(files2))
        check(not unsealed, 'resource seal: no payload file is outside the seal (%s)' % unsealed)
    else:
        check(False, 'resource seal present (Contents/_CodeSignature/CodeResources)')
    print('  SIGNING STATUS: ad hoc only. No Developer ID, not notarised; the package itself is %s.' % ('signed' if signed else 'unsigned'))

    # ---- payload against a source bundle, byte for byte (optional) --------------------------------------------------------
    if bundle:
        same = True
        files_in_bundle = []
        parent = os.path.dirname(bundle.rstrip('/'))
        for d, ds, fs in os.walk(bundle):
            for fn in fs: files_in_bundle.append(os.path.relpath(os.path.join(d, fn), parent))
        for n, m, u, g, b in payload:
            if stat.S_ISDIR(m): continue
            src = os.path.join(parent, n[2:])
            if not os.path.isfile(src) or open(src, 'rb').read() != b: same = False; print('  differs: ' + n)
        check(same and len([1 for e in payload if not stat.S_ISDIR(e[1])]) == len(files_in_bundle), 'payload files equal the bundle byte for byte')

    # ---- the Bom: the file list Installer records; it must name exactly the payload's paths -----------------------------
    try:
        bom, path_count = read_bom(members['Bom'])
        bom_paths = {pth: (mode, uid, gid, size) for pth, mode, uid, gid, size in bom}
        pay_paths = {n: (m, len(b)) for n, m, u, g, b in payload}
        print('---- Bom (%d paths)' % path_count); [print('  %o %d:%d %9d %s' % (v[0], v[1], v[2], v[3], k)) for k, v in sorted(bom_paths.items())]
        check(set(bom_paths) == set(pay_paths) and path_count == len(pay_paths), 'Bom lists exactly the payload paths (%d)' % len(pay_paths))
        check(all(v[1] == 0 and v[2] in (0, 80) for v in bom_paths.values()), 'Bom: every path owned by root (gid wheel or admin)')
        check(all(stat.S_ISDIR(pay_paths[k][0]) or bom_paths[k][3] == pay_paths[k][1] for k in pay_paths if k in bom_paths), 'Bom sizes equal the payload')
        check(all((bom_paths[k][0] & 0o7777) == (pay_paths[k][0] & 0o7777) for k in pay_paths if k in bom_paths), 'Bom modes equal the payload')
    except Exception as e:
        check(False, 'Bom readable (%s: %s)' % (type(e).__name__, e))
    if bomutils:
        r = subprocess.run([os.path.join(bomutils, 'dumpbom'), os.path.join(outdir, 'Bom')], capture_output=True, text=True)
        check(r.returncode == 0 and ('name = %s' % BUNDLE_NAME) in r.stdout and ('name = %s\n' % NAME) in r.stdout,
              "bomutils' dumpbom reads the Bom and shows the names \"%s\" and \"%s\"" % (BUNDLE_NAME, NAME))

    for w in warnings: print('WARNING: ' + w)
    print('inspect: %d failed' % fails)
    return 0 if fails == 0 else 1

if __name__ == '__main__':
    sys.exit(main())
