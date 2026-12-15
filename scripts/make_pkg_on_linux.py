#!/usr/bin/env python3
"""Build a flat macOS component package (.pkg) on Linux.

usage: make_pkg_on_linux.py <stage-root> <scripts-dir> <Bom> <identifier> <version>
                            <install-location> <bundle-rel-path> <bundle-id> <out.pkg>

No <bundle> entries are written: with them, Installer may 'upgrade' a copy of the
same bundle found anywhere on disk (e.g. in Downloads) instead of installing at
install-location. Without them the payload always lands at install-location.

The Bom must be made with bomutils' mkbom from the same stage root (uid/gid 0).
Payload and Scripts are gzip-compressed cpio (odc) archives; the package is a xar
archive with a zlib-compressed TOC and SHA-1 checksums, as pkgbuild writes.
"""
import gzip, hashlib, io, os, stat, struct, sys, time, zlib
from xml.sax.saxutils import escape

def cpio_odc(root):
    out = io.BytesIO(); ino = 1
    def entry(name, mode, data, nlink, mtime):
        nonlocal ino
        nb = name.encode() + b'\0'
        hdr = '070707%06o%06o%06o%06o%06o%06o%06o%011o%06o%011o' % (0, ino, mode, 0, 0, nlink, 0, mtime, len(nb), len(data))
        out.write(hdr.encode()); out.write(nb); out.write(data); ino += 1
    paths = ['.']
    for d, ds, fs in os.walk(root):
        ds.sort()
        rel = os.path.relpath(d, root)
        for n in ds + sorted(fs):
            paths.append('./' + os.path.normpath(os.path.join(rel, n)) if rel != '.' else './' + n)
    files = 0; size = 0
    for p in paths:
        full = os.path.join(root, p)
        st = os.lstat(full); m = stat.S_IMODE(st.st_mode)
        if stat.S_ISDIR(st.st_mode):
            entry(p, stat.S_IFDIR | m, b'', 2, int(st.st_mtime))
        else:
            data = open(full, 'rb').read(); size += len(data); files += 1
            entry(p, stat.S_IFREG | m, data, 1, int(st.st_mtime))
    entry('TRAILER!!!', 0, b'', 1, 0)
    return out.getvalue(), len(paths), size

def gz(data):
    b = io.BytesIO()
    with gzip.GzipFile(fileobj=b, mode='wb', mtime=0) as g: g.write(data)
    return b.getvalue()

def xar(members):
    """members: list of (name, bytes). Stored as application/octet-stream."""
    heap = io.BytesIO(); heap.write(b'\0' * 20)       # TOC checksum goes first
    now = time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime())
    files = []
    for i, (name, data) in enumerate(members, start=1):
        off = heap.tell(); heap.write(data); h = hashlib.sha1(data).hexdigest()
        files.append(f'''<file id="{i}"><data><length>{len(data)}</length><offset>{off}</offset><size>{len(data)}</size><encoding style="application/octet-stream"/><extracted-checksum style="sha1">{h}</extracted-checksum><archived-checksum style="sha1">{h}</archived-checksum></data><ctime>{now}</ctime><mtime>{now}</mtime><atime>{now}</atime><group>wheel</group><gid>0</gid><user>root</user><uid>0</uid><mode>0644</mode><type>file</type><name>{escape(name)}</name></file>''')
    toc = (f'<?xml version="1.0" encoding="UTF-8"?>\n<xar><toc><checksum style="sha1"><offset>0</offset><size>20</size></checksum>'
           f'<creation-time>{now}</creation-time>' + ''.join(files) + '</toc></xar>').encode()
    ztoc = zlib.compress(toc, 9)
    h = heap.getvalue(); h = hashlib.sha1(ztoc).digest() + h[20:]
    header = struct.pack('>4sHHQQI', b'xar!', 28, 1, len(ztoc), len(toc), 1)
    return header + ztoc + h

def main():
    root, scripts, bom, ident, ver, loc, bundle, bid, out = sys.argv[1:10]
    payload, nfiles, size = cpio_odc(root)
    sc, _, _ = cpio_odc(scripts)
    has_pre = os.path.exists(os.path.join(scripts, 'preinstall'))
    has_post = os.path.exists(os.path.join(scripts, 'postinstall'))
    script_tags = ('<preinstall file="./preinstall"/>' if has_pre else '') + ('<postinstall file="./postinstall"/>' if has_post else '')
    pkginfo = f'''<?xml version="1.0" encoding="utf-8"?>
<pkg-info overwrite-permissions="true" identifier="{ident}" postinstall-action="none" version="{ver}" format-version="2" generator-version="RECORDMIXDIE cross-build" install-location="{loc}" auth="root">
    <payload numberOfFiles="{nfiles}" installKBytes="{(size + 1023) // 1024}"/>
    {'<scripts>' + script_tags + '</scripts>' if script_tags else '<scripts/>'}
</pkg-info>
'''.encode()
    members = [('Bom', open(bom, 'rb').read()), ('Payload', gz(payload)), ('Scripts', gz(sc)), ('PackageInfo', pkginfo)]
    open(out, 'wb').write(xar(members))
    print(f'wrote {out}: {nfiles} payload entries, {size} bytes')

if __name__ == '__main__':
    main()
