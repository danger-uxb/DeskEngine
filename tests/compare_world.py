# Compares the full ported world generator with the original, seed by seed.
# usage: compare_world.py first_seed last_seed [sizes] [-v]
import sys, struct, ctypes, time
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from paths import MEMDUMP, IMPORTS, DAW, LIBWG, LIBWF, TESTS
from orig_engine import OriginalEngine
lib = ctypes.CDLL(LIBWF); assert lib.wf_load(DAW.encode())
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
def fp(s, o): v = e.r32(s, o); return v >> 16, v & 0xffff
# snapshot every hotspot's enabled + argument words so each world starts from freshly loaded zones
zs, zo = fp(ds, 0x6e); nz = e.r16(ds, 0x72); hot = []
for i in range(nz):
    s, o = fp(zs, zo + 4 * i); hs, ho = fp(s, o + 0x7aa)
    for k in range(e.r16(s, o + 0x7ae)):
        a, b = fp(hs, ho + 4 * k); hot.append((a, b, e.r16(a, b + 8), e.r16(a, b + 0xe)))
snap = {}
def at_post(emu): snap['rs'] = emu.r32(0x1028, 0xCC8)
e.hook_function(0x1020, 0x06ca, at_post)
verbose = '-v' in sys.argv; args = [a for a in sys.argv[1:] if a != '-v']
lo, hi = int(args[0]), int(args[1]); sizes = [int(c) for c in args[2]] if len(args) > 2 else [1, 2, 3]
stats = {'ok': 0, 'fail_both': 0, 'bad': 0}; t = time.time()
for size in sizes:
    for seed in range(lo, hi):
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        e.w16(ds, 0xc40, 0); snap.clear()
        try: r = eng.generate(seed, size)
        except Exception as ex: print("orig error", seed, size, ex); stats['bad'] += 1; continue
        cells = (ctypes.c_int16 * 600)(); rs = ctypes.c_uint32(); goal = ctypes.c_int(); flag = ctypes.c_int(0)
        ok = lib.wf_generate(seed, size, cells, ctypes.byref(rs), ctypes.byref(goal), ctypes.byref(flag))
        if ok != (1 if r else 0):
            stats['bad'] += 1; print(f"seed {seed} size {size}: original {'ok' if r else 'failed'}, port {'ok' if ok else 'failed'}"); continue
        if not ok: stats['fail_both'] += 1; continue
        W = eng.world(); diffs = []
        for i in range(100):
            o = W[i]; m = cells[i * 6:i * 6 + 6]
            ov = (o[0], o[1], o[2], o[3], o[4], o[5]) if o[0] >= 0 else (o[0],)
            mv = tuple(m) if m[0] >= 0 else (m[0],)
            if ov != mv: diffs.append((i, ov, mv))
        if diffs or rs.value != snap.get('rs'):
            stats['bad'] += 1
            print(f"seed {seed} size {size}: {len(diffs)} cells differ, rng {'same' if rs.value == snap.get('rs') else 'differs'}")
            if verbose:
                for d in diffs[:12]: print("   cell", d[0], "orig", d[1], "port", d[2])
        else: stats['ok'] += 1
print(stats, f"{time.time() - t:.0f}s")
