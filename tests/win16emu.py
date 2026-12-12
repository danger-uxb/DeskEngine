#!/usr/bin/env python3
# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#
# Minimal 16-bit protected-mode host for running routines of the original
# DESKADV.EXE inside Unicorn, for verifying the port. Each NE segment keeps its
# original selector (0x1000, 0x1008, ... as loaded by Ghidra) via a GDT, so the
# original code runs unmodified. Windows/MFC calls that matter are stubbed.
import struct
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, UC_HOOK_INTR, UC_HOOK_MEM_INVALID, UcError
from unicorn.x86_const import *

GDT_BASE = 0x00F00000
SEL = {"Code1": 0x1000, "Code2": 0x1008, "Code3": 0x1010, "Code4": 0x1018, "Code5": 0x1020, "Data6": 0x1028}
IMPORT_SEL = 0x1358
HEAP_SEL0 = 0x1400          # first selector handed out for heap blocks
RET_SEL = 0x13F8            # sentinel code segment for returning to Python
RET_OFF = 0x0FF0
LIN = lambda sel: 0x01000000 + (sel >> 3) * 0x10000   # linear base for each selector (64 KB apart)


def descriptor(base, limit, code):
    access = 0x9A if code else 0x92          # present, ring 0, code (exec/read) or data (read/write)
    flags = 0x0                               # 16-bit, byte granularity
    return struct.pack("<HHBBBB", limit & 0xFFFF, base & 0xFFFF, (base >> 16) & 0xFF, access,
                       ((limit >> 16) & 0xF) | (flags << 4), (base >> 24) & 0xFF)


class Win16:
    def __init__(self, dump):
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        self.gdt = bytearray(0x10000)
        self.mapped = set()
        for name, sel in SEL.items():
            data = open(f"{dump}/{name}.bin", "rb").read()
            self.add_segment(sel, 0x10000, code=name.startswith("Code"), data=data)
        self.add_segment(IMPORT_SEL, 0x10000, code=True, data=b"\xCB" * 0x10000)
        self.add_segment(RET_SEL, 0x1000, code=True, data=b"\xF4" * 0x1000)
        uc.mem_map(GDT_BASE, 0x10000)
        self.flush_gdt()
        uc.reg_write(UC_X86_REG_GDTR, (0, GDT_BASE, 0xFFFF, 0))
        cr0 = uc.reg_read(UC_X86_REG_CR0)
        uc.reg_write(UC_X86_REG_CR0, cr0 | 1)
        self.imports = {}        # offset in IMPORT_SEL -> (name, handler, arg_bytes)
        self.hooks = {}          # (sel, off) -> handler(emu) returning True if handled (skip call)
        self.next_heap = HEAP_SEL0
        # Only the import segment is hooked: hooking every instruction is far too slow.
        uc.hook_add(UC_HOOK_CODE, self._code_hook, begin=LIN(IMPORT_SEL), end=LIN(IMPORT_SEL) + 0xFFFF)
        self.trace = False
        self.dos = None          # handler for INT 21h / DOS3CALL, set by the host
        uc.hook_add(UC_HOOK_INTR, self._intr)

    def _intr(self, uc, intno, _):
        if intno == 0x21 and self.dos:
            self.dos(self)
            return
        cs = self.reg(UC_X86_REG_CS); ip = self.reg(UC_X86_REG_EIP) & 0xFFFF
        raise RuntimeError(f"interrupt {intno:#x} at {cs:04x}:{ip:04x}")

    # --- segments --------------------------------------------------------
    def add_segment(self, sel, size, code=False, data=b""):
        base = LIN(sel)
        if base not in self.mapped:
            self.uc.mem_map(base, 0x10000)
            self.mapped.add(base)
        if data:
            self.uc.mem_write(base, bytes(data[:0x10000]))
        idx = sel >> 3
        self.gdt[idx * 8: idx * 8 + 8] = descriptor(base, max(size, 1) - 1, code)

    def flush_gdt(self):
        self.uc.mem_write(GDT_BASE, bytes(self.gdt))

    def alloc(self, size):
        """Allocate a fresh 64 KB data selector; returns (sel, 0)."""
        sel = self.next_heap
        self.next_heap += 8
        self.add_segment(sel, 0x10000, code=False, data=b"\0" * 0x10000)   # always a full 64 KB limit
        self.flush_gdt()
        return sel

    # --- memory helpers ----------------------------------------------------
    def lin(self, sel, off): return LIN(sel) + off
    def rd(self, sel, off, n): return bytes(self.uc.mem_read(self.lin(sel, off), n))
    def wr(self, sel, off, b): self.uc.mem_write(self.lin(sel, off), bytes(b))
    def r16(self, sel, off): return struct.unpack("<H", self.rd(sel, off, 2))[0]
    def s16(self, sel, off): return struct.unpack("<h", self.rd(sel, off, 2))[0]
    def w16(self, sel, off, v): self.wr(sel, off, struct.pack("<H", v & 0xFFFF))
    def r32(self, sel, off): return struct.unpack("<I", self.rd(sel, off, 4))[0]
    def w32(self, sel, off, v): self.wr(sel, off, struct.pack("<I", v & 0xFFFFFFFF))
    def far(self, sel, off):
        v = self.r32(sel, off); return (v >> 16, v & 0xFFFF)

    def reg(self, r): return self.uc.reg_read(r)
    def setreg(self, r, v): self.uc.reg_write(r, v)

    # --- calls ---------------------------------------------------------------
    def import_stub(self, off, name, arg_bytes, handler):
        self.imports[off] = (name, handler, arg_bytes)

    def _code_hook(self, uc, addr, size, _):
        cs = uc.reg_read(UC_X86_REG_CS); ip = uc.reg_read(UC_X86_REG_EIP) & 0xFFFF
        if cs == IMPORT_SEL:
            name, handler, nb = self.imports.get(ip, (None, None, 0))
            if handler is None:
                raise RuntimeError(f"unhandled import {ip:04x}")
            ret = handler(self)
            sp = uc.reg_read(UC_X86_REG_SP); ss = uc.reg_read(UC_X86_REG_SS)
            rip, rcs = struct.unpack("<HH", self.rd(ss, sp, 4))
            if ret is not None:
                uc.reg_write(UC_X86_REG_AX, ret & 0xFFFF)
                uc.reg_write(UC_X86_REG_DX, (ret >> 16) & 0xFFFF)
            uc.reg_write(UC_X86_REG_SP, sp + 4 + nb)
            self.jump(rcs, rip)
            return
        h = self.hooks.get((cs, ip))
        if h is not None:
            h(self)

    def hook_function(self, sel, off, handler):
        """Run handler when execution reaches sel:off (e.g. to replace a routine)."""
        self.hooks[(sel, off)] = handler
        a = LIN(sel) + off
        self.uc.hook_add(UC_HOOK_CODE, self._code_hook, begin=a, end=a)

    def jump(self, sel, off):
        self.uc.reg_write(UC_X86_REG_CS, sel)
        self.uc.reg_write(UC_X86_REG_EIP, off)

    def return_far(self, value=None, arg_bytes=0):
        """Emulate RETF n from a hooked function entry (callee-pops convention)."""
        sp = self.reg(UC_X86_REG_SP); ss = self.reg(UC_X86_REG_SS)
        rip, rcs = struct.unpack("<HH", self.rd(ss, sp, 4))
        if value is not None:
            self.setreg(UC_X86_REG_AX, value & 0xFFFF)
            self.setreg(UC_X86_REG_DX, (value >> 16) & 0xFFFF)
        self.setreg(UC_X86_REG_SP, sp + 4 + arg_bytes)
        self.jump(rcs, rip)

    def backtrace(self, depth=8):
        """Walk saved BP frames (far calls: [BP+2] = IP, [BP+4] = CS)."""
        out = []
        ss = self.reg(UC_X86_REG_SS); bp = self.reg(UC_X86_REG_BP)
        for _ in range(depth):
            try:
                nbp, ip, cs = struct.unpack("<HHH", self.rd(ss, bp, 6))
            except Exception:
                break
            out.append(f"{cs:04x}:{ip:04x}")
            if nbp <= bp: break
            bp = nbp & ~1
        return " <- ".join(out)

    def arg16(self, i):
        """i-th 16-bit word above the return address at a function entry (word 0 = [SP+4])."""
        sp = self.reg(UC_X86_REG_SP); ss = self.reg(UC_X86_REG_SS)
        return self.r16(ss, sp + 4 + 2 * i)

    def call(self, sel, off, words, ds=0x1028, sp=0xF000, max_insns=0):
        """Far call with `words` as the parameter words in [BP+6] order (first word lowest)."""
        ss = 0x1028
        for w in reversed(words):
            sp -= 2; self.w16(ss, sp, w)
        sp -= 4; self.wr(ss, sp, struct.pack("<HH", RET_OFF, RET_SEL))
        for r, v in ((UC_X86_REG_SS, ss), (UC_X86_REG_DS, ds), (UC_X86_REG_ES, ds), (UC_X86_REG_SP, sp),
                     (UC_X86_REG_BP, 0)):
            self.setreg(r, v)
        self.jump(sel, off)
        try:
            self.uc.emu_start(off, RET_OFF, count=max_insns)
        except UcError as e:
            cs = self.reg(UC_X86_REG_CS); ip = self.reg(UC_X86_REG_EIP) & 0xFFFF
            raise RuntimeError(f"emulation error {e} at {cs:04x}:{ip:04x}; callers {self.backtrace()}") from None
        cs = self.reg(UC_X86_REG_CS)
        if cs != RET_SEL:
            ip = self.reg(UC_X86_REG_EIP) & 0xFFFF
            raise RuntimeError(f"stopped early at {cs:04x}:{ip:04x} (instruction limit?)")
        return self.reg(UC_X86_REG_AX) | (self.reg(UC_X86_REG_DX) << 16)


if __name__ == "__main__":
    import sys
    emu = Win16(sys.argv[1])
    # Smoke test: ring table lookup 1010:a3e2(this far, row, col)
    v = emu.call(0x1010, 0xA3E2, [0, 0, 4, 4])
    print("ring(4,4) =", v & 0xFFFF)
    v = emu.call(0x1010, 0xA3E2, [0, 0, 0, 3])
    print("ring(0,3) =", v & 0xFFFF)
    # rand(): seed state at DS:0xCC8
    emu.w32(0x1028, 0xCC8, 1)
    print("rand =", [emu.call(0x1008, 0x635C, []) & 0x7FFF for _ in range(3)])
