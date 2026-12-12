# Compares hotspot arguments (items/characters placed per screen) after generation.
import sys, ctypes
sys.argv = [sys.argv[0], '0', '1'] + sys.argv[1:]
src = open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), 'compare_world.py')).read().split("stats = {")[0]
exec(src)
lo, hi = int(sys.argv[3]), int(sys.argv[4]); bad = good = 0
for size in (1, 2, 3):
    for seed in range(lo, hi):
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        e.w16(ds, 0xc40, 0)
        r = eng.generate(seed, size)
        if not r: continue
        orig = [e.r16(a, b + 0xe) for a, b, en, arg in hot]
        buf = (ctypes.c_int16 * len(hot))()
        lib.wf_hotspots(seed, size, buf, len(hot))
        mine = [v & 0xffff for v in buf]
        if mine != orig:
            bad += 1; d = [i for i in range(len(hot)) if mine[i] != orig[i]]
            print("seed", seed, "size", size, "hotspots differ:", len(d), [(i, orig[i], mine[i]) for i in d[:5]])
        else: good += 1
print("hotspots identical", good, "differ", bad)
