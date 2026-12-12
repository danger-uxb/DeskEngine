# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Compares the script interpreter in src/play_script.cpp with the original's
# (1010:2910 conditions, 1010:2eb6 instructions), run unmodified in the emulator.
#
# For every zone with scripts, each action is aimed at with an event built from
# its own conditions (where the hero must stand, what he bumps, which item is
# used), plus random counters, dice, cell flags and inventories. Both sides start
# from the same generated world; afterwards the zone's tiles, hotspots, actions,
# monsters, counter, dice, hero, cell flags, random state and the item on show
# must match. The original's drawing, sound and dialog routines are stubbed out;
# inventory changes are compared as the calls each side makes.
#
# usage: compare_script.py [seed] [cases_per_action]
import sys, os, ctypes, random, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capstone
from paths import MEMDUMP, IMPORTS, DAW, LIBSC
from orig_engine import OriginalEngine

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
reps = int(sys.argv[2]) if len(sys.argv) > 2 else 3
lib = ctypes.CDLL(LIBSC); assert lib.sc_load(DAW.encode())
assert lib.sc_world(seed, 2)
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
assert eng.generate(seed, 2)
def fp(s, o): v = e.r32(s, o); return v >> 16, v & 0xFFFF

# ---- stubs for drawing, sound and dialogs (each returns as the routine's own RETF would)
segbin = {0x1000: 'Code1', 0x1008: 'Code2', 0x1010: 'Code3', 0x1018: 'Code4', 0x1020: 'Code5'}
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
def retf_bytes(sel, off):
    b = open(os.path.join(MEMDUMP, segbin[sel] + '.bin'), 'rb').read()
    for ins in md.disasm(b[off:off + 0x2000], off):
        if ins.mnemonic == 'retf': return int(ins.op_str, 0) if ins.op_str else 0
    raise RuntimeError(f"no retf in {sel:04x}:{off:04x}")
calls = []
def stub(sel, off, value=0, record=None):
    n = retf_bytes(sel, off)
    def h(emu):
        if record: record(emu)
        emu.return_far(value, n)
    e.hook_function(sel, off, h)
for sel, off in [(0x1010, 0xE43C), (0x1018, 0x0670), (0x1010, 0x4480), (0x1010, 0xE934), (0x1010, 0xEADE),
                 (0x1010, 0xEB1C), (0x1010, 0x12EC), (0x1018, 0x7310), (0x1018, 0xA172)]:
    stub(sel, off)
stub(0x1000, 0x4606, 1)                                   # CDialog::DoModal
clock = [0]
def tick(emu): clock[0] += 50000
stub(0x1008, 0x5D86, None, lambda emu: (tick(emu), emu.setreg(__import__('unicorn').x86_const.UC_X86_REG_AX, clock[0] & 0xFFFF),
                                         emu.setreg(__import__('unicorn').x86_const.UC_X86_REG_DX, clock[0] >> 16)))
tiles_s, tiles_o = fp(ds, 0x60)
tile_ptr = lambda t: e.r32(tiles_s, tiles_o + 4 * t)
ptr_tile = {}
def tile_of(ptr):
    if not ptr_tile:
        n = e.r16(ds, 0x64)
        for t in range(n): ptr_tile[tile_ptr(t)] = t
    return ptr_tile.get(ptr, -1)
stub(0x1018, 0xAFBA, 0, lambda emu: calls.append(('add', tile_of(emu.r32(emu.reg(__import__('unicorn').x86_const.UC_X86_REG_SS), emu.reg(__import__('unicorn').x86_const.UC_X86_REG_SP) + 8)))))
stub(0x1018, 0xB1EA, 0, lambda emu: calls.append(('remove', tile_of(emu.r32(emu.reg(__import__('unicorn').x86_const.UC_X86_REG_SS), emu.reg(__import__('unicorn').x86_const.UC_X86_REG_SP) + 8)))))

# ---- a view object for the scripts: +0x24 points at the document
view = e.alloc(0x200)
e.w32(view, 0x24, ds << 16)
# an inventory the original can read: CObArray data at doc +0x7c, count at +0x80
inv_sel = e.alloc(0x2000)
def set_inventory(items):
    for i, t in enumerate(items):
        e.w32(inv_sel, 0x100 + 16 * i + 4, tile_ptr(t))
        e.w32(inv_sel, 4 * i, (inv_sel << 16) | (0x100 + 16 * i))
    e.w32(ds, 0x7C, inv_sel << 16); e.w16(ds, 0x80, len(items))

zs, zo = fp(ds, 0x6E); nz = e.r16(ds, 0x72)
zones = [fp(zs, zo + 4 * i) for i in range(nz)]
cells = eng.world()
on_map = {c[0]: (i % 10, i // 10) for i, c in enumerate(cells) if c[0] >= 0}
world_cells = [i for i, c in enumerate(cells) if c[0] >= 0]

def zone_fields(s, o):
    hs_s, hs_o = fp(s, o + 0x7AA); nh = e.r16(s, o + 0x7AE)
    ac_s, ac_o = fp(s, o + 0x7B8); na = e.r16(s, o + 0x7BC)
    mo_s, mo_o = fp(s, o + 0x7C6); nm = e.r16(s, o + 0x7CA)
    return ([fp(hs_s, hs_o + 4 * k) for k in range(nh)], [fp(ac_s, ac_o + 4 * k) for k in range(na)],
            [fp(mo_s, mo_o + 4 * k) for k in range(nm)])
def save_zone(s, o):
    hs, ac, mo = zone_fields(s, o)
    return (e.rd(s, o, 0x800), [e.rd(a, b, 0x10) for a, b in hs], [e.r16(a, b + 0x20) for a, b in ac],
            [e.rd(a, b, 0x10) for a, b in mo])
def restore_zone(s, o, snap):
    e.wr(s, o, snap[0]); hs, ac, mo = zone_fields(s, o)
    for (a, b), v in zip(hs, snap[1]): e.wr(a, b, v)
    for (a, b), v in zip(ac, snap[2]): e.w16(a, b + 0x20, v)
    for (a, b), v in zip(mo, snap[3]): e.wr(a, b, v)
doc_snap = e.rd(ds, 0, 0x1100)

rnd = random.Random(seed)
stats = {'cases': 0, 'fired': 0, 'differ': 0}
shown = 0
def signed(v): return v - 0x10000 if v & 0x8000 else v
dirs = [(0, -1), (0, 1), (-1, 0), (1, 0)]
for z, (s, o) in enumerate(zones):
    acts = eng.daw and None
    na = e.r16(s, o + 0x7BC)
    if na == 0: continue
    w, h = e.r16(s, o + 0xA), e.r16(s, o + 0xC)
    _, ac, _ = zone_fields(s, o)
    snap = save_zone(s, o)
    for ai, (as_, ao) in enumerate(ac):
        cs_, co_ = fp(as_, ao + 8); nc = e.r16(as_, ao + 0xC)
        conds = []
        for k in range(nc):
            p, q = fp(cs_, co_ + 4 * k)
            conds.append([e.r16(p, q + 4)] + [signed(e.r16(p, q + 6 + 2 * j)) for j in range(5)])
        for rep in range(reps):
            ev, x, y, dx, dy, used = 1, rnd.randrange(w), rnd.randrange(h), 0, 0, -1
            counter, dice = rnd.choice([0, 1, 2, 3]), rnd.choice([-1, 1, 2, 3, 4])
            for c in conds:
                op, a = c[0], c[1:]
                if op == 1: ev, x, y = 1, a[0], a[1]
                elif op == 2:
                    dx, dy = rnd.choice(dirs); ev, x, y = 2, a[0] - dx, a[1] - dy
                elif op == 3: ev, x, y, used = 3, a[0], a[1], a[4]
                elif op in (4, 5): ev, x, y = 4, rnd.choice([0, -1]), rnd.choice([0, -1])
                elif op == 16: ev = 5
                elif op == 6 and rnd.random() < 0.8: counter = a[0]
                elif op in (12, 13, 14) and rnd.random() < 0.8: dice = a[0] + rnd.choice([-1, 0, 1])
            if z in on_map and rnd.random() < 0.8: mx, my = on_map[z]
            else: ci = rnd.choice(world_cells); mx, my = ci % 10, ci // 10
            cell = cells[my * 10 + mx]
            if used == -1 and rnd.random() < 0.7: used = cell[3]
            cflags = rnd.randrange(8); zvis = rnd.randrange(2)
            inv = rnd.sample([cell[3], cell[4], 0x2B8, 0x1BB, 0x43D], rnd.randrange(3))
            inv = [t for t in inv if t >= 0]
            rs = rnd.getrandbits(32)
            arrival = 1 if ev == 5 and rnd.random() < 0.3 else 0
            # ---- original
            restore_zone(s, o, snap); e.wr(ds, 0, doc_snap); calls.clear()
            e.w32(ds, 0x1A2, (s << 16) | o)
            e.w16(ds, 0xC28, mx); e.w16(ds, 0xC2A, my)
            e.w16(ds, 0x10A2, x * 32 if ev != 2 else x * 32); e.w16(ds, 0x10A4, y * 32)
            e.w16(s, o + 0x7FA, counter); e.w16(s, o + 0x7FC, dice); e.w16(s, o + 8, zvis)
            cb = 0x394 + (my * 10 + mx) * 22
            e.w16(ds, cb + 0xC, cflags & 1); e.w16(ds, cb + 0xE, (cflags >> 1) & 1); e.w16(ds, cb + 0x10, (cflags >> 2) & 1)
            e.w32(ds, 0x10C0, tile_ptr(used) if used >= 0 else 0)
            e.w16(ds, 0x4A, 3); e.w16(ds, 0x4E, 0); e.w16(ds, 0xC38, 0)
            e.w32(0x1028, 0xCC8, rs)
            e.w16(view, 0x44, arrival); e.w16(view, 0x90, 0xFFFF)
            set_inventory(inv)
            hx, hy = (x, y)
            try:
                of = e.call(0x1010, 0x2910, [o, s, 0, view, 0, ds, 0, 0, 0, dy & 0xFFFF, dx & 0xFFFF, y & 0xFFFF, x & 0xFFFF, ev]) & 0xFFFF
            except Exception as ex:
                print(f"zone {z} action {ai}: original failed: {ex}"); stats['differ'] += 1; continue
            ostate = {
                'flags': of,
                'grid': list(struct.unpack('<972H', e.rd(s, o + 0xE, 972 * 2))),
                'hotspots': [(e.r16(a, b + 8), signed(e.r16(a, b + 0xE))) for a, b in zone_fields(s, o)[0]],
                'actions': [e.r16(a, b + 0x20) for a, b in zone_fields(s, o)[1]],
                'monsters': [e.r16(a, b + 0xC) for a, b in zone_fields(s, o)[2]],
                'counter': signed(e.r16(s, o + 0x7FA)), 'dice': signed(e.r16(s, o + 0x7FC)),
                'hero': (signed(e.r16(ds, 0x10A2)) // 32, signed(e.r16(ds, 0x10A4)) // 32),
                'hidden': e.r16(ds, 0xC38), 'over': signed(e.r16(ds, 0x4E)),
                'cell': (e.r16(ds, cb + 0xE), e.r16(ds, cb + 0x10)),
                'rand': e.r32(0x1028, 0xCC8),
                'zone_to': signed(e.r16(view, 0x90)) if of & 0x800 else -1,
                'shown': (signed(e.r16(view, 0x8A)), signed(e.r16(view, 0x86)), signed(e.r16(view, 0x88))) if e.r16(ds, 0x4A) == 9 else None,
                'calls': sorted(calls),
            }
            # ---- port
            lib.sc_reset()
            lib.sc_setup(z, mx, my, x, y, counter, dice, cflags, zvis, used, ctypes.c_uint32(rs))
            arr = (ctypes.c_int * 8)(*inv); lib.sc_inventory(arr, len(inv))
            lib.sc_arrival(arrival)
            pf = lib.sc_run(ev, x, y, dx, dy) & 0xFFFF
            gbuf = (ctypes.c_uint16 * 972)(); lib.sc_grid(z, gbuf)
            hbuf = (ctypes.c_int16 * 256)(); nh = lib.sc_hotspots(z, hbuf)
            abuf = (ctypes.c_uint8 * 256)(); nact = lib.sc_actions(z, abuf)
            mbuf = (ctypes.c_int16 * 64)(); nmo = lib.sc_monsters(z, mbuf)
            st = (ctypes.c_int32 * 16)(); lib.sc_state(mx, my, st)
            ibuf = (ctypes.c_int * 64)(); ni = lib.sc_inv_get(ibuf)
            cbuf = (ctypes.c_int * 128)(); ncl = lib.sc_calls(cbuf)
            pcalls = [(('add', 'remove')[cbuf[2 * i]], cbuf[2 * i + 1]) for i in range(ncl)]
            pstate = {
                'flags': pf, 'grid': list(gbuf),
                'hotspots': [(hbuf[2 * i], hbuf[2 * i + 1]) for i in range(nh)],
                'actions': list(abuf[:nact]), 'monsters': list(mbuf[:nmo]),
                'counter': st[0], 'dice': st[1], 'hero': (st[2], st[3]), 'hidden': st[4], 'over': st[5],
                'cell': (st[6], st[7]), 'rand': (st[9] << 16) | (st[8] & 0xFFFF),
                'zone_to': st[10], 'shown': (st[11], st[12], st[13]) if st[11] >= 0 else None,
                'calls': sorted(pcalls),
            }
            stats['cases'] += 1
            if of: stats['fired'] += 1
            diff = [k for k in ostate if ostate[k] != pstate[k]]
            if diff:
                stats['differ'] += 1
                if shown < 12:
                    shown += 1
                    print(f"zone {z} action {ai} event {ev} at {x},{y} d {dx},{dy} used {used} counter {counter} dice {dice} cell {mx},{my} flags {cflags} arrival {arrival}")
                    for k in diff:
                        ov, pv = ostate[k], pstate[k]
                        if k == 'grid':
                            ds_ = [(i, ov[i], pv[i]) for i in range(972) if ov[i] != pv[i]][:6]
                            print(f"   grid differs at (index, original, port) {ds_}")
                        else:
                            print(f"   {k}: original {ov}  port {pv}")
    restore_zone(s, o, snap)
print(f"seed {seed}: {stats['cases']} cases, {stats['fired']} ran instructions, {stats['differ']} differ")
