#!/usr/bin/env python3
"""Packs the game for an LG TV:  make-ipk.py <build folder> <the toolchain's sysroot> <output .ipk>. It holds the game's code: keep it to yourself."""
import gzip, io, json, pathlib, sys, tarfile

APP, VERSION = 'org.reunited.fourswords', '0.2.0'
build, sysroot, out = map(pathlib.Path, sys.argv[1:])
here = pathlib.Path(__file__).resolve().parent
icon = (here / 'webos-icon.png').read_bytes()
info = {'id': APP, 'version': VERSION, 'vendor': 'Reunited', 'type': 'native', 'main': 'four-swords', 'title': 'Four Swords Adventures: Reunited',
        'icon': 'icon.png', 'largeIcon': 'icon.png', 'requiredPermissions': []}
app = f'usr/palm/applications/{APP}/'
files = [
    (app + 'appinfo.json', json.dumps(info, indent=1).encode(), 0o644),
    (app + 'four-swords', (build / 'four-swords').read_bytes(), 0o755),
    (app + 'icon.png', icon, 0o644),
    (app + 'lib/libSDL2-2.0.so.0', (sysroot / 'usr/lib/libSDL2-2.0.so.0').read_bytes(), 0o755),
    (f'usr/palm/packages/{APP}/packageinfo.json', json.dumps({'id': APP, 'version': VERSION, 'app': APP}).encode(), 0o644),
]
size = sum(len(f[1]) for f in files)
control = f'''Package: {APP}
Version: {VERSION}
Section: games
Priority: optional
Architecture: arm
Installed-Size: {size}
Maintainer: nobody <nobody@example.com>
Description: Four Swords Adventures, made from your own disc
webOS-Package-Format-Version: 2
webOS-Packager-Version: x.y.x
'''.encode()


def packed(entries):
    raw, folders = io.BytesIO(), set()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.GNU_FORMAT) as tar:
        for name, data, mode in entries:
            for parent in reversed(pathlib.PurePosixPath(name).parents[:-1]):
                if parent not in folders:
                    folders.add(parent)
                    folder = tarfile.TarInfo(str(parent))
                    folder.type, folder.mode = tarfile.DIRTYPE, 0o755
                    tar.addfile(folder)
            entry = tarfile.TarInfo(name)
            entry.size, entry.mode = len(data), mode
            tar.addfile(entry, io.BytesIO(data))
    return gzip.compress(raw.getvalue(), mtime=0)


with open(out, 'wb') as f:
    f.write(b'!<arch>\n')
    for name, data in (('debian-binary', b'2.0\n'), ('control.tar.gz', packed([('control', control, 0o644)])), ('data.tar.gz', packed(files))):
        f.write(f'{name:<16}{0:<12}{0:<6}{0:<6}{"100644":<8}{len(data):<10}`\n'.encode() + data + b'\n' * (len(data) % 2))
