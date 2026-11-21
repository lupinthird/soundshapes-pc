#!/usr/bin/env python3
"""Extract GameMonkey gmFunctionEntry tables from the PS3 EBOOT.elf.

Entries are big-endian {u32 name, u32 opd, u32 userdata}. The OPD (function descriptor)
holds {u32 code, u32 toc}. Contiguous runs of valid entries form one registration table.
The registering code is located through the annotated disassembly (disasm.py output),
which names the library/type by the nearby string reference.
"""
import json, re, struct, sys, collections

ELF, ANN, OUT = sys.argv[1:4]
data = open(ELF, 'rb').read()
IDENT = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*$')

def segs():
    phoff = struct.unpack('>Q', data[0x20:0x28])[0]
    phentsize, phnum = struct.unpack('>HH', data[0x36:0x3a])
    out = []
    for i in range(phnum):
        p = data[phoff + i * phentsize: phoff + i * phentsize + 40]
        t, f, off, va, _pa, sz = struct.unpack('>IIQQQQ', p)
        if t == 1 and sz:
            out.append((va, off, sz, f))
    return out
SEGS = segs()
def off(va):
    for v, o, s, _f in SEGS:
        if v <= va < v + s: return o + va - v
def is_code(va):
    return any(v <= va < v + s and f & 1 for v, o, s, f in SEGS)
def cstr(va):
    o = off(va)
    if o is None: return None
    e = data.find(b'\0', o, o + 128)
    if e <= o: return None
    try: s = data[o:e].decode('ascii')
    except UnicodeDecodeError: return None
    return s if IDENT.match(s) else None
def u32(va):
    o = off(va); return struct.unpack('>I', data[o:o + 4])[0] if o is not None else None

def entry(va):
    o = off(va)
    if o is None or o + 12 > len(data): return None
    n, fd, ud = struct.unpack('>III', data[o:o + 12])
    name = cstr(n)
    if not name: return None
    code = u32(fd) if fd else None
    if fd and (code is None or not is_code(code)): return None
    return {'name': name, 'opd': fd, 'code': code, 'userdata': ud}

# Map code addresses that reference table starts, and collect string refs in the same function.
refs = collections.defaultdict(list)
func_strings = {}
lines = open(ANN).read().splitlines()
func_start = 0
ref_re = re.compile(r'ref=0x([0-9a-f]+)(?: "(.*)")?$')
string_by_func = collections.defaultdict(list)
for i, l in enumerate(lines):
    parts = l.split('\t', 1)
    if len(parts) < 2: continue
    a, ins = parts
    if ins.startswith('stdu 1,'): func_start = int(a, 16)
    m = ref_re.search(l)
    if m:
        va = int(m.group(1), 16)
        refs[va].append((int(a, 16), func_start, i))
        if m.group(2) is not None: string_by_func[func_start].append((i, m.group(2)))

# Data segment(s) scan.
tables = []
for v, o, s, f in SEGS:
    if f & 1: continue
    va = v
    while va + 12 <= v + s:
        e = entry(va)
        if not e or not e['opd']:
            va += 4; continue
        start, items = va, []
        while True:
            e = entry(va)
            if not e or not e['opd']: break
            items.append(e); va += 12
            if va in refs: break
        if len(items) >= 1:
            tables.append({'va': start, 'entries': items})

for t in tables:
    t['registered_by'] = []
    for code, fn, idx in refs.get(t['va'], []):
        near = [s for j, s in string_by_func[fn] if abs(j - idx) <= 12]
        counts = []
        for k in range(max(0, idx - 10), min(len(lines), idx + 10)):
            mm = re.search(r'\tli (\d+), (\d+)$', lines[k])
            if mm: counts.append((mm.group(1), int(mm.group(2))))
        t['registered_by'].append({'code': hex(code), 'func': hex(fn), 'nearby_strings': near, 'li': counts})
    t['va'] = hex(t['va'])
    for e in t['entries']:
        e['opd'] = hex(e['opd']); e['code'] = hex(e['code']); e['userdata'] = hex(e['userdata'])

json.dump(tables, open(OUT, 'w'), indent=1)
print(len(tables), 'tables,', sum(len(t['entries']) for t in tables), 'entries,',
      sum(1 for t in tables if t['registered_by']), 'with code refs')
