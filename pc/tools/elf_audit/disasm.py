#!/usr/bin/env python3
"""Disassemble the PS3 EBOOT.elf and annotate absolute string references.

PPU code builds 32-bit addresses with `lis rX,hi` followed by `addi/addic/ori rY,rX,lo`
(or a load with displacement). We track the last `lis` per register inside a function
and annotate the completing instruction with the resolved address and C string.
Output: one line per instruction, "addr<TAB>mnemonic operands[<TAB>; ref=0x.. "string"]".
"""
import re, subprocess, sys, struct

ELF = sys.argv[1] if len(sys.argv) > 1 else 'gamedata/NPUA80543/USRDIR/EBOOT.elf'
OUT = sys.argv[2] if len(sys.argv) > 2 else '/dev/stdout'
data = open(ELF, 'rb').read()

# Program header load segments: (vaddr, offset, filesz)
def segments():
    phoff = struct.unpack('>Q', data[0x20:0x28])[0]
    phentsize, phnum = struct.unpack('>HH', data[0x36:0x3a])
    segs = []
    for i in range(phnum):
        p = data[phoff + i * phentsize: phoff + (i + 1) * phentsize]
        ptype, _flags, off, vaddr, _pa, filesz = struct.unpack('>IIQQQQ', p[:40])
        if ptype == 1 and filesz:
            segs.append((vaddr, off, filesz))
    return segs
SEGS = segments()

def va_off(va):
    for vaddr, off, size in SEGS:
        if vaddr <= va < vaddr + size:
            return off + va - vaddr
    return None

def cstring(va, limit=200):
    off = va_off(va)
    if off is None:
        return None
    end = data.find(b'\0', off, off + limit)
    if end <= off:
        return None
    s = data[off:end]
    if all(32 <= c < 127 or c in (9, 10) for c in s):
        return s.decode()
    return None

def main():
    dis = subprocess.run(['llvm-objdump', '-d', '--no-show-raw-insn', '--triple=powerpc64', ELF],
                         capture_output=True, text=True).stdout
    line_re = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
    his = {}
    out = open(OUT, 'w')
    for raw in dis.splitlines():
        m = line_re.match(raw)
        if not m:
            continue
        addr, op, args = m.group(1), m.group(2), m.group(3).strip()
        ops = [a.strip() for a in args.split(',')]
        note = ''
        if op in ('stdu',) and ops and ops[0] == '1':
            his.clear()  # function prologue
        if op == 'lis' and len(ops) == 2:
            try:
                his[ops[0]] = int(ops[1], 0) << 16
            except ValueError:
                pass
        elif op in ('addi', 'addic', 'ori') and len(ops) == 3 and ops[1] in his:
            try:
                lo = int(ops[2], 0)
            except ValueError:
                lo = None
            if lo is not None:
                va = (his[ops[1]] + (lo & 0xffff if op == 'ori' else lo)) & 0xffffffff
                s = cstring(va)
                note = f'\t; ref=0x{va:x}' + (f' "{s}"' if s is not None else '')
            if ops[0] != ops[1]:
                pass
        elif op in ('lwz', 'lfs', 'lfd', 'ld') and len(ops) == 2:
            mm = re.match(r'(-?\d+)\((\d+)\)', ops[1])
            if mm and mm.group(2) in his:
                va = (his[mm.group(2)] + int(mm.group(1))) & 0xffffffff
                off = va_off(va)
                if off is not None:
                    if op == 'lfs':
                        note = f'\t; mem=0x{va:x} f32={struct.unpack(">f", data[off:off+4])[0]!r}'
                    elif op == 'lfd':
                        note = f'\t; mem=0x{va:x} f64={struct.unpack(">d", data[off:off+8])[0]!r}'
                    elif op == 'lwz':
                        note = f'\t; mem=0x{va:x} u32=0x{struct.unpack(">I", data[off:off+4])[0]:x}'
        # Any write to a tracked register (other than the lis itself) invalidates it.
        if ops and op != 'lis' and not op.startswith(('st', 'cmp', 'b', 'mt')) and ops[0] in his:
            if not (op in ('addi', 'addic', 'ori') and ops[0] == ops[1] and False):
                his.pop(ops[0], None)
        out.write(f'{addr}\t{op} {args}{note}\n')

main()
