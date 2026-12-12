# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Runs the ORIGINAL save (1010:c3aa) and load (1010:cb72) routines in the emulator
# against an in-memory file, so .WLD files can be made and read by the original.
#   s = OrigSave(eng)              # an OriginalEngine that has loaded the DAW
#   data, log = s.save()           # bytes written, and (offset, size, source) per write
#   s.load(data)                   # the original reads them back into its document
import os, struct
import capstone
from paths import MEMDUMP

SEGBIN = {0x1000: 'Code1', 0x1008: 'Code2', 0x1010: 'Code3', 0x1018: 'Code4', 0x1020: 'Code5'}
_md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_16)

def retf_bytes(sel, off):
    b = open(os.path.join(MEMDUMP, SEGBIN[sel] + '.bin'), 'rb').read()
    for ins in _md.disasm(b[off:off + 0x3000], off):
        if ins.mnemonic == 'retf': return int(ins.op_str, 0) if ins.op_str else 0
    raise RuntimeError(f"no retf in {sel:04x}:{off:04x}")


class OrigSave:
    def __init__(self, eng):
        self.eng = eng; e = self.e = eng.emu
        self.buf = bytearray(); self.pos = 0; self.log = []
        self.path = b"SAVE.WLD\0"
        # operator new (1008:51c2, cdecl): a fresh selector per object
        e.hook_function(0x1008, 0x51C2, lambda emu: emu.return_far(emu.alloc(0x400) << 16, 0))
        # CFileDialog: constructor (1000:7520) gives it a vtable; DoModal says OK; the path at +0x40
        self.dlg_vt = self._vtable({0x6C: (0, lambda emu: 1), 0x04: (2, lambda emu: 0)}, 0xD000, "CFileDialog")
        n7520 = retf_bytes(0x1000, 0x7520)
        def dlg(emu):
            this = (emu.arg16(1), emu.arg16(0))
            e.w32(this[0], this[1], self.dlg_vt << 16)
            e.wr(this[0], this[1] + 0x100, self.path); e.w32(this[0], this[1] + 0x40, (this[0] << 16) | (this[1] + 0x100))
            emu.return_far((this[0] << 16) | this[1], n7520)
        e.hook_function(0x1000, 0x7520, dlg)
        # CFile: constructor (1000:1aa2); Open (+0x18), Read (+0x2c), Write (+0x30), Close (+0x44), destructor (+4)
        self.file_vt = self._vtable({0x18: (14, lambda emu: 1), 0x2C: (10, self._read), 0x30: (10, self._write),
                                     0x44: (4, lambda emu: 0), 0x04: (6, lambda emu: 0),
                                     0x10: (4, lambda emu: len(self.buf))}, 0xD400, "CFile")
        n1aa2 = retf_bytes(0x1000, 0x1AA2)
        def fil(emu):
            this = (emu.arg16(1), emu.arg16(0))
            e.w32(this[0], this[1], self.file_vt << 16)
            emu.return_far((this[0] << 16) | this[1], n1aa2)
        e.hook_function(0x1000, 0x1AA2, fil)
        nbox = retf_bytes(0x1000, 0xBCD2)
        def box(emu):
            if emu.arg16(1) == 4 and emu.arg16(2) == 3:       # "discard the current world?" (1010:cb8c): Yes
                emu.return_far(6, nbox); return
            raise RuntimeError(f"original showed a message box (AfxMessageBox) from {emu.backtrace()} id/arg words {[hex(emu.arg16(i)) for i in range(4)]}")
        e.hook_function(0x1000, 0xBCD2, box)

    def _vtable(self, slots, base, cls):
        e = self.e
        vt = e.alloc(0x100)
        for slot in range(0, 0x80, 4):
            e.w32(vt, slot, (0x1358 << 16) | (base + slot))
            if slot in slots:
                nb, fn = slots[slot]
                e.import_stub(base + slot, f"{cls}+{slot:#x}", nb, fn)
            else:
                def other(emu, slot=slot): raise RuntimeError(f"{cls} vtable slot {slot:#x} not emulated")
                e.import_stub(base + slot, f"{cls}+{slot:#x}", 0, other)
        return vt

    def _write(self, emu):
        count, off, sel = emu.arg16(2), emu.arg16(3), emu.arg16(4)
        data = emu.rd(sel, off, count)
        self.log.append((len(self.buf), count, sel, off, data))
        self.buf += data
        return None

    def _read(self, emu):
        count, off, sel = emu.arg16(2), emu.arg16(3), emu.arg16(4)
        data = bytes(self.buf[self.pos:self.pos + count]); self.pos += len(data)
        self.log.append((self.pos - len(data), count, sel, off, data))
        emu.wr(sel, off, data)
        return len(data)

    def save(self):
        self.buf = bytearray(); self.log = []
        self.e.call(0x1010, 0xC3AA, [self.eng.doc[1], self.eng.doc[0]])
        return bytes(self.buf), self.log

    def load(self, data, entry=0xCB72):
        self.buf = bytearray(data); self.pos = 0; self.log = []
        self.e.call(0x1010, entry, [self.eng.doc[1], self.eng.doc[0]])
        return self.log
