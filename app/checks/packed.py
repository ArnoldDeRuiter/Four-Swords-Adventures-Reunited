#!/usr/bin/env python3
# Checks the finished package itself: that it holds exactly the given app, and that the console can load that: packed.py <app.wuhb> <app.rpx>
import pathlib, subprocess, sys
bundle, app = (open(p, 'rb').read() for p in sys.argv[1:3])
at = bundle.find(b'\x7fELF')
if at < 0 or bundle[at:at + len(app)] != app: sys.exit(f'{sys.argv[1]} does NOT hold {sys.argv[2]}')
print('The package holds this app')
sys.exit(subprocess.run([sys.executable, '-I', str(pathlib.Path(__file__).with_name('loadable.py')), sys.argv[2]]).returncode)
