# Compares the ported layout (stages 1-2) with the original generator, seed by seed.
import sys, struct, ctypes, time
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from paths import MEMDUMP, IMPORTS, DAW, LIBWG, LIBWF, TESTS
from orig_engine import OriginalEngine
from unicorn.x86_const import *
lib = ctypes.CDLL(LIBWG)
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW)
eng.load()
snap = {}
def h(emu):
    bp = emu.reg(UC_X86_REG_BP); ss = emu.reg(UC_X86_REG_SS)
    snap['g'] = struct.unpack("<100h", emu.rd(ss, bp - 0x106, 200)); snap['rs'] = emu.r32(0x1028, 0xCC8)
    snap['n'] = snap.get('n', 0) + 1
eng.emu.hook_function(0x1010, 0x8DEA, h)
seeds = range(int(sys.argv[1]), int(sys.argv[2])); bad = 0; t = time.time()
for size in (1, 2, 3):
    for s in seeds:
        snap.clear()
        try: eng.generate(s, size)
        except Exception as e: print("orig error", s, size, e); bad += 1; continue
        cells = (ctypes.c_int16 * 100)(); rs = ctypes.c_uint32()
        lib.wg_generate(s, size, cells, ctypes.byref(rs))
        if tuple(cells) != snap['g'] or rs.value != snap['rs'] or snap['n'] != 1:
            bad += 1
            if bad <= 5: print("MISMATCH seed", s, "size", size, "passes", snap['n'], "rng", rs.value == snap['rs'])
print("mismatches", bad, "of", 3 * len(seeds), f"{time.time()-t:.0f}s")
