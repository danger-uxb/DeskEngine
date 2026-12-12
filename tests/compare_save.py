# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Saved worlds (.WLD) against the original's own save and open routines, run
# unmodified in the emulator (1010:c3aa save, 1010:cb72 open):
#   1. the port plays a world at random and saves it          -> file P1
#   2. the original opens P1 and saves again -> O1; the port does the same -> Q1
#   3. both open O1 and save again                              -> O2 and Q2
# O1 must equal Q1 and O2 equal Q2, byte for byte. (Each open and save flips the
# sign of the time field, as the original does, so P1 itself differs there.)
# usage: compare_save.py [games] [ticks]
import sys, os, ctypes, random
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import MEMDUMP, IMPORTS, DAW
from orig_engine import OriginalEngine
from orig_save import OrigSave, retf_bytes

games = int(sys.argv[1]) if len(sys.argv) > 1 else 20
ticks = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
EXE = os.path.join(os.path.dirname(DAW), "DESKADV.EXE")
lib = ctypes.CDLL(os.environ.get("LIBM6", "/home/claude/libm6.so")); assert lib.m6_load(DAW.encode(), EXE.encode())
lib.m6_save.argtypes = [ctypes.c_int64, ctypes.c_char_p, ctypes.c_int]
lib.m6_load_file.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_int64]

eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
NOW = 2_000_000_000
e.hook_function(0x1008, 0x59B6, lambda emu: emu.return_far(NOW, 0))             # time()
def stub(sel, off, value=0):
    n = retf_bytes(sel, off); e.hook_function(sel, off, lambda emu: emu.return_far(value, n))
for sel, off in [(0x1010, 0xE43C), (0x1018, 0x6E34), (0x1018, 0x0670), (0x1018, 0x9C32), (0x1020, 0x124A), (0x1018, 0x0000), (0x1008, 0x205C)]:
    stub(sel, off)
stub(0x1010, 0xA50A, 1)          # reload the zones from DESKTOP.DAW: tiles of unsaved zones never reach a file
wallclock = [0]                                               # clock() (1008:5d86): moves on 50 s a call (bug 27)
def tick_clock(emu):
    wallclock[0] += 50000; emu.return_far(wallclock[0], retf_bytes(0x1008, 0x5D86))
e.hook_function(0x1008, 0x5D86, tick_clock)
sv = OrigSave(eng)
assert eng.generate(1, 2)                                     # a document the original has set up once

def first_diff(a, b):
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]: return i
    return min(len(a), len(b)) if len(a) != len(b) else -1

rnd = random.Random(11)
stats = {'games': 0, 'same': 0, 'differ': 0, 'bytes': 0}
buf = ctypes.create_string_buffer(1 << 20)
for k in range(games):
    seed, size = rnd.randrange(0, 4000), 1 + k % 3
    if not lib.m6_play(seed, size, ticks, rnd.randrange(1 << 30)): continue
    n = lib.m6_save(NOW, buf, len(buf)); p1 = buf.raw[:n]
    try:
        sv.load(p1)
        # The original's state 11 (1018:291a) then enters the saved zone, kept in view
        # +0x90, through the door transition; that is where doc +0x1a2 comes from.
        zsel, zoff = e.r32(ds, 0x6e) >> 16, e.r32(ds, 0x6e) & 0xFFFF
        e.w32(ds, 0x1a2, e.r32(zsel, zoff + 4 * e.r16(eng.view_sel, 0x90)))
        e.w16(ds, 0x4a, 3); e.w16(ds, 0x50, 0)
        o1, _ = sv.save()
        assert o1[:9] == b"INDYSAV44" 
    except Exception as ex:
        print(f"seed {seed} size {size}: original failed: {ex}"); stats['differ'] += 1; continue
    def port_trip(f):
        if not lib.m6_load_file(f, len(f), NOW): return b""
        n2 = lib.m6_save(NOW, buf, len(buf)); return buf.raw[:n2]
    def orig_trip(f):
        sv.load(f)
        zsel, zoff = e.r32(ds, 0x6e) >> 16, e.r32(ds, 0x6e) & 0xFFFF
        e.w32(ds, 0x1a2, e.r32(zsel, zoff + 4 * e.r16(eng.view_sel, 0x90)))
        e.w16(ds, 0x4a, 3); e.w16(ds, 0x50, 0)
        return sv.save()[0]
    q1 = port_trip(p1)
    o2 = orig_trip(o1); q2 = port_trip(o1)
    stats['games'] += 1; stats['bytes'] += len(o1) + len(o2)
    if o1 == q1 and o2 == q2 and len(o1) == len(p1): stats['same'] += 1
    else:
        stats['differ'] += 1
        for a, b, what in ((o1, q1, "first trip"), (o2, q2, "second trip")):
            d = first_diff(a, b)
            if d >= 0:
                print(f"seed {seed} size {size}: {what} differs at byte {d} of {len(a)}")
                print("   original", a[max(0, d - 8):d + 16].hex(), "\n   port    ", b[max(0, d - 8):d + 16].hex())
print(f"saves: {stats['games']} games, {stats['same']} the same both ways, {stats['differ']} differ, "
      f"{stats['bytes']} bytes compared")
