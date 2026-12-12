# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Milestone 6 against the original, run unmodified in the emulator:
#   history  1010:8524 reading the INI's goal and zone lists (1018:e79e / eb1e) and
#            writing them back (1020:0380 / 1020:0000); the world, par (doc +0x48)
#            and every INI line written must match the port's.
#   score    1018:e514 for random par, playing time and sound-0 difficulty logs.
#   hints    1018:4f2e (left click) on the map (state 7, sub-state 4): the string
#            ids it loads and appends for every visited cell must match mapHint().
#   end      1018:2042 with the over flag set to 1 or -1: won flag, games won, the
#            INI Count written, score, state, saved zone, zone shown, sounds.
#   mouse    1018:699c (WM_MOUSEMOVE) for random hero places and mouse points: the
#            walking direction (view +0x9a / +0x9c) and the button flag (+0x3a).
# usage: compare_m6.py [part ...] [-n N]   parts: history score hints end (default all)
import sys, os, ctypes, random, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from paths import MEMDUMP, IMPORTS, DAW
from orig_engine import OriginalEngine
import capstone

EXE = os.path.join(os.path.dirname(DAW), "DESKADV.EXE")
LIBM6 = os.environ.get("LIBM6", "/home/claude/libm6.so")
args = [a for a in sys.argv[1:]]
N = 30
if "-n" in args:
    i = args.index("-n"); N = int(args[i + 1]); del args[i:i + 2]
parts = args or ["history", "score", "hints", "end", "mouse"]

lib = ctypes.CDLL(LIBM6); assert lib.m6_load(DAW.encode(), EXE.encode())
lib.m6_score.argtypes = [ctypes.c_int, ctypes.c_int64, ctypes.c_int64, ctypes.POINTER(ctypes.c_int16), ctypes.c_int]
lib.m6_end.argtypes = [ctypes.c_int] * 7 + [ctypes.c_int64, ctypes.c_int64, ctypes.POINTER(ctypes.c_int16), ctypes.c_int,
                                            ctypes.c_int, ctypes.POINTER(ctypes.c_int32)]
eng = OriginalEngine(MEMDUMP, IMPORTS, DAW); eng.load()
e = eng.emu; ds = eng.doc_sel
def fp(s, o): v = e.r32(s, o); return v >> 16, v & 0xffff
def signed(v): return v - 0x10000 if v & 0x8000 else v
def cstr(sel, off):
    s = b""
    while True:
        c = e.rd(sel, off + len(s), 1)
        if c == b"\0" or len(s) > 400: return s.decode("latin1")
        s += c

segbin = {0x1000: 'Code1', 0x1008: 'Code2', 0x1010: 'Code3', 0x1018: 'Code4', 0x1020: 'Code5'}
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)
def retf_bytes(sel, off):
    b = open(os.path.join(MEMDUMP, segbin[sel] + '.bin'), 'rb').read()
    for ins in md.disasm(b[off:off + 0x2000], off):
        if ins.mnemonic == 'retf': return int(ins.op_str, 0) if ins.op_str else 0
    raise RuntimeError(f"no retf in {sel:04x}:{off:04x}")
# Unicorn keeps translated code, so a hook added after the code has run may never
# fire: every hook is installed here, before anything runs, and only acts while
# its part is running (otherwise the original code runs on).
MODE = [None]
HOOKS = {}
def stub(sel, off, value=0, record=None, mode=None):
    HOOKS[(sel, off, mode)] = (value, record)
def _install(sel, off):
    n = retf_bytes(sel, off)
    def h(emu):
        spec = HOOKS.get((sel, off, MODE[0]))
        if spec is None: return
        value, record = spec
        r = record(emu) if record else None
        emu.return_far(value if r is None else r, n)
    e.hook_function(sel, off, h)

# ---- the INI, as the original reads and writes it through CWinApp (1000:bf90 / bfec)
app = e.alloc(0x100)
e.wr(app, 0x40, b"DESKADV.INI\0"); e.w32(app, 0x34, (app << 16) | 0x40)
e.w32(0x1028, 0x0A02, app << 16)
for k in [(0x1018, 0xEB1E), (0x1018, 0xE79E), (0x1000, 0xBFEC)]:
    e.hooks.pop(k, None)
INI = {}; WRITES = []
def gpps(emu):
    size = emu.arg16(2); ret = (emu.arg16(4), emu.arg16(3)); dflt = (emu.arg16(6), emu.arg16(5))
    key = cstr(emu.arg16(8), emu.arg16(7)); sec = cstr(emu.arg16(10), emu.arg16(9))
    v = INI.get((sec.lower(), key.lower()))
    if v is None: v = cstr(*dflt) if dflt != (0, 0) else ""
    b = v.encode("latin1")[: max(0, size - 1)]
    emu.wr(ret[0], ret[1], b + b"\0"); return len(b)
def wpps(emu):
    val = cstr(emu.arg16(3), emu.arg16(2)); key = cstr(emu.arg16(5), emu.arg16(4)); sec = cstr(emu.arg16(7), emu.arg16(6))
    WRITES.append((sec, key, val)); return 1
e.import_stub(eng._off("GETPRIVATEPROFILESTRING"), "GETPRIVATEPROFILESTRING", 22, gpps)
e.import_stub(eng._off("WRITEPRIVATEPROFILESTRING"), "WRITEPRIVATEPROFILESTRING", 16, wpps)

now = [0]
def _time(emu):
    if MODE[0] in ("score", "end"): emu.return_far(now[0], 0)       # time(): cdecl
e.hook_function(0x1008, 0x59B6, _time)
for k in [(0x1000, 0x4A66), (0x1000, 0x6D94), (0x1000, 0x6D2C), (0x1018, 0x9E6A), (0x1018, 0x0670), (0x1018, 0x9C32),
          (0x1020, 0x124A), (0x1010, 0xBC8C), (0x1010, 0xE43C), (0x1018, 0x0000), (0x1000, 0xBF50), (0x1008, 0x06A6),
          (0x1018, 0x6E34), (0x1008, 0x02C8), (0x1010, 0x10FA), (0x1000, 0x2776)]:
    _install(*k)

# hotspots as loaded, so each world starts from fresh zones (bug 10)
zs, zo = fp(ds, 0x6e); nz = e.r16(ds, 0x72); hot = []
zones = [fp(zs, zo + 4 * i) for i in range(nz)]
for s, o in zones:
    hs, ho = fp(s, o + 0x7aa)
    for k in range(e.r16(s, o + 0x7ae)):
        a, b = fp(hs, ho + 4 * k); hot.append((a, b, e.r16(a, b + 8), e.r16(a, b + 0xe)))
snap = {}
e.hook_function(0x1020, 0x06ca, lambda emu: snap.__setitem__('rs', emu.r32(0x1028, 0xCC8)))
ztype = [e.r16(s, o + 4) for s, o in zones]
npuz = lib.m6_puzzles()
stats = {}

def bump(k, n=1): stats[k] = stats.get(k, 0) + n

# ------------------------------------------------------------------ history
def part_history():
    rnd = random.Random(6)
    t0 = __import__('time').time()
    for case in range(N * 3):
        seed, size = rnd.randrange(0, 4000), 1 + case % 3
        INI.clear(); WRITES.clear(); lib.m6_ini_clear()
        # a history as an earlier game would have left it: up to 25 zones, up to 10 goals
        if case % 5:
            zl = [rnd.randrange(nz) for _ in range(rnd.randrange(0, 26))]
            gl = [rnd.randrange(npuz) for _ in range(rnd.randrange(0, 11))]
            for name, lst in (("Hawaii", zl), ("Wyoming", gl)):
                arr = (ctypes.c_int16 * max(1, len(lst)))(*lst); buf = ctypes.create_string_buffer(4096)
                lib.m6_encode(name.encode(), arr, len(lst), rnd.randrange(1, 30000), rnd.randrange(0, 32768), buf, 4096)
                for line in buf.value.decode().splitlines():
                    k, v = line.split("=", 1)
                    INI[("gamedata", k.lower())] = v; lib.m6_ini_set(b"GameData", k.encode(), v.encode())
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        e.w16(ds, 0xc40, 0); snap.clear()
        r = eng.generate(seed, size)
        cells = (ctypes.c_int16 * 600)(); par = ctypes.c_int(); rs = ctypes.c_uint32(); wb = ctypes.create_string_buffer(8192)
        ok = lib.m6_gen(seed, size, 0, cells, ctypes.byref(par), ctypes.byref(rs), wb, 8192)
        bump('worlds')
        if ok != (1 if r else 0):
            bump('differ'); print(f"seed {seed} size {size}: original {'ok' if r else 'failed'}, port {'ok' if ok else 'failed'}"); continue
        if not ok: bump('failed both'); continue
        W = eng.world(); bad = []
        for i in range(100):
            o = W[i]; m = cells[i * 6:i * 6 + 6]
            ov = (o[0], o[1], o[2], o[3], o[4], o[5]) if o[0] >= 0 else (o[0],)
            mv = tuple(m) if m[0] >= 0 else (m[0],)
            if ov != mv: bad.append(i)
        opar = e.s16(ds, 0x48)
        ow = [f"{k}={v}" for sec, k, v in WRITES]
        pw = wb.value.decode().splitlines()
        if bad or rs.value != snap.get('rs') or opar != par.value or ow != pw:
            bump('differ')
            print(f"seed {seed} size {size}: cells {len(bad)}, rng {'same' if rs.value == snap.get('rs') else 'differs'}, par {opar}/{par.value}")
            if ow != pw: print("   original writes", ow, "\n   port writes    ", pw)
        else:
            bump('same'); bump('history lines', len(ow))
    print(f"history: {stats.get('worlds', 0)} worlds, {stats.get('same', 0)} same, {stats.get('failed both', 0)} failed in both, "
          f"{stats.get('differ', 0)} differ; INI lines compared {stats.get('history lines', 0)} ({__import__('time').time() - t0:.0f}s)")

# ------------------------------------------------------------------ score
def part_score():
    rnd = random.Random(7); MODE[0] = "score"
    arr_sel = e.alloc(0x2000)
    n = d = 0
    for case in range(N * 300):
        par = rnd.choice([rnd.randrange(1, 40), rnd.randrange(-5, 200)]) or 1
        start = rnd.randrange(0, 2 ** 31 - 10 ** 7)
        secs = rnd.choice([rnd.randrange(0, 5000), rnd.randrange(0, 200000), 10 * par * par + rnd.randrange(-50, 50)])
        if rnd.random() < 0.05: secs = -rnd.randrange(0, 1000)
        now[0] = start + secs
        k = rnd.choice([0, 0, 1, 3, 10, rnd.randrange(0, 60), rnd.randrange(300, 700)])
        log = [rnd.choice([rnd.randrange(0, 101), 50]) for _ in range(k)]
        e.w16(ds, 0x48, par); e.w32(ds, 0x58, start)
        for i, v in enumerate(log): e.w16(arr_sel, 2 * i, v)
        e.w32(ds, 0x16e, arr_sel << 16); e.w16(ds, 0x172, k)
        e.w16(ds, 0x54, 0)
        e.call(0x1018, 0xE514, [0, ds])
        o = e.s16(ds, 0x54)
        a = (ctypes.c_int16 * max(1, k))(*log)
        p = lib.m6_score(par, start, start + secs, a, k)
        n += 1
        if o != p:
            d += 1
            if d <= 5: print(f"   par {par} secs {secs} log {len(log)}: original {o}, port {p}")
    print(f"score: {n} cases, {d} differ")
    MODE[0] = None

# ------------------------------------------------------------------ hints
def part_hints():
    rnd = random.Random(8); MODE[0] = "hints"
    ids = []
    def load(emu):                       # CString::LoadString (1000:4a66): record, empty text
        ids.append(emu.arg16(2)); return 1
    stub(0x1000, 0x4A66, 1, load, mode="hints")
    from unicorn.x86_const import UC_X86_REG_SS
    def addstr(emu):                     # CString += (1000:6d94): a CString on the stack, or the tile's name
        if emu.arg16(3) != emu.reg(UC_X86_REG_SS): ids.append(("+", "@name"))
        return 0
    stub(0x1000, 0x6D94, 0, addstr, mode="hints")
    def addsz(emu):                      # CString += LPCSTR (1000:6d2c): the tile's name and "..."
        s = cstr(emu.arg16(3), emu.arg16(2)); ids.append(("+", s)); return 0
    stub(0x1000, 0x6D2C, 0, addsz, mode="hints")
    spoken = []
    stub(0x1018, 0x9E6A, 0, lambda emu: spoken.append(1) and 0, mode="hints")
    for sel, off in [(0x1018, 0x0670), (0x1018, 0x9C32), (0x1020, 0x124A), (0x1010, 0xBC8C)]: stub(sel, off, mode="hints")
    view = e.alloc(0x200); e.w32(view, 0x24, ds << 16)
    tiles_s, tiles_o = fp(ds, 0x60)
    n = d = 0
    for case in range(N):
        seed, size = rnd.randrange(0, 4000), 1 + case % 3
        INI.clear(); lib.m6_ini_clear()
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        e.w16(ds, 0xc40, 0)
        if not eng.generate(seed, size): continue
        cells = (ctypes.c_int16 * 600)(); par = ctypes.c_int(); rs = ctypes.c_uint32(); wb = ctypes.create_string_buffer(8192)
        if not lib.m6_gen(seed, size, 0, cells, ctypes.byref(par), ctypes.byref(rs), wb, 8192): continue
        for i in range(100):
            cell = 0x394 + i * 22
            if e.s16(ds, cell) < 0: continue
            used, solved = rnd.randrange(2), rnd.randrange(2)
            e.w16(ds, cell + 0xc, 1); e.w16(ds, cell + 0xe, used); e.w16(ds, cell + 0x10, solved)
            e.w16(ds, 0x4a, 7); e.w16(ds, 0x4c, 4); e.w16(view, 0x62, 0); e.w16(view, 0x64, 0); e.w16(view, 0x2c, 0)
            e.w32(view, 0xa0, e.r32(ds, 0x1a2))
            ids.clear(); spoken.clear()
            mx, my = i % 10, i // 10
            e.call(0x1018, 0x4F2E, [0, view, (mx + 1) * 28 + 2, (my + 1) * 28 + 2, 1])
            o = [x if isinstance(x, int) else x for x in ids]
            pid = (ctypes.c_int * 16)(); k = lib.m6_hint(mx, my, used, solved, pid, 16)
            pl = []
            for x in pid[:k]:
                if x < 0:                # the tile's name: the original appends it, then "..."
                    pl += [("+", "@name"), ("+", "...")]
                else: pl.append(x)
            ol = [("+", "@name") if isinstance(x, tuple) and x[1] != "..." else x for x in o]
            n += 1; bump('spoken', 1 if spoken else 0)
            if spoken and not o: bump('spoken empty')
            # the original also speaks an empty text when there's nothing to say
            if ol != pl:
                d += 1
                if d <= 8: print(f"   seed {seed} cell {mx},{my} type {e.s16(ds, cell + 2)} used {used} solved {solved}: original {o}, port {pl}")
    MODE[0] = None
    print(f"hints: {n} clicks, {d} differ; the original showed a balloon {stats.get('spoken', 0)} times, {stats.get('spoken empty', 0)} of them with no text")

# ------------------------------------------------------------------ end
def part_end():
    rnd = random.Random(9); MODE[0] = "end"
    sounds = []; trans = []; texts = []; counts = []
    stub(0x1010, 0xE43C, 0, lambda emu: sounds.append(signed(emu.arg16(2))) and 0, mode="end")
    stub(0x1018, 0x0000, 0, lambda emu: trans.append((emu.arg16(2), emu.arg16(3))) and 0, mode="end")
    stub(0x1000, 0xBF50, 1, lambda emu: counts.append((cstr(emu.arg16(6), emu.arg16(5)), cstr(emu.arg16(4), emu.arg16(3)), signed(emu.arg16(2)))) and 1, mode="end")
    for sel, off in [(0x1018, 0x0670), (0x1018, 0x9C32), (0x1020, 0x124A), (0x1008, 0x06A6), (0x1018, 0x6E34)]: stub(sel, off, mode="end")
    fake_dc = e.alloc(0x40); stub(0x1008, 0x02C8, fake_dc << 16, mode="end")
    e.import_stub(eng._off("GETDC"), "GETDC", 2, lambda emu: 1)
    e.import_stub(eng._off("RELEASEDC"), "RELEASEDC", 4, lambda emu: 1)
    e.import_stub(eng._off("SETTEXTCOLOR"), "SETTEXTCOLOR", 6, lambda emu: 0)
    e.import_stub(eng._off("SETBKMODE"), "SETBKMODE", 4, lambda emu: 1)
    e.import_stub(eng._off("TEXTOUT"), "TEXTOUT", 12, lambda emu: texts.append((signed(emu.arg16(4)), signed(emu.arg16(3)), cstr(emu.arg16(2), emu.arg16(1))[:emu.arg16(0)])) and 1)
    view = e.alloc(0x200); e.w32(view, 0x24, ds << 16)
    arr_sel = e.alloc(0x2000)
    memdc = e.alloc(0x40); e.w16(memdc, 0, 7); e.w32(ds, 0x104a, memdc << 16)   # the back buffer's DC
    n = d = 0
    for case in range(N * 4):
        seed, size = rnd.randrange(0, 4000), 1 + case % 3
        INI.clear(); lib.m6_ini_clear()
        for a, b, en, arg in hot: e.w16(a, b + 8, en); e.w16(a, b + 0xe, arg)
        e.w16(ds, 0xc40, 0)
        if not eng.generate(seed, size): continue
        cells = (ctypes.c_int16 * 600)(); par = ctypes.c_int(); rs = ctypes.c_uint32(); wb = ctypes.create_string_buffer(8192)
        if not lib.m6_gen(seed, size, 0, cells, ctypes.byref(par), ctypes.byref(rs), wb, 8192): continue
        placed = [i for i in range(100) if e.s16(ds, 0x394 + i * 22) >= 0]
        ci = rnd.choice(placed); z = e.s16(ds, 0x394 + ci * 22)
        if rnd.random() < 0.15: z = 0x152                                   # won aboard Ending15H
        hx, hy = rnd.randrange(9), rnd.randrange(9)
        over = rnd.choice([1, -1]); won = rnd.choice([0, 3, 10, 11])
        start = rnd.randrange(0, 2 ** 30); now[0] = start + rnd.randrange(0, 20000)
        k = rnd.choice([0, 2, 7, 40]); log = [rnd.randrange(0, 101) for _ in range(k)]
        for i, v in enumerate(log): e.w16(arr_sel, 2 * i, v)
        e.w32(ds, 0x16e, arr_sel << 16); e.w16(ds, 0x172, k)
        e.w32(ds, 0x1a2, e.r32(zs, zo + 4 * z)); e.w16(ds, 0xc28, ci % 10); e.w16(ds, 0xc2a, ci // 10)
        e.w16(ds, 0x10a2, hx * 32); e.w16(ds, 0x10a4, hy * 32); e.w16(ds, 0x10a0, won)
        e.w32(ds, 0x58, start); e.w16(ds, 0x4e, over & 0xffff); e.w16(ds, 0x50, 0); e.w16(ds, 0x4a, 3); e.w16(ds, 0x4c, 0)
        e.w16(ds, 0xc38, 0); e.w16(ds, 0x54, 0)
        e.w16(view, 0x38, 0x77); e.w16(view, 0x2c, 0); e.w16(view, 0x66, 0); e.w16(view, 0x3a, 0); e.w16(view, 0x92, 9)
        sounds.clear(); trans.clear(); texts.clear(); counts.clear()
        e.call(0x1018, 0x2042, [0, view, 0x77])
        o_zone = (e.r32(ds, 0x1a2) & 0xffff, e.r32(ds, 0x1a2) >> 16)
        zidx = next((i for i, (s, of) in enumerate(zones) if (of, s) == o_zone), -1)
        o = dict(won=e.s16(ds, 0x50), games=e.s16(ds, 0x10a0), score=e.s16(ds, 0x54) if over == 1 else 0, state=e.s16(ds, 0x4a),
                 sub=e.s16(ds, 0x4c), saved=next((i for i, (s, of) in enumerate(zones) if (of, s) == (e.r32(ds, 0x108e) & 0xffff, e.r32(ds, 0x108e) >> 16)), -1),
                 zone=zidx if over == -1 else (trans[0][1] if trans else -1), sounds=sounds[:], hidden=e.s16(ds, 0xc38),
                 hero=(e.s16(ds, 0x108a) // 32, e.s16(ds, 0x108c) // 32))
        out = (ctypes.c_int32 * 16)(); a = (ctypes.c_int16 * max(1, k))(*log)
        lib.m6_end(z, ci % 10, ci // 10, hx, hy, won, over, start, now[0], a, k, 50, out)
        pv = dict(won=out[0], games=out[1], score=out[2] if over == 1 else 0, state=out[6], sub=out[3], saved=out[4],
                  zone=out[5], sounds=list(out[8:8 + min(8, out[7])]), hidden=1, hero=(hx, hy))
        n += 1
        extra = []
        if over == 1:
            if len(trans) != 11 or any(t[0] != i for i, t in enumerate(trans)): extra.append(f"transition steps {trans}")
            if counts != [("OPTIONS", "Count", o['games'])]: extra.append(f"INI writes {counts}")
            if texts != [(216, 232, str(o['score']))]: extra.append(f"text {texts}")
        if o != pv or extra:
            d += 1
            if d <= 6: print(f"   seed {seed} over {over}: original {o} {extra}\n{' ' * 18}port     {pv}")
        bump('end ' + ('won' if over == 1 else 'lost'))
    MODE[0] = None
    print(f"end: {n} cases ({stats.get('end won', 0)} won, {stats.get('end lost', 0)} lost), {d} differ")

# ------------------------------------------------------------------ palette
def part_palette():
    MODE[0] = "palette"
    for sel, off in [(0x1010, 0x10FA), (0x1008, 0x06A6)]: stub(sel, off, mode="palette")
    fake_dc = e.alloc(0x40); stub(0x1008, 0x02C8, fake_dc << 16, mode="palette")
    for name, nb in (("GETDC", 2), ("RELEASEDC", 4), ("ANIMATEPALETTE", 10), ("REALIZEPALETTE", 2)):
        e.import_stub(eng._off(name), name, nb, lambda emu: 1)
    view = e.alloc(0x200); e.w32(view, 0x24, ds << 16)
    table = e.alloc(0x400)
    e.w32(ds, 0x1046, table << 16); e.w16(ds, 0xc3c, 1)
    pal_obj = e.alloc(0x20); e.w32(ds, 0x1a6, pal_obj << 16)                       # the CPalette (AnimatePalette is stubbed)
    n = d = 0
    for calls in list(range(0, 40)) + [97, 360, 1001]:
        for i in range(256): e.w32(table, 4 * i, i | ((255 - i) << 8) | ((i ^ 0x5A) << 16))   # RGBQUAD b, g, r
        e.w16(view, 0x50, 0)
        for _ in range(calls): e.call(0x1018, 0x8E40, [0, view])
        o = [e.r32(table, 4 * i) & 0xFFFFFF for i in range(256)]
        out = (ctypes.c_uint32 * 256)(); lib.m6_cycle(calls, out)
        p = [((v & 0xFF) | (((v >> 8) & 0xFF) << 8) | (((v >> 16) & 0xFF) << 16)) for v in out]
        # port gives r in bits 16-23 for r = i, b = i ^ 0x5A: swap to the RGBQUAD layout (b, g, r)
        p = [((v >> 16) & 0xFF) | (((v >> 8) & 0xFF) << 8) | ((v & 0xFF) << 16) for v in out]
        n += 1
        if o != p:
            d += 1
            if d <= 3: print(f"   after {calls} calls: entries differ {[i for i in range(256) if o[i] != p[i]][:12]}")
    MODE[0] = None
    print(f"palette: {n} call counts, {d} differ")

def part_mouse():
    rnd = random.Random(9); MODE[0] = "mouse"
    lib.m6_mouse.argtypes = [ctypes.c_int] * 4
    def ptinrect(emu):                   # PtInRect(LPRECT, POINT), pascal: point first on the stack
        x, y = signed(emu.arg16(0)), signed(emu.arg16(1))
        rs, ro = emu.arg16(3), emu.arg16(2)
        l, t, r, b = (e.s16(rs, ro + k) for k in (0, 2, 4, 6))
        return 1 if l <= x < r and t <= y < b else 0
    e.import_stub(0x24C, "PtInRect", 8, ptinrect)
    stub(0x1000, 0x2776, 0, mode="mouse")                    # CWnd::Default
    view = e.alloc(0x200); e.w32(view, 0x24, ds << 16)
    n = d = 0
    for case in range(N * 1000):
        ox, oy = rnd.choice([(0, 0), (16, 16), (40, 8)])     # where the play area sits in the window
        e.w16(ds, 0x104e, ox); e.w16(ds, 0x1050, oy); e.w16(ds, 0x1052, ox + 288); e.w16(ds, 0x1054, oy + 288)
        camx, camy = rnd.randrange(0, 10) * 32, rnd.randrange(0, 10) * 32
        e.w16(ds, 0x1076, camx); e.w16(ds, 0x1078, camy); e.w16(ds, 0x107a, camx + 288); e.w16(ds, 0x107c, camy + 288)
        hx, hy = rnd.randrange(0, 9) * 32, rnd.randrange(0, 9) * 32         # the hero's place in the view
        e.w16(ds, 0x10a2, hx + camx); e.w16(ds, 0x10a4, hy + camy)
        if rnd.random() < 0.6: x, y = hx + rnd.randrange(-50, 82), hy + rnd.randrange(-50, 82)
        else: x, y = rnd.randrange(-20, 308), rnd.randrange(-20, 308)
        btn = rnd.randrange(2); held = rnd.randrange(2)
        e.w16(ds, 0x4a, 3); e.w16(view, 0x42, 0); e.w16(view, 0x3a, held)
        e.w32(view, 0x9a, 0x77777777)
        e.call(0x1018, 0x699C, [0, view, (x + ox) & 0xffff, (y + oy) & 0xffff, btn])
        inview = 0 <= x < 288 and 0 <= y < 288
        if not inview and not held:
            o = ("default", e.s16(view, 0x3a)); p = ("default", 0)
        else:
            o = (signed(e.r16(view, 0x9a)), signed(e.r16(view, 0x9c)), e.s16(view, 0x3a))
            k = lib.m6_mouse(x, y, hx, hy)
            p = (k // 3 - 1, k % 3 - 1, btn)
        n += 1; bump('mouse ' + ('default' if o[0] == 'default' else 'still' if o[:2] == (0, 0) else 'diagonal' if 0 not in o[:2] else 'straight'))
        if o != p:
            d += 1
            if d <= 8: print(f"   mouse {x},{y} hero {hx},{hy} button {btn} held {held}: original {o}, port {p}")
    MODE[0] = None
    print(f"mouse: {n} moves, {d} differ; " + ", ".join(f"{k[6:]} {v}" for k, v in sorted(stats.items()) if k.startswith('mouse ')))

for p in parts:
    {"mouse": part_mouse, "palette": part_palette, "history": part_history, "score": part_score, "hints": part_hints, "end": part_end}[p]()
