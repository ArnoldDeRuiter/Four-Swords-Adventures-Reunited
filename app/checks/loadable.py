#!/usr/bin/env python3
# Checks that the console's loader can place an app, which Cemu doesn't: loadable.py <app.rpx>
# It puts the data at any multiple of what the file's information asks for (4 KB), and refuses the app with error 160-2203
# if a section then isn't aligned as it wants
import struct, sys, zlib
b = open(sys.argv[1], 'rb').read()
off, = struct.unpack_from('>I', b, 32); n, = struct.unpack_from('>H', b, 48)
S = [struct.unpack_from('>10I', b, off + 40 * i) for i in range(n)]
info = struct.unpack_from('>7I', b, next(s for s in S if s[1] == 0x80000004)[4])
bad = 0
for i, s in enumerate(S):
    if not s[2] & 2 or not s[3]: continue
    base, align = (0x02000000, info[2]) if s[3] < 0x10000000 else (0x10000000, info[4]) if s[3] < 0xC0000000 else (0xC0000000, info[6])
    if s[8] > align or (s[3] - base) % max(1, s[8]): bad += 1; print(f'Section {i} at {s[3]:08X} wants a multiple of {s[8]:X}, but the app asks for {align:X}')
if bad: sys.exit('The console would refuse this app (160-2203)')
print('The console can place this app')
