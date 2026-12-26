#!/usr/bin/env python3
# Lists what an app takes from the system's libraries: imports.py <app.rpx>
import struct, sys, zlib
b = open(sys.argv[1], 'rb').read(); off, = struct.unpack_from('>I', b, 32); n, = struct.unpack_from('>H', b, 48)
S = [struct.unpack_from('>10I', b, off + 40 * i) for i in range(n)]
def data(s):
    d = b[s[4]:s[4] + s[5]]; return zlib.decompress(d[4:]) if s[2] & 0x08000000 else d
N = data(S[struct.unpack_from('>H', b, 50)[0]]); name = lambda i: N[S[i][0]:N.index(b'\0', S[i][0])].decode()
T = next(s for s in S if s[1] == 2); Y = data(T); Z = data(S[T[6]])
for k in range(0, len(Y), 16):
    a, v, z, i, o, h = struct.unpack_from('>IIIBBH', Y, k)
    if h < n and S[h][1] == 0x80000002 and a: print(name(h)[9:], Z[a:Z.index(b'\0', a)].decode(), 'type', i & 15, 'bind', i >> 4)
