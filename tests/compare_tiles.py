# Compares every world screen's tiles (with items drawn in) against the original.
import sys, ctypes
sys.argv = [sys.argv[0], '0', '1'] + sys.argv[1:]
exec(open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), 'compare_world.py')).read().split("stats = {")[0])
# snapshot zone tile memory too (the original draws items into it)
tilemem = []
for i in range(nz):
    s, o = fp(zs, zo + 4 * i); tilemem.append((s, o, e.rd(s, o + 0xe, 18 * 18 * 6)))
lo, hi = int(sys.argv[3]), int(sys.argv[4]); good = bad = 0
for size in (1, 2, 3):
    for seed in range(lo, hi):
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        for s, o, m in tilemem: e.uc.mem_write(e.lin(s, o + 0xe), m)
        e.w16(ds, 0xc40, 0)
        if not eng.generate(seed, size): continue
        lib.wf_gen_keep(seed, size)
        W = eng.world(); diff = 0
        for c in W:
            z = c[0]
            if z < 0: continue
            s, o = fp(zs, zo + 4 * z); w = e.r16(s, o + 0xa); h = e.r16(s, o + 0xc)
            for y in range(h):
                for x in range(w):
                    for L in range(3):
                        if e.r16(s, o + 0xe + ((y * 18 + x) * 3 + L) * 2) != lib.wf_tile(z, x, y, L) & 0xffff: diff += 1
        if diff: bad += 1; print("seed", seed, "size", size, "tiles differ:", diff)
        else: good += 1
print("worlds with identical tiles", good, "differ", bad)
