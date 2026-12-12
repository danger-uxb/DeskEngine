#!/usr/bin/env python3
# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#
# Runs the ORIGINAL game's layout routines inside the Unicorn CPU emulator and
# compares them, stage by stage, with the C++ port (built as libwg.so).
#
# Needs: memory dumps of the original program's segments (exported from Ghidra),
# the port library, and `pip install unicorn`.
#
# Usage: compare_original.py <memdump-folder> <libwg.so> [trials]
import ctypes, random, struct, sys
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_CODE
from unicorn.x86_const import *

dump, libpath = sys.argv[1], sys.argv[2]
trials = int(sys.argv[3]) if len(sys.argv) > 3 else 200

CODE3, CODE5, DATA, RET = 0x2000, 0x3000, 0x4000, 0x7000
GRID, ORDER, THIS, VARS = 0xC000, 0xC400, 0xB000, 0xB800
lib = ctypes.CDLL(libpath)
I16 = ctypes.c_int16 * 100

def rand_step(s):
    s = (s * 0x343FD + 0x269EC3) & 0xFFFFFFFF
    return s, (s >> 16) & 0x7FFF

class Original:
    def __init__(self):
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_16)
        uc.mem_map(0x20000, 0x10000); uc.mem_write(0x20000, open(f"{dump}/Code3.bin", "rb").read())
        uc.mem_map(0x30000, 0x10000); uc.mem_write(0x30000, open(f"{dump}/Code5.bin", "rb").read())
        uc.mem_map(0x40000, 0x10000); uc.mem_write(0x40000, open(f"{dump}/Data6.bin", "rb").read())
        uc.mem_map(0x70000, 0x1000);  uc.mem_write(0x70000, b"\xF4" * 16)
        uc.hook_add(UC_HOOK_CODE, self.hook, begin=0x20000, end=0x3FFFF)
        self.rng = 1
        self.calls = 0

    def hook(self, uc, addr, size, _):
        if size != 5: return
        b = uc.mem_read(addr, 5)
        if b[0] != 0x9A: return
        off, seg = struct.unpack("<HH", bytes(b[1:5]))
        cs = uc.reg_read(UC_X86_REG_CS); ip = uc.reg_read(UC_X86_REG_IP)
        if seg == 0x1008 and off == 0x635C:
            self.rng, v = rand_step(self.rng)
            self.calls += 1
            uc.reg_write(UC_X86_REG_AX, v)
            uc.reg_write(UC_X86_REG_IP, ip + 5)
            return
        target = {0x1010: CODE3, 0x1020: CODE5}.get(seg)
        if target is None:
            raise RuntimeError(f"unexpected far call {seg:04x}:{off:04x} at {cs:04x}:{ip:04x}")
        sp = uc.reg_read(UC_X86_REG_SP) - 4
        uc.mem_write(DATA * 16 + sp, struct.pack("<HH", ip + 5, cs))
        uc.reg_write(UC_X86_REG_SP, sp)
        uc.reg_write(UC_X86_REG_CS, target)
        uc.reg_write(UC_X86_REG_IP, off)

    def w16(self, off, v): self.uc.mem_write(DATA * 16 + off, struct.pack("<h", v))
    def r16(self, off): return struct.unpack("<h", bytes(self.uc.mem_read(DATA * 16 + off, 2)))[0]

    def call(self, seg, off, args):
        """args: list of 16-bit words in parameter order ([BP+6] first)."""
        uc = self.uc
        sp = 0xF000
        words = list(args)
        for w in reversed(words):
            sp -= 2; uc.mem_write(DATA * 16 + sp, struct.pack("<H", w & 0xFFFF))
        sp -= 4; uc.mem_write(DATA * 16 + sp, struct.pack("<HH", 0, RET))
        for r, v in ((UC_X86_REG_SS, DATA), (UC_X86_REG_DS, DATA), (UC_X86_REG_ES, DATA),
                     (UC_X86_REG_SP, sp), (UC_X86_REG_BP, 0), (UC_X86_REG_CS, seg), (UC_X86_REG_IP, off)):
            uc.reg_write(r, v)
        uc.emu_start(seg * 16 + off, RET * 16, count=50_000_000)

    def set_grid(self, grid, base=GRID):
        self.uc.mem_write(DATA * 16 + base - 0x40, b"\0" * (200 + 0x80))
        self.uc.mem_write(DATA * 16 + base, struct.pack("<100h", *grid))
    def get_grid(self, base=GRID):
        return list(struct.unpack("<100h", bytes(self.uc.mem_read(DATA * 16 + base, 200))))

    def grow_ring(self, grid, rs, ring, count, maxB, maxT, placed, blockades, tunnels):
        self.set_grid(grid); self.rng = rs
        self.w16(VARS + 0, placed); self.w16(VARS + 2, blockades); self.w16(VARS + 4, tunnels)
        args = [THIS, DATA, VARS + 0, DATA, VARS + 2, DATA, maxB, VARS + 4, DATA, maxT, GRID, DATA, count, ring]
        self.call(CODE3, 0x6C5C, args)
        return self.get_grid(), self.rng, self.r16(VARS), self.r16(VARS + 2), self.r16(VARS + 4)

    def grow_edge(self, grid, rs, count):
        """Runs the edge loop inline in the original generator (1010:8996 .. 1010:8d8f)."""
        uc = self.uc
        bp = 0xE000
        uc.mem_write(DATA * 16 + bp - 0x200, b"\0" * 0x200)
        uc.mem_write(DATA * 16 + bp - 0x106, struct.pack("<100h", *grid))
        uc.mem_write(DATA * 16 + bp - 2, struct.pack("<h", count))
        self.rng = rs
        for r, v in ((UC_X86_REG_SS, DATA), (UC_X86_REG_DS, DATA), (UC_X86_REG_ES, DATA),
                     (UC_X86_REG_SP, bp - 0x1F0), (UC_X86_REG_BP, bp), (UC_X86_REG_CS, CODE3), (UC_X86_REG_IP, 0x8996)):
            uc.reg_write(r, v)
        uc.emu_start(CODE3 * 16 + 0x8996, CODE3 * 16 + 0x8D8F, count=50_000_000)
        return list(struct.unpack("<100h", bytes(uc.mem_read(DATA * 16 + bp - 0x106, 200)))), self.rng

    def cut_islands(self, grid, rs, tunnels):
        self.set_grid(grid); self.rng = rs
        self.call(CODE3, 0x7490, [THIS, DATA, GRID, DATA, tunnels])
        return self.get_grid(), self.rng

    def place_puzzles(self, grid, order, rs):
        self.set_grid(grid); self.set_grid(order, ORDER); self.rng = rs
        self.call(CODE5, 0x1426, [THIS, DATA, ORDER, DATA, GRID, DATA])
        n = self.uc.reg_read(UC_X86_REG_AX)
        return self.get_grid(), self.get_grid(ORDER), self.rng, n

def port_ring(grid, rs, ring, count, maxB, maxT, placed, blockades, tunnels):
    g = I16(*grid); s = ctypes.c_uint32(rs)
    p, b, t = ctypes.c_int(placed), ctypes.c_int(blockades), ctypes.c_int(tunnels)
    lib.wg_grow_ring(g, ctypes.byref(s), ring, count, maxB, maxT, ctypes.byref(p), ctypes.byref(b), ctypes.byref(t))
    return list(g), s.value, p.value, b.value, t.value

def port_edge(grid, rs, count, placed):
    g = I16(*grid); s = ctypes.c_uint32(rs); p = ctypes.c_int(placed)
    lib.wg_grow_edge(g, ctypes.byref(s), count, ctypes.byref(p))
    return list(g), s.value, p.value

def port_islands(grid, rs, tunnels):
    g = I16(*grid); s = ctypes.c_uint32(rs)
    lib.wg_cut_islands(g, ctypes.byref(s), tunnels)
    return list(g), s.value

def port_puzzles(grid, order, rs):
    g = I16(*grid); o = I16(*order); s = ctypes.c_uint32(rs)
    n = lib.wg_place_puzzles(g, o, ctypes.byref(s))
    return list(g), list(o), s.value, n

def main():
    orig = Original()
    fails = {"ring": 0, "edge": 0, "islands": 0, "puzzles": 0}
    checks = {"ring": 0, "edge": 0, "islands": 0, "puzzles": 0}
    for t in range(trials):
        seed = random.randrange(0, 0x10000)
        size = random.choice((1, 2, 3))
        s = seed
        s, a = rand_step(s); s, b = rand_step(s); s, _ = rand_step(s)
        s, sx = rand_step(s); s, sy = rand_step(s)
        maxT, maxB = a % 3, b % 4
        grid = [0] * 100
        for c in (44, 45, 54, 55): grid[c] = 1
        grid[(sy % 2 + 4) * 10 + sx % 2 + 4] = 0xC9
        placed, blockades, tunnels = 4, 0, 0
        cfg = {1: (5, 8, 4, 6, 1, 1, 1, 1), 2: (6, 12, 6, 12, 6, 11, 4, 11), 3: (7, 12, 7, 14, 8, 17, 5, 12)}[size]
        r2lo, r2hi, r3lo, r3hi, r4lo, r4hi, elo, ehi = cfg
        for ring in (2, 3, 4):
            s, v = rand_step(s)
            if ring == 2: count = min(12, v % (r2hi - r2lo + 1) + r2lo + maxB + maxT)
            elif ring == 3: count = r3lo + v % (r3hi - r3lo + 1)
            else: count = v % (r4hi - r4lo + 1) + r4lo
            o = orig.grow_ring(grid, s, ring, count, maxB, maxT, placed, blockades, tunnels)
            p = port_ring(grid, s, ring, count, maxB, maxT, placed, blockades, tunnels)
            checks["ring"] += 1
            if o != p:
                fails["ring"] += 1
                if fails["ring"] <= 3: print(f"ring {ring} mismatch seed {seed} size {size}\n orig {o[1:]} \n port {p[1:]}")
            grid, s, placed, blockades, tunnels = o
        s, v = rand_step(s)
        ecount = v % (ehi - elo + 1) + elo
        o = orig.grow_edge(grid, s, ecount)
        p = port_edge(grid, s, ecount, placed)
        checks["edge"] += 1
        if o != (p[0], p[1]):
            fails["edge"] += 1
            if fails["edge"] <= 3: print(f"edge mismatch seed {seed} size {size}: rng {o[1]} vs {p[1]}")
        grid, s = o
        o = orig.cut_islands(grid, s, tunnels); p = port_islands(grid, s, tunnels)
        if tunnels: checks["islands_with_tunnels"] = checks.get("islands_with_tunnels", 0) + 1; fails.setdefault("islands_with_tunnels", 0)
        checks["islands"] += 1
        if o != p:
            fails["islands"] += 1
            if fails["islands"] <= 3: print(f"islands mismatch seed {seed}: rng {o[1]} vs {p[1]}")
        grid, s = o
        order = [-1] * 100
        o = orig.place_puzzles(grid, order, s); p = port_puzzles(grid, order, s)
        checks["puzzles"] += 1
        if o != p:
            fails["puzzles"] += 1
            if fails["puzzles"] <= 3: print(f"puzzles mismatch seed {seed}: n {o[3]} vs {p[3]}, rng {o[2]} vs {p[2]}")
    for k in checks: print(f"{k:8s}: {checks[k] - fails[k]}/{checks[k]} identical")
    print("rand calls emulated:", orig.calls)

main()
