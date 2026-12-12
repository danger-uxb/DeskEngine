#!/usr/bin/env python3
# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#
# Runs the ORIGINAL engine's data loader and world generator headless, inside the
# Win16 protected-mode emulator, so the port can be compared with it world by world.
#
#   orig = OriginalEngine(memdump_dir, imports_txt, daw_path)
#   orig.load()                       # original section loaders fill a document object
#   orig.generate(seed, size)         # original 1010:8524
#   orig.world()                      # 10x10 cells as the original stores them
import struct, sys
from win16emu import Win16, IMPORT_SEL
from unicorn.x86_const import *

DS = 0x1028
FILE_VT_BASE = 0xF000          # fake CFile vtable entries live at IMPORT_SEL:F000 + slot


class OriginalEngine:
    def __init__(self, dump, imports_txt, daw_path, verbose=False):
        self.emu = e = Win16(dump)
        self.verbose = verbose
        self.daw = open(daw_path, "rb").read()
        self.pos = 0
        self.names = {}
        for line in open(imports_txt):
            parts = line.split()
            if len(parts) >= 2 and parts[0].startswith("1358:"):
                self.names[int(parts[0][5:], 16)] = parts[1]
        self.heap_sizes = {}
        self._install_imports()
        self._install_file()
        # The document object: one zeroed 64 KB selector, with a fake CDocument vtable
        # that reports a single (dummy) view.
        self.doc_sel = e.alloc(0x10000)
        self.doc = (self.doc_sel, 0)
        self.view_sel = e.alloc(0x1000)
        self._install_vtable(self.doc_sel, 0xE000, "CDocument", {
            0x38: (4, lambda emu: 1),                                      # GetFirstViewPosition
            0x3C: (8, self._get_next_view),                                # GetNextView
        })

        # Loading/saving the recently-played goal lists from the INI file: a fresh
        # install has none, so both routines are skipped.
        e.hook_function(0x1018, 0xEB1E, lambda emu: emu.return_far(None, 4))
        e.hook_function(0x1018, 0xE79E, lambda emu: emu.return_far(None, 4))
        # CWinApp::WriteProfileString / GetProfileInt: no application object here.
        e.hook_function(0x1000, 0xBFEC, lambda emu: emu.return_far(1, 0x10))

    def _install_vtable(self, obj_sel, stub_base, cls, slots):
        e = self.emu
        vt = e.alloc(0x200)
        e.w32(obj_sel, 0, vt << 16)
        for slot in range(0, 0x100, 4):
            e.w32(vt, slot, (IMPORT_SEL << 16) | (stub_base + slot))
            if slot in slots:
                nb, fn = slots[slot]
                e.import_stub(stub_base + slot, f"{cls}+{slot:#x}", nb, fn)
            else:
                def other(emu, slot=slot): raise RuntimeError(f"{cls} vtable slot {slot:#x} not emulated")
                e.import_stub(stub_base + slot, f"{cls}+{slot:#x}", 0, other)

    def _get_next_view(self, emu):
        # GetNextView(POSITION far& rPos) on this: stack = this(off, seg), rPos(off, seg)
        pos_off, pos_sel = emu.arg16(2), emu.arg16(3)
        emu.w32(pos_sel, pos_off, 0)
        return self.view_sel << 16

    # ------------------------------------------------------------------ imports
    def _install_imports(self):
        e = self.emu
        stub = lambda name, nb, fn: e.import_stub(self._off(name), name, nb, fn)

        def galloc(emu):
            flags = emu.arg16(2); size = emu.arg16(0) | (emu.arg16(1) << 16)
            if size > 0x10000:
                raise RuntimeError(f"GlobalAlloc of {size} bytes (huge) not supported")
            sel = emu.alloc(size); self.heap_sizes[sel] = size
            if self.verbose: print(f"    GlobalAlloc({size:#x}, flags {flags:#x}) -> {sel:#x}")
            return sel
        def grealloc(emu):
            flags = emu.arg16(0); h = emu.arg16(3); size = emu.arg16(1) | (emu.arg16(2) << 16)
            if self.verbose: print(f"    GlobalReAlloc({h:#x}, {size:#x}, flags {flags:#x})")
            if flags & 0x80:          # GMEM_MODIFY: only flags change
                return h
            if size > 0x10000:
                raise RuntimeError(f"GlobalReAlloc to {size} bytes not supported")
            self.heap_sizes[h] = size
            return h
        stub("GLOBALALLOC", 6, galloc)
        stub("GLOBALREALLOC", 8, grealloc)
        stub("GLOBALFREE", 2, lambda emu: 0)
        stub("GLOBALLOCK", 2, lambda emu: (emu.arg16(0) << 16))
        stub("GLOBALUNLOCK", 2, lambda emu: 0)
        stub("GLOBALSIZE", 2, lambda emu: self.heap_sizes.get(emu.arg16(0), 0x10000))
        stub("GETCURRENTTASK", 0, lambda emu: 1)
        stub("GETMODULEHANDLE", 4, lambda emu: 1)
        stub("CATCH", 4, lambda emu: 0)
        def throw(emu): raise RuntimeError("original code called Throw (an exception)")
        stub("THROW", 6, throw)
        stub("GETPRIVATEPROFILEINT", 14, lambda emu: emu.arg16(2))
        def gpps(emu):
            size = emu.arg16(2); ret = (emu.arg16(4), emu.arg16(3)); dflt = (emu.arg16(6), emu.arg16(5))
            s = b""
            if dflt != (0, 0):
                while True:
                    c = emu.rd(dflt[0], dflt[1] + len(s), 1)
                    if c == b"\0": break
                    s += c
            s = s[: max(0, size - 1)]
            emu.wr(ret[0], ret[1], s + b"\0")
            return len(s)
        stub("GETPRIVATEPROFILESTRING", 22, gpps)
        stub("WRITEPRIVATEPROFILESTRING", 16, lambda emu: 1)
        stub("PEEKMESSAGE", 12, lambda emu: 0)
        stub("WAITMESSAGE", 0, lambda emu: None)
        def loadstring(emu):
            buf = (emu.arg16(2), emu.arg16(1)); emu.wr(buf[0], buf[1], b"\0"); return 0
        stub("LOADSTRING", 10, loadstring)
        stub("DOS3CALL", 0, self._dos)
        e.dos = self._dos
        # anything else: fail loudly with the import's name
        for off, name in self.names.items():
            if off not in e.imports:
                def missing(emu, name=name): raise RuntimeError(f"unstubbed Windows call {name}")
                e.import_stub(off, name, 0, missing)

    def _off(self, name):
        for off, n in self.names.items():
            if n == name: return off
        raise KeyError(name)

    def _dos(self, emu):
        ax = emu.reg(UC_X86_REG_AX); ah = (ax >> 8) & 0xFF
        if ah == 0x2A:      # get date: fixed, so runs are repeatable
            emu.setreg(UC_X86_REG_CX, 1996); emu.setreg(UC_X86_REG_DX, (6 << 8) | 1); emu.setreg(UC_X86_REG_AX, (ax & 0xFF00) | 6)
            return None
        if ah == 0x2C:      # get time
            emu.setreg(UC_X86_REG_CX, (12 << 8) | 0); emu.setreg(UC_X86_REG_DX, 0)
            return None
        raise RuntimeError(f"DOS function {ah:02x}h not emulated")

    # ------------------------------------------------------------------ fake CFile
    def _install_file(self):
        e = self.emu
        self.file_sel = e.alloc(0x100)
        vt_sel = e.alloc(0x100)
        e.w32(self.file_sel, 0, (vt_sel << 16) | 0)          # object -> vtable
        for slot in range(0, 0x80, 4):
            e.w32(vt_sel, slot, (IMPORT_SEL << 16) | (FILE_VT_BASE + slot))
            if slot == 0x2C:
                e.import_stub(FILE_VT_BASE + slot, "CFile::Read", 10, self._file_read)
            else:
                def other(emu, slot=slot): raise RuntimeError(f"CFile vtable slot {slot:#x} not emulated")
                e.import_stub(FILE_VT_BASE + slot, f"CFile+{slot:#x}", 0, other)

    def _file_read(self, emu):
        # Read(void far* lpBuf, UINT nCount) on `this`: stack holds this, nCount, lpBuf (low to high)
        count, buf_off, buf_sel = emu.arg16(2), emu.arg16(3), emu.arg16(4)
        data = self.daw[self.pos: self.pos + count]
        self.pos += len(data)
        emu.wr(buf_sel, buf_off, data)
        return len(data)

    # ------------------------------------------------------------------ driving
    LOADERS = {
        "TNAM": 0xB440, "ZONE": 0x5450, "ZAUX": 0xB1EC, "ZAX2": 0xB2C0, "ZAX3": 0xB256,
        "CHAR": 0xA3FE, "CHWP": 0xB3AC, "CAUX": 0xB32A, "HTSP": 0xB72C, "PUZ2": 0xB10A, "ACTN": 0xB5D4,
    }

    def load(self, skip=("SNDS", "STUP")):
        e = self.emu
        self.pos = 0
        while self.pos < len(self.daw):
            tag = self.daw[self.pos: self.pos + 4].decode("latin1")
            size = struct.unpack_from("<I", self.daw, self.pos + 4)[0]
            self.pos += 8
            if tag == "ENDF": break
            if tag == "VERS": continue
            if tag in skip or (tag not in self.LOADERS and tag != "TILE"):
                if tag == "ZONE":
                    raise RuntimeError("ZONE must be loaded")
                self.pos += size
                continue
            start = self.pos
            if self.verbose: print(f"loading {tag} ({size} bytes)")
            if tag == "TILE":
                ok = e.call(0x1010, 0x3EAC, [self.doc[1], self.doc[0], size & 0xFFFF, size >> 16, 0, self.file_sel])
            else:
                ok = e.call(0x1010, self.LOADERS[tag], [self.doc[1], self.doc[0], 0, self.file_sel])
            if self.verbose: print(f"  -> returned {ok & 0xFFFF}, consumed {self.pos - start} of {size}")
            self.pos = start + size

    def generate(self, seed, size=2):
        e = self.emu
        e.w16(self.doc_sel, 0x109E, size)       # WorldSize
        e.w16(self.doc_sel, 0x52, 0xFFFF)       # no forced goal
        r = e.call(0x1010, 0x8524, [self.doc[1], self.doc[0], seed & 0xFFFF, (seed >> 16) & 0xFFFF])
        return r & 0xFFFF

    def world(self):
        """Returns 100 tuples of the 22-byte world cells (11 words each)."""
        out = []
        for i in range(100):
            out.append(struct.unpack("<11h", self.emu.rd(self.doc_sel, 0x394 + i * 22, 22)))
        return out


if __name__ == "__main__":
    dump, imports, daw = sys.argv[1:4]
    eng = OriginalEngine(dump, imports, daw, verbose=False)
    eng.load()
    print("loaded")
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 1
    r = eng.generate(seed, 2)
    print("generate returned", r)
    w = eng.world()
    print("zone types:")
    for y in range(10):
        print(" ".join(f"{w[y*10+x][1]:3d}" if w[y*10+x][0] >= 0 else "  ." for x in range(10)))
    print("start", eng.emu.s16(eng.doc_sel, 0xC28), eng.emu.s16(eng.doc_sel, 0xC2A))
