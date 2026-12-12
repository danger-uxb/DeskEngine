# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Compares the monsters, health and the hero's attack in src/play_combat.cpp with
# the original's routines, run unmodified in the emulator:
#   1018:0eb8 monster set-up, 1018:1018 the monsters' tick, 1018:a172 health,
#   1018:a628 what a swing reaches (with 1010:1b16 hitting a monster and the
#   use-item scripts it runs).
#
# For every zone with monsters, a number of cases: both sides get the same tiles,
# monsters (some switched off or already dead), hero cell, health, difficulty and
# random state; the set-up runs, then a run of ticks with the hero moving about
# (and now and then swinging a weapon). After every call the zone's tiles, every
# field of every monster, health, the lost flag, the random state and the sounds
# asked for must match. Drawing and dialogs are stubbed out.
#
# usage: compare_monsters.py [seed] [cases_per_zone] [ticks_per_case]
import sys, os, ctypes, random, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import capstone
from unicorn.x86_const import UC_X86_REG_AX, UC_X86_REG_SS, UC_X86_REG_SP
from paths import MEMDUMP, IMPORTS, DAW, LIBMO
from orig_engine import OriginalEngine

seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
reps = int(sys.argv[2]) if len(sys.argv) > 2 else 4
nticks = int(sys.argv[3]) if len(sys.argv) > 3 else 40
only = int(sys.argv[4]) if len(sys.argv) > 4 else -1          # one zone only (debugging)
lib = ctypes.CDLL(LIBMO); assert lib.mo_load(DAW.encode())
assert lib.mo_world(seed, 2)
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
assert eng.generate(seed, 2)
def fp(s, o): v = e.r32(s, o); return v >> 16, v & 0xFFFF
def signed(v): return v - 0x10000 if v & 0x8000 else v

segbin = {0x1000: 'Code1', 0x1008: 'Code2', 0x1010: 'Code3', 0x1018: 'Code4', 0x1020: 'Code5'}
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
def retf_bytes(sel, off):
    b = open(os.path.join(MEMDUMP, segbin[sel] + '.bin'), 'rb').read()
    for ins in md.disasm(b[off:off + 0x2000], off):
        if ins.mnemonic == 'retf': return int(ins.op_str, 0) if ins.op_str else 0
    raise RuntimeError(f"no retf in {sel:04x}:{off:04x}")
def stub(sel, off, value=0, record=None):
    n = retf_bytes(sel, off)
    def h(emu):
        r = record(emu) if record else None
        emu.return_far(value if r is None else r, n)
    e.hook_function(sel, off, h)
sounds = []
def arg_word(emu, i):
    return emu.r16(emu.reg(UC_X86_REG_SS), emu.reg(UC_X86_REG_SP) + 4 + 2 * i)
# 1010:e43c(view far, sound): the sound is the first word ([BP+6] order: view off, view sel, sound)
stub(0x1010, 0xE43C, 0, lambda emu: sounds.append(signed(arg_word(emu, 2))) and None)
for sel, off in [(0x1018, 0x0670), (0x1010, 0x4480), (0x1010, 0xE934), (0x1010, 0xEADE), (0x1010, 0xEB1C),
                 (0x1010, 0x12EC), (0x1018, 0x7310), (0x1018, 0xA242), (0x1018, 0x085E),
                 (0x1008, 0x06A6), (0x1018, 0xAFBA), (0x1018, 0xB1EA)]:
    stub(sel, off)
fake_dc = e.alloc(0x40)                                   # CDC::FromHandle: a CDC object to read the handle from
stub(0x1008, 0x02C8, fake_dc << 16)
stub(0x1000, 0x4606, 1)                                   # CDialog::DoModal
wallclock = [0]                                           # the clock scripts' waits read: moves on 50 s a call
def tick_clock(emu):
    wallclock[0] += 50000
    return wallclock[0]
stub(0x1008, 0x5D86, 0, tick_clock)
parity = [0]
e.import_stub(eng._off("GETTICKCOUNT"), "GETTICKCOUNT", 0, lambda emu: parity[0])
e.import_stub(eng._off("GETDC"), "GETDC", 2, lambda emu: 1)
e.import_stub(eng._off("RELEASEDC"), "RELEASEDC", 4, lambda emu: 1)

view = e.alloc(0x200)
e.w32(view, 0x24, ds << 16)
cs_, co_ = fp(ds, 0x8A); nchar = e.r16(ds, 0x8E)
char_ptr = [e.r32(cs_, co_ + 4 * i) for i in range(nchar)]
def cptr(i): return fp(cs_, co_ + 4 * i)
weapons = [i for i in range(nchar) if char_ptr[i] and e.r16(cptr(i)[0], cptr(i)[1] + 0x34) == 4]

zs, zo = fp(ds, 0x6E); nz = e.r16(ds, 0x72)
zones = [fp(zs, zo + 4 * i) for i in range(nz)]
cells = eng.world()
on_map = {c[0]: (i % 10, i // 10) for i, c in enumerate(cells) if c[0] >= 0}
tiles_s, tiles_o = fp(ds, 0x60)
ntiles = e.r16(ds, 0x64)
def tflags(t):
    s, o = fp(tiles_s, tiles_o + 4 * t); return e.r32(s, o + 0x404)

def zone_parts(s, o):
    hs_s, hs_o = fp(s, o + 0x7AA); nh = e.r16(s, o + 0x7AE)
    ac_s, ac_o = fp(s, o + 0x7B8); na = e.r16(s, o + 0x7BC)
    return [fp(hs_s, hs_o + 4 * k) for k in range(nh)], [fp(ac_s, ac_o + 4 * k) for k in range(na)]
def save_parts(s, o):          # hotspots and the actions' switched-off flags live outside the zone object
    hs, ac = zone_parts(s, o)
    return [e.rd(a, b, 0x10) for a, b in hs], [e.r16(a, b + 0x20) for a, b in ac]
def restore_parts(s, o, snap):
    hs, ac = zone_parts(s, o)
    for (a, b), v in zip(hs, snap[0]): e.wr(a, b, v)
    for (a, b), v in zip(ac, snap[1]): e.w16(a, b + 0x20, v)

def monsters(s, o):
    ms, mo = fp(s, o + 0x7C6); n = e.r16(s, o + 0x7CA)
    return [fp(ms, mo + 4 * k) for k in range(n)]
def read_mon(a, b): return [signed(e.r16(a, b + 4 + 2 * k)) for k in range(16)]
def write_mon(a, b, f):
    for k in range(16): e.w16(a, b + 4 + 2 * k, f[k] & 0xFFFF)
doc_snap = e.rd(ds, 0, 0x1100)

rnd = random.Random(seed)
stats = {'cases': 0, 'calls': 0, 'differ': 0, 'moves': 0, 'hits': 0, 'kills': 0, 'lost': 0}
shown = 0
MonArr = ctypes.c_int16 * 16

def compare(what, z, info):
    global shown
    stats['calls'] += 1
    s, o = zones[z]
    og = list(struct.unpack('<972H', e.rd(s, o + 0xE, 972 * 2)))
    om = [read_mon(a, b) for a, b in monsters(s, o)]
    ost = (signed(e.r16(ds, 0x1098)), signed(e.r16(ds, 0x1096)), signed(e.r16(ds, 0x4E)), e.r32(0x1028, 0xCC8), signed(e.r16(view, 0x5C)))
    gb = (ctypes.c_uint16 * 972)(); lib.mo_get_grid(gb); pg = list(gb)
    pm = []
    for i in range(lib.mo_monsters()):
        f = MonArr(); lib.mo_get_monster(i, f); pm.append(list(f))
    for f in om: f[11] = 0
    st = (ctypes.c_int32 * 8)(); lib.mo_state(st)
    pst = (st[0], st[1], st[2], ((st[4] & 0xFFFF) << 16) | (st[3] & 0xFFFF), st[5])
    sb = (ctypes.c_int * 512)(); ns = lib.mo_sounds(sb); ps = list(sb[:ns])
    os_ = list(sounds); sounds.clear()
    bad = []
    if og != pg: bad.append(('grid', [(i // 3 % 18, i // 54, i % 3, og[i], pg[i]) for i in range(972) if og[i] != pg[i]][:6]))
    if om != pm:
        for i, (a, b) in enumerate(zip(om, pm)):
            if a != b: bad.append((f'monster {i}', a, b))
    if ost != pst: bad.append(('state (level, damage, over, rand, clock)', ost, pst))
    if os_ != ps: bad.append(('sounds', os_, ps))
    if bad:
        stats['differ'] += 1
        if shown < 15:
            shown += 1
            print(f"zone {z} {what} {info}")
            for b in bad: print("   ", *b)
        return False
    return True

for z, (s, o) in enumerate(zones):
    mons = monsters(s, o)
    if not mons or (only >= 0 and z != only): continue
    rnd = random.Random(seed * 1000 + z)                      # each zone's cases repeat on their own
    w, h = e.r16(s, o + 0xA), e.r16(s, o + 0xC)
    grid0 = e.rd(s, o + 0xE, 972 * 2)
    mon0 = [read_mon(a, b) for a, b in mons]
    zsnap = e.rd(s, o, 0x800)
    psnap = save_parts(s, o)
    for rep in range(reps):
        stats['cases'] += 1
        mx, my = on_map.get(z, (rnd.randrange(10), rnd.randrange(10)))
        level = rnd.choice([1, 1, 2, 3]); dmg = rnd.randrange(1, 101)
        diff = rnd.choice([50, 50, 10, 25, 75, 100])
        rs = rnd.getrandbits(32); clock = rnd.randrange(30)
        free = [(x, y) for y in range(h) for x in range(w) if struct.unpack_from('<H', grid0, ((y * 18 + x) * 3 + 1) * 2)[0] == 0xFFFF]
        hx, hy = rnd.choice(free) if free else (0, 0)
        mset = []
        for f in mon0:
            f = list(f)
            r = rnd.random()
            if r < 0.1: f[4] = 0
            elif r < 0.15: f[0] = -1
            mset.append(f)
        # ---- both sides
        e.wr(s, o, zsnap); restore_parts(s, o, psnap); e.wr(ds, 0, doc_snap); sounds.clear()
        e.wr(s, o + 0xE, grid0)
        for (a, b), f in zip(mons, mset): write_mon(a, b, f)
        e.w32(ds, 0x1A2, (s << 16) | o)
        e.w16(ds, 0xC28, mx); e.w16(ds, 0xC2A, my)
        e.w16(ds, 0x10A2, hx * 32); e.w16(ds, 0x10A4, hy * 32)
        e.w16(ds, 0x1098, level); e.w16(ds, 0x1096, dmg); e.w16(ds, 0x109A, diff)
        e.w16(ds, 0x50, 0); e.w16(ds, 0x4E, 0); e.w16(ds, 0x4A, 8)
        e.w32(ds, 0x7C, 0); e.w16(ds, 0x80, 0)
        e.w32(0x1028, 0xCC8, rs); e.w16(view, 0x5C, clock); e.w16(view, 0x2C, 0)
        lib.mo_reset()
        lib.mo_setup(z, mx, my, hx, hy, level, dmg, diff, 0, ctypes.c_uint32(rs), clock, 0, -1, 0, 1)
        lib.mo_set_grid((ctypes.c_uint16 * 972)(*struct.unpack('<972H', grid0)))
        for i, f in enumerate(mset): lib.mo_set_monster(i, MonArr(*f))
        # set-up
        e.call(0x1018, 0x0EB8, [0, view]); lib.mo_monster_setup()
        if not compare('set-up', z, f"rep {rep}"): continue
        ok = True
        wpn = rnd.choice(weapons) if weapons and rnd.random() < 0.7 else -1
        for t in range(nticks):
            # the hero moves to a free neighbouring cell now and then (as the original's grid has it)
            if rnd.random() < 0.4:
                dx, dy = rnd.choice([(0, -1), (0, 1), (-1, 0), (1, 0)])
                nx, ny = hx + dx, hy + dy
                if 0 <= nx < w and 0 <= ny < h and e.r16(s, o + 0xE + ((ny * 18 + nx) * 3 + 1) * 2) == 0xFFFF:
                    hx, hy = nx, ny
            e.w16(ds, 0x10A2, hx * 32); e.w16(ds, 0x10A4, hy * 32); lib.mo_hero(hx, hy)
            parity[0] = rnd.randrange(2); lib.mo_parity(parity[0])
            if e.r16(ds, 0x4E) == 0xFFFF:                      # lost: start healthy again
                e.w16(ds, 0x4E, 0); e.w16(ds, 0x1098, 1); e.w16(ds, 0x1096, 1)
                stats['lost'] += 1
                st = (ctypes.c_int32 * 8)(); lib.mo_state(st)
                lib.mo_setup(z, mx, my, hx, hy, 1, 1, diff, 0, ctypes.c_uint32(e.r32(0x1028, 0xCC8)),
                             signed(e.r16(view, 0x5C)), parity[0], -1, 0, 1)
            if wpn >= 0 and rnd.random() < 0.25:
                # a swing: frames 1-3 of 1018:a628 towards a straight direction
                dx, dy = rnd.choice([(0, -1), (0, 1), (-1, 0), (1, 0)])
                lib.mo_setup(z, mx, my, hx, hy, e.r16(ds, 0x1098), e.r16(ds, 0x1096), diff, 0,
                             ctypes.c_uint32(e.r32(0x1028, 0xCC8)), signed(e.r16(view, 0x5C)), parity[0], wpn, dx, dy)
                lib.mo_set_attack_dir(dx, dy)
                e.w32(ds, 0xC2E, char_ptr[wpn]); e.w16(view, 0x80, dx & 0xFFFF); e.w16(view, 0x82, dy & 0xFFFF)
                e.w32(ds, 0x10C0, 0); e.w16(ds, 0x4E, 0)              # as mo_setup clears the port's
                kills0 = sum(1 for a, b in mons if signed(e.r16(a, b + 4)) < 0)
                for fr in (1, 2, 3):
                    try:
                        e.call(0x1018, 0xA628, [0, view, fr, dy & 0xFFFF, dx & 0xFFFF, hy, hx])
                    except Exception as ex:
                        import traceback; traceback.print_exc()
                        print(f"zone {z}: original a628 failed: {ex}"); ok = False; break
                    lib.mo_attack_step(fr)
                    if not compare(f'swing frame {fr}', z, f"rep {rep} tick {t} weapon {wpn} hero {hx},{hy} dir {dx},{dy}"):
                        ok = False; break
                stats['kills'] += sum(1 for a, b in mons if signed(e.r16(a, b + 4)) < 0) - kills0
                if not ok: break
            lv0 = (e.r16(ds, 0x1098), e.r16(ds, 0x1096))
            try:
                e.call(0x1018, 0x1018, [0, view])
            except Exception as ex:
                print(f"zone {z}: original tick failed: {ex}"); ok = False; break
            lib.mo_monster_tick()
            if (e.r16(ds, 0x1098), e.r16(ds, 0x1096)) != lv0: stats['hits'] += 1
            if not compare('tick', z, f"rep {rep} tick {t} hero {hx},{hy} parity {parity[0]}"): ok = False; break
        moved = sum(1 for (a, b), f in zip(mons, mset) if (signed(e.r16(a, b + 6)), signed(e.r16(a, b + 8))) != (f[1], f[2]))
        stats['moves'] += moved
    e.wr(s, o, zsnap); restore_parts(s, o, psnap); e.wr(s, o + 0xE, grid0)
    for (a, b), f in zip(mons, mon0): write_mon(a, b, f)

# health on its own: every level and damage, a spread of deltas and difficulties
hcount = hbad = 0
for level in (1, 2, 3):
    for dmg in range(1, 101, 3):
        for diff in (1, 10, 25, 33, 50, 75, 100):
            for delta in (-200, -100, -60, -35, -20, -10, -3, -1, 0, 1, 5, 25, 50, 75, 150):
                for won in (0, 1):
                    e.wr(ds, 0, doc_snap)
                    e.w16(ds, 0x1098, level); e.w16(ds, 0x1096, dmg); e.w16(ds, 0x109A, diff)
                    e.w16(ds, 0x50, won); e.w16(ds, 0x4E, 0)
                    e.call(0x1018, 0xA172, [0, view, delta & 0xFFFF])
                    lib.mo_reset()
                    lib.mo_setup(0, 0, 0, 0, 0, level, dmg, diff, won, 1, 0, 0, -1, 0, 1)
                    lib.mo_health(delta)
                    st = (ctypes.c_int32 * 8)(); lib.mo_state(st)
                    o_ = (signed(e.r16(ds, 0x1098)), signed(e.r16(ds, 0x1096)), signed(e.r16(ds, 0x4E)))
                    p_ = (st[0], st[1], st[2])
                    hcount += 1
                    if o_ != p_:
                        hbad += 1
                        if hbad <= 5: print(f"health {level},{dmg} diff {diff} delta {delta} won {won}: original {o_} port {p_}")
print(f"health: {hcount} cases, {hbad} differ")
print(f"seed {seed}: {stats['cases']} cases, {stats['calls']} calls compared, {stats['differ']} differ; "
      f"monsters moved {stats['moves']}, hero hurt on {stats['hits']} ticks, lost {stats['lost']}, monsters killed {stats['kills']}")
