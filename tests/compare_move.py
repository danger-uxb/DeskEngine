# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Compares the movement helpers in src/play.cpp with the original routines, run
# unmodified in the emulator on the loaded zones:
#   1010:17a2 edge test, 1010:172e hotspot lookup, 1010:2708 sliding round
#   obstacles, 1010:076e walking frames, 1010:bc8c camera.
# usage: compare_move.py [cells_per_zone]   (default: every cell of every zone)
import sys, ctypes, random, time
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from paths import MEMDUMP, IMPORTS, DAW, LIBMV
from orig_engine import OriginalEngine
lib = ctypes.CDLL(LIBMV); assert lib.mv_load(DAW.encode())
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
def fp(s, o): v = e.r32(s, o); return v >> 16, v & 0xffff
tick = [0]
e.import_stub(eng._off("GETTICKCOUNT"), "GETTICKCOUNT", 0, lambda emu: tick[0])
zs, zo = fp(ds, 0x6e); nz = e.r16(ds, 0x72)
zones = [fp(zs, zo + 4 * i) for i in range(nz)]
per = int(sys.argv[1]) if len(sys.argv) > 1 else 0
rnd = random.Random(1)
dirs = [(dx, dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dx or dy]
stats = {}
def check(name, orig, mine, info):
    s = stats.setdefault(name, [0, 0])
    if orig == mine: s[0] += 1
    else:
        s[1] += 1
        if s[1] <= 5: print(f"{name} differs {info}: original {orig}, port {mine}")
t = time.time()
for z, (s, o) in enumerate(zones):
    w, h = e.r16(s, o + 0xa), e.r16(s, o + 0xc)
    hs_s, hs_o = fp(s, o + 0x7aa); nh = e.r16(s, o + 0x7ae)
    hptr = [fp(hs_s, hs_o + 4 * k) for k in range(nh)]
    cells = [(x, y) for y in range(-1, h + 1) for x in range(-1, w + 1)]
    if per: cells = rnd.sample(cells, min(per, len(cells)))
    for x, y in cells:
        check("edge", e.call(0x1010, 0x17A2, [o, s, y & 0xffff, x & 0xffff]) & 0xffff,
              lib.mv_edge(z, x, y) & 0xffff, (z, x, y))
        if 0 <= x < w and 0 <= y < h:
            r = e.call(0x1010, 0x172E, [o, s, y, x])
            p = (r >> 16, r & 0xffff)
            orig = hptr.index(p) if r else -1
            check("hotspot", orig, lib.mv_hotspot(z, x, y), (z, x, y))
            for dx, dy in dirs:
                for flag in (0, 1):
                    for odd in (0, 1):
                        tick[0] = odd
                        r = e.call(0x1010, 0x2708, [o, s, flag, 0x5c, ds, dy & 0xffff, dx & 0xffff, y, x]) & 0xffff
                        check("slide", r, lib.mv_slide(z, x, y, dx, dy, flag, odd) & 0xffff, (z, x, y, dx, dy, flag, odd))
# walking frames, every character, every pose and direction
cs, co = fp(ds, 0x8a); nc = e.r16(ds, 0x8e)
for c in range(nc):
    s, o = fp(cs, co + 4 * c)
    for anim in range(4):
        for dx, dy in dirs + [(0, 0)]:
            e.call(0x1010, 0x076E, [o, s, anim, 0x5c, ds, dy & 0xffff, dx & 0xffff])
            check("frame", e.r16(s, o + 0x3c), lib.mv_frame(c, anim, dx, dy) & 0xffff, (c, anim, dx, dy))
# camera, for an 18x18 and a 9x9 zone, every hero position
for z in (next(i for i, (s, o) in enumerate(zones) if e.r16(s, o + 0xa) == 18),
          next(i for i, (s, o) in enumerate(zones) if e.r16(s, o + 0xa) == 9)):
    s, o = zones[z]; w = e.r16(s, o + 0xa)
    e.w32(ds, 0x1a2, (s << 16) | o)
    for hy in range(w):
        for hx in range(w):
            e.w16(ds, 0x10a2, hx * 32); e.w16(ds, 0x10a4, hy * 32)
            e.call(0x1010, 0xBC8C, [0, ds])
            cx, cy = ctypes.c_int(), ctypes.c_int(); lib.mv_camera(w, hx, hy, ctypes.byref(cx), ctypes.byref(cy))
            check("camera", (e.r16(ds, 0x1076), e.r16(ds, 0x1078)), (cx.value, cy.value), (z, hx, hy))
for k, (good, bad) in stats.items(): print(f"{k:8s} identical {good:8d}  differ {bad}")
print(f"{time.time() - t:.0f}s")
