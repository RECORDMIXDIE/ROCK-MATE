#!/usr/bin/env python3
"""Seal a cross-built macOS plug-in bundle on Linux with an ad hoc code signature, as `codesign --force --sign -` on the
bundle does on a Mac. Python 3 standard library only.

usage: python3 -I scripts/adhoc_seal_bundle_on_linux.py "<ROCK-MATE.vst3>" [--identifier com.example.id] [--check-only]

Why: a bundle linked by LLD carries, in each slice, the LINKER's ad hoc signature (code pages only, named after the
file). It has no resource seal and nothing ties the binary to the bundle. Making that seal on the user's Mac needs
`codesign`, which needs developer tools the user may not have. This script makes the seal here, so the bundle arrives
complete and the installer has nothing to sign.

What it writes (the form Apple's codesign wrote for EARSHOT 0.1.0, a bundle built natively with the same deployment
target; this script reproduces that bundle's seal and signatures byte for byte: docs/RELEASE.md section 7):

  Contents/_CodeSignature/CodeResources   the resource seal: Apple's XML property list with `files` (SHA-1 of every file
                                          under Resources/), `files2` (SHA-256, key `hash2`), and the standard `rules`
                                          and `rules2` of a bundle. Info.plist and PkgInfo are omitted by rule; the main
                                          executable is the code itself.
  in each Mach-O slice                    an embedded signature SuperBlob (magic 0xfade0cc0) with three blobs:
     slot 0        CodeDirectory, version 0x20400, flags 0x2 (adhoc), SHA-256 (hash type 2, 32 bytes), page size 4096,
                   identifier = CFBundleIdentifier, no team, executable segment = __TEXT, 3 special slots
                   (1: SHA-256 of Info.plist, 2: of the requirements blob, 3: of CodeResources), then one hash per page
                   of the slice up to the signature
     slot 2        Requirements: the empty requirement set (12 bytes)
     slot 0x10000  the signature wrapper, empty (8 bytes): ad hoc, no certificate chain
  The signature area replaces the linker's at the same offset (the end of __LINKEDIT, 16-byte aligned). Its size is the
  SuperBlob's length plus 18000, rounded up to 16, zero-filled, as in Apple's output. LC_CODE_SIGNATURE's datasize,
  __LINKEDIT's filesize (to the end of the area) and vmsize (rounded up to 0x4000) follow, and a fat file's header is
  rewritten with each slice at the next multiple of its own alignment (alignments are kept).

What it refuses (it does only what was validated): a bundle with anything in Contents other than Info.plist, PkgInfo,
MacOS/<CFBundleExecutable>, Resources/ and _CodeSignature/; symbolic links; *.lproj folders or .DS_Store files; a slice
that is not a 64-bit little-endian Mach-O whose LC_CODE_SIGNATURE data is the last thing in the file and in __LINKEDIT.

It is not Developer ID signing and not notarisation. An ad hoc signature identifies nobody.
"""
import base64, hashlib, os, plistlib, struct, sys

PAGE = 4096
CS_ADHOC = 0x2
CMS_RESERVE = 18000            # room Apple's tool leaves in the signature area beyond the SuperBlob it writes
LINKEDIT_ROUND = 0x4000
LC_SEGMENT_64, LC_CODE_SIGNATURE = 0x19, 0x1d
REQUIREMENTS_EMPTY = struct.pack('>III', 0xfade0c01, 12, 0)     # an empty set of internal requirements
CMS_WRAPPER_EMPTY = struct.pack('>II', 0xfade0b01, 8)           # a signature wrapper with no CMS data: ad hoc

class Refuse(Exception):
    pass

# ---- the resource seal ---------------------------------------------------------------------------------------------
# The standard rules codesign writes for a bundle, in the order and spelling of Apple's file (keys in code-point order).
RULES = [
    ('^Resources/', True),
    ('^Resources/.*\\.lproj/', [('optional', True), ('weight', 1000)]),
    ('^Resources/.*\\.lproj/locversion.plist$', [('omit', True), ('weight', 1100)]),
    ('^Resources/Base\\.lproj/', [('weight', 1010)]),
    ('^version.plist$', True),
]
RULES2 = [
    ('.*\\.dSYM($|/)', [('weight', 11)]),
    ('^(.*/)?\\.DS_Store$', [('omit', True), ('weight', 2000)]),
    ('^(Frameworks|SharedFrameworks|PlugIns|Plug-ins|XPCServices|Helpers|MacOS|Library/(Automator|Spotlight|LoginItems))/', [('nested', True), ('weight', 10)]),
    ('^.*', True),
    ('^Info\\.plist$', [('omit', True), ('weight', 20)]),
    ('^PkgInfo$', [('omit', True), ('weight', 20)]),
    ('^Resources/', [('weight', 20)]),
    ('^Resources/.*\\.lproj/', [('optional', True), ('weight', 1000)]),
    ('^Resources/.*\\.lproj/locversion.plist$', [('omit', True), ('weight', 1100)]),
    ('^Resources/Base\\.lproj/', [('weight', 1010)]),
    ('^[^/]+$', [('nested', True), ('weight', 10)]),
    ('^embedded\\.provisionprofile$', [('weight', 20)]),
    ('^version\\.plist$', [('weight', 20)]),
]

def xml_escape(s):
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')

def code_resources(resource_files):
    """resource_files: {path relative to Contents: bytes}, every one under Resources/. Returns Apple's XML, as bytes."""
    out = ['<?xml version="1.0" encoding="UTF-8"?>',
           '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">',
           '<plist version="1.0">', '<dict>']
    def data(indent, raw):
        t = '\t' * indent
        out.extend([t + '<data>', t + base64.b64encode(raw).decode(), t + '</data>'])
    def rules(name, table):
        out.extend(['\t<key>%s</key>' % name, '\t<dict>'])
        for pattern, value in table:
            out.append('\t\t<key>%s</key>' % xml_escape(pattern))
            if value is True:
                out.append('\t\t<true/>')
            else:
                out.append('\t\t<dict>')
                for k, v in value:
                    out.append('\t\t\t<key>%s</key>' % k)
                    out.append('\t\t\t<true/>' if v is True else '\t\t\t<real>%d</real>' % v)
                out.append('\t\t</dict>')
        out.append('\t</dict>')
    names = sorted(resource_files)                     # code-point order, as Apple's writer sorts dictionary keys
    out.extend(['\t<key>files</key>', '\t<dict>'])
    for n in names:
        out.append('\t\t<key>%s</key>' % xml_escape(n))
        data(2, hashlib.sha1(resource_files[n]).digest())
    out.extend(['\t</dict>', '\t<key>files2</key>', '\t<dict>'])
    for n in names:
        out.extend(['\t\t<key>%s</key>' % xml_escape(n), '\t\t<dict>', '\t\t\t<key>hash2</key>'])
        data(3, hashlib.sha256(resource_files[n]).digest())
        out.append('\t\t</dict>')
    out.append('\t</dict>')
    rules('rules', RULES)
    rules('rules2', RULES2)
    out.extend(['</dict>', '</plist>', ''])
    return '\n'.join(out).encode('utf-8')

# ---- one Mach-O slice ----------------------------------------------------------------------------------------------
def seal_slice(data, identifier, info_plist, seal):
    """Returns the slice with the linker's signature replaced by a bundle-level ad hoc signature, and its cdhash."""
    b = bytearray(data)
    if struct.unpack_from('<I', b, 0)[0] != 0xfeedfacf:
        raise Refuse('a slice is not a 64-bit little-endian Mach-O')
    ncmds, sizeofcmds = struct.unpack_from('<II', b, 16)
    p = 32
    text = linkedit = sig = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', b, p)
        if cmd == LC_SEGMENT_64:
            name = bytes(b[p + 8:p + 24]).rstrip(b'\0')
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from('<QQQQ', b, p + 24)
            if name == b'__TEXT': text = (fileoff, filesize)
            if name == b'__LINKEDIT': linkedit = (p, fileoff, filesize)
        elif cmd == LC_CODE_SIGNATURE:
            sig = (p,) + struct.unpack_from('<II', b, p + 8)
        p += size
    if p != 32 + sizeofcmds: raise Refuse('load commands do not add up')
    if text is None or linkedit is None: raise Refuse('no __TEXT or no __LINKEDIT segment')
    if sig is None: raise Refuse('no LC_CODE_SIGNATURE: link with -adhoc_codesign (this script replaces a signature, it does not make room for one)')
    sig_cmd, dataoff, datasize = sig
    le_cmd, le_off, le_size = linkedit
    if dataoff % 16: raise Refuse('the signature does not start on a 16-byte boundary')
    if dataoff + datasize != len(b): raise Refuse('the signature is not the last thing in the slice')
    if le_off + le_size != len(b): raise Refuse('__LINKEDIT does not end where the slice ends')
    if not (le_off <= dataoff): raise Refuse('the signature is not inside __LINKEDIT')

    ident = identifier.encode('utf-8') + b'\0'
    n_special = 3
    n_code = (dataoff + PAGE - 1) // PAGE
    ident_offset = 88
    hash_offset = ident_offset + len(ident) + 32 * n_special
    cd_length = hash_offset + 32 * n_code
    blob_length = 12 + 3 * 8 + cd_length + len(REQUIREMENTS_EMPTY) + len(CMS_WRAPPER_EMPTY)
    new_datasize = (blob_length + CMS_RESERVE + 15) // 16 * 16

    # the load commands first: they are on the first page, whose hash goes into the signature
    struct.pack_into('<I', b, sig_cmd + 12, new_datasize)
    new_le_size = dataoff + new_datasize - le_off
    struct.pack_into('<Q', b, le_cmd + 32, (new_le_size + LINKEDIT_ROUND - 1) // LINKEDIT_ROUND * LINKEDIT_ROUND)   # vmsize
    struct.pack_into('<Q', b, le_cmd + 48, new_le_size)                                                             # filesize
    code = bytes(b[:dataoff])

    special = [hashlib.sha256(seal).digest(),                    # slot 3: the resource seal
               hashlib.sha256(REQUIREMENTS_EMPTY).digest(),      # slot 2: the requirements
               hashlib.sha256(info_plist).digest()]              # slot 1: Info.plist
    pages = [hashlib.sha256(code[i:i + PAGE]).digest() for i in range(0, dataoff, PAGE)]
    assert len(pages) == n_code
    cd = struct.pack('>IIIIIIIIIBBBBIIIIQQQQ',
                     0xfade0c02, cd_length, 0x20400, CS_ADHOC, hash_offset, ident_offset, n_special, n_code, dataoff,
                     32, 2, 0, 12, 0,          # hash size, hash type SHA-256, platform, log2(page size), spare
                     0, 0, 0, 0,               # scatter offset, team offset, spare, 64-bit code limit
                     text[0], text[1], 0)      # executable segment: base, limit, flags
    assert len(cd) == ident_offset
    cd += ident + b''.join(special) + b''.join(pages)
    assert len(cd) == cd_length
    off_cd = 12 + 3 * 8
    off_req = off_cd + cd_length
    off_cms = off_req + len(REQUIREMENTS_EMPTY)
    blob = struct.pack('>III', 0xfade0cc0, blob_length, 3) \
         + struct.pack('>II', 0, off_cd) + struct.pack('>II', 2, off_req) + struct.pack('>II', 0x10000, off_cms) \
         + cd + REQUIREMENTS_EMPTY + CMS_WRAPPER_EMPTY
    assert len(blob) == blob_length
    return code + blob + bytes(new_datasize - blob_length), hashlib.sha256(cd).digest()[:20]

# ---- fat files ---------------------------------------------------------------------------------------------------------
def split(binary):
    """[(cputype, cpusubtype, align, bytes)] and whether the file is fat."""
    if struct.unpack_from('>I', binary, 0)[0] == 0xcafebabe:
        out = []
        for i in range(struct.unpack_from('>I', binary, 4)[0]):
            cputype, sub, off, size, align = struct.unpack_from('>iiIII', binary, 8 + 20 * i)
            out.append((cputype, sub, align, binary[off:off + size]))
        return out, True
    return [(0, 0, 0, binary)], False

def join(slices):
    header = bytearray(struct.pack('>II', 0xcafebabe, len(slices)))
    body = bytearray()
    pos = 8 + 20 * len(slices)
    for cputype, sub, align, data in slices:
        start = (pos + (1 << align) - 1) >> align << align
        header += struct.pack('>iiIII', cputype, sub, start, len(data), align)
        body += bytes(start - pos) + data
        pos = start + len(data)
    return bytes(header + body)

# ---- the bundle ---------------------------------------------------------------------------------------------------------
def read_bundle(bundle):
    contents = os.path.join(bundle, 'Contents')
    if not os.path.isfile(os.path.join(contents, 'Info.plist')): raise Refuse('no Contents/Info.plist')
    info_bytes = open(os.path.join(contents, 'Info.plist'), 'rb').read()
    info = plistlib.loads(info_bytes)
    exe = info.get('CFBundleExecutable')
    if not exe or not os.path.isfile(os.path.join(contents, 'MacOS', exe)): raise Refuse('no Contents/MacOS/<CFBundleExecutable>')
    resources = {}
    for d, ds, fs in os.walk(contents):
        rel_dir = os.path.relpath(d, contents)
        for name in ds + fs:
            full = os.path.join(d, name)
            rel = name if rel_dir == '.' else rel_dir + '/' + name
            if os.path.islink(full): raise Refuse('symbolic link in the bundle: ' + rel)
            if name == '.DS_Store' or name.endswith('.lproj'): raise Refuse('not handled: ' + rel)
            if os.path.isdir(full):
                if rel not in ('MacOS', 'Resources', '_CodeSignature') and not rel.startswith('Resources/'): raise Refuse('unexpected folder: ' + rel)
                continue
            if rel in ('Info.plist', 'PkgInfo', 'MacOS/' + exe, '_CodeSignature/CodeResources'): continue
            if not rel.startswith('Resources/'): raise Refuse('unexpected file: ' + rel)
            resources[rel] = open(full, 'rb').read()
    return contents, info_bytes, info, exe, resources

def main():
    args = [a for a in sys.argv[1:]]
    check_only = '--check-only' in args
    identifier = None
    if '--identifier' in args: identifier = args[args.index('--identifier') + 1]
    pos = [a for i, a in enumerate(args) if not a.startswith('--') and (i == 0 or args[i - 1] != '--identifier')]
    if len(pos) != 1:
        print(__doc__); return 2
    bundle = pos[0].rstrip('/')
    try:
        contents, info_bytes, info, exe, resources = read_bundle(bundle)
        identifier = identifier or info.get('CFBundleIdentifier')
        if not identifier: raise Refuse('no CFBundleIdentifier and no --identifier')
        seal = code_resources(resources)
        binary_path = os.path.join(contents, 'MacOS', exe)
        slices, fat = split(open(binary_path, 'rb').read())
        sealed, hashes = [], []
        for cputype, sub, align, data in slices:
            new, cdhash = seal_slice(data, identifier, info_bytes, seal)
            sealed.append((cputype, sub, align, new)); hashes.append((cputype, cdhash, len(data), len(new)))
        binary = join(sealed) if fat else sealed[0][3]
    except Refuse as e:
        print('adhoc_seal: REFUSED: %s' % e, file=sys.stderr); return 1
    if check_only:
        print('adhoc_seal: %s can be sealed (nothing written)' % bundle); return 0
    os.makedirs(os.path.join(contents, '_CodeSignature'), exist_ok=True)
    mode = os.stat(binary_path).st_mode & 0o777
    for path, content in ((os.path.join(contents, '_CodeSignature', 'CodeResources'), seal), (binary_path, binary)):
        tmp = path + '.sealing'
        with open(tmp, 'wb') as f: f.write(content)
        os.replace(tmp, path)
    os.chmod(binary_path, mode)
    os.chmod(os.path.join(contents, '_CodeSignature', 'CodeResources'), 0o644)
    names = {0x01000007: 'x86_64', 0x0100000C: 'arm64', 0: 'thin'}
    print('adhoc_seal: %s sealed ad hoc as %s: %d resource files in the seal' % (bundle, identifier, len(resources)))
    for cputype, cdhash, before, after in hashes:
        print('adhoc_seal:   %-6s cdhash %s (slice %d -> %d bytes)' % (names.get(cputype, hex(cputype)), cdhash.hex(), before, after))
    return 0

if __name__ == '__main__':
    sys.exit(main())
