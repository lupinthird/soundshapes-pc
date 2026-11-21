#!/usr/bin/env python3
"""Resolve floating-point literal loads in the annotated EBOOT disassembly.

Tracks base registers built with `lis`/`addi`/`addic`/`ori` and TOC entries loaded
with `lwz rX, off(r2)`, then resolves `lfs`/`lfd` from those bases.
Usage: floats.py EBOOT.elf eboot.ann OUT.json
Output maps each resolved instruction address to {op, addr, value}.
"""
import json, re, struct, sys

ELF, ANN, OUT = sys.argv[1:4]
data = open(ELF, 'rb').read()
BASE = 0x10000  # VA = file offset + 0x10000 for both PT_LOAD segments
TOC = 0x424798


def u32(va):
    o = va - BASE
    return struct.unpack('>I', data[o:o + 4])[0] if 0 <= o < len(data) - 4 else None


def f32(va):
    o = va - BASE
    return struct.unpack('>f', data[o:o + 4])[0] if 0 <= o < len(data) - 4 else None


def f64(va):
    o = va - BASE
    return struct.unpack('>d', data[o:o + 8])[0] if 0 <= o < len(data) - 8 else None


ins = re.compile(r'^([0-9a-f]+)\s+(\S+)\s*([^;]*)')
regs = {}
out = {}
for line in open(ANN):
    m = ins.match(line)
    if not m:
        continue
    addr, op, args = m.group(1), m.group(2), [a.strip() for a in m.group(3).split(',')]
    if op in ('blr', 'bctr') or op.startswith('bl'):
        regs.clear()
        continue
    try:
        if op == 'lis':
            regs[args[0]] = (int(args[1], 0) << 16) & 0xffffffff
        elif op in ('addi', 'addic') and args[1] in regs:
            regs[args[0]] = (regs[args[1]] + int(args[2], 0)) & 0xffffffff
        elif op == 'ori' and args[1] in regs:
            regs[args[0]] = regs[args[1]] | int(args[2], 0)
        elif op in ('lwz', 'ld') and args[1].endswith('(2)'):
            off = int(args[1][:-3], 0)
            v = u32(TOC + off + (4 if op == 'ld' else 0))
            if v is not None:
                regs[args[0]] = v
            else:
                regs.pop(args[0], None)
        elif op in ('lfs', 'lfd', 'lfsx'):
            mm = re.match(r'(-?\d+)\((\d+)\)', args[1]) if len(args) > 1 else None
            if mm:
                base = 0x424798 if mm.group(2) == '2' else regs.get(mm.group(2))
                if base is not None:
                    va = (base + int(mm.group(1))) & 0xffffffff
                    val = f32(va) if op == 'lfs' else f64(va)
                    if val is not None:
                        out[addr] = {'op': op, 'addr': hex(va), 'value': val}
        elif args and args[0].isdigit() and not op.startswith(('st', 'cmp', 'b', 'lf', 'stf', 'fm', 'fa', 'fs', 'fd', 'fc', 'fn', 'fr')):
            regs.pop(args[0], None)
    except (ValueError, IndexError):
        regs.pop(args[0] if args else '', None)

json.dump(out, open(OUT, 'w'))
print(len(out), 'resolved float loads')
