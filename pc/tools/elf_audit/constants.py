#!/usr/bin/env python3
"""Recover script-visible values that the PS3 EBOOT stores through the table/global setters.

Uses the annotated disassembly from disasm.py. A straight-line simulation tracks integer
registers (li/lis/ori/addi/addic/mov), float registers (lfs/lfd with resolved memory,
fmr), and 4-byte stack slots (stw/stfs). At each call to a setter taking (r5=name,
r6=&gmVariable) the stacked {type, value} is decoded. Literal string allocation
and the native string-variable constructors replace previously stacked values.
"""
import json, re, struct, sys

ANN, OUT = sys.argv[1:3]
SETTERS = set(sys.argv[3].split(',')) if len(sys.argv) > 3 else {'f2670', 'f25e0'}
INS = re.compile(r'^([0-9a-f]+)\t(\S+) ?([^\t]*)(?:\t; (.*))?$')
ref_re = re.compile(r'ref=0x([0-9a-f]+)(?: "(.*)")?')
mem_re = re.compile(r'mem=0x[0-9a-f]+ (f32|f64|u32)=(\S+)')

def parse_int(x):
    try: return int(x, 0)
    except ValueError: return None

out = []
regs, fregs, stack, spills = {}, {}, {}, {}
for line in open(ANN):
    m = INS.match(line.rstrip('\n'))
    if not m: continue
    addr, op, args, note = m.group(1), m.group(2), m.group(3), m.group(4) or ''
    ops = [a.strip() for a in args.split(',')] if args else []
    if op == 'stdu' and ops[:1] == ['1']:
        regs, fregs, stack, spills = {}, {}, {}, {}
        continue
    r = ref_re.search(note)
    if op == 'li' and len(ops) == 2:
        regs[ops[0]] = ('int', parse_int(ops[1]))
    elif op == 'lis' and len(ops) == 2:
        v = parse_int(ops[1]); regs[ops[0]] = ('int', (v << 16) if v is not None else None)
    elif op in ('addi', 'addic', 'ori') and len(ops) == 3:
        if r:
            regs[ops[0]] = ('str', r.group(2)) if r.group(2) is not None else ('addr', int(r.group(1), 16))
        elif ops[1] == '1':
            regs[ops[0]] = ('sp', parse_int(ops[2]))
        elif op == 'ori' and ops[2] == '0' and ops[1] in regs:
            regs[ops[0]] = regs[ops[1]]
        elif ops[1] in regs and regs[ops[1]][0] == 'int' and regs[ops[1]][1] is not None and parse_int(ops[2]) is not None:
            lo = parse_int(ops[2]); lo = lo & 0xffff if op == 'ori' else lo
            regs[ops[0]] = ('int', (regs[ops[1]][1] + lo) & 0xffffffff if op != 'ori' else regs[ops[1]][1] | lo)
        else:
            regs.pop(ops[0], None)
    elif op == 'clrldi' and len(ops) == 3 and ops[2] == '32':
        value = regs.get(ops[1])
        if value and value[0] == 'int' and value[1] is not None:
            regs[ops[0]] = ('int', value[1] & 0xffffffff)
        elif value:
            regs[ops[0]] = value
        else:
            regs.pop(ops[0], None)
    elif op in ('lfs', 'lfd') and ops:
        mm = mem_re.search(note)
        if mm: fregs[ops[0]] = float(mm.group(2))
        elif m2 := re.match(r'(-?\d+)\(1\)', ops[1]):
            fregs[ops[0]] = stack.get(int(m2.group(1)), (None, None))[1] if stack.get(int(m2.group(1)), (None,))[0] == 'f' else None
        else: fregs.pop(ops[0], None)
    elif op == 'fmr' and len(ops) == 2:
        fregs[ops[0]] = fregs.get(ops[1])
    elif op in ('fneg',) and len(ops) == 2 and fregs.get(ops[1]) is not None:
        fregs[ops[0]] = -fregs[ops[1]]
    elif op == 'std' and len(ops) == 2 and (m2 := re.match(r'(-?\d+)\(1\)', ops[1])):
        spills[int(m2.group(1))] = regs.get(ops[0])
    elif op == 'ld' and len(ops) == 2 and (m2 := re.match(r'(-?\d+)\(1\)', ops[1])):
        v = spills.get(int(m2.group(1)))
        if v is None: regs.pop(ops[0], None)
        else: regs[ops[0]] = v
    elif op in ('stw', 'stfs') and len(ops) == 2:
        m2 = re.match(r'(-?\d+)\(1\)', ops[1])
        if m2:
            o = int(m2.group(1))
            if op == 'stw': stack[o] = ('r', regs.get(ops[0]))
            else: stack[o] = ('f', fregs.get(ops[0]))
    elif op == 'bl':
        target = ops[0].split()[0][2:] if ops else ''
        returned_string = None
        if target in ('e06b4', 'e0804'):
            literal = regs.get('4')
            if literal and literal[0] == 'str':
                returned_string = literal
        elif target in ('319fa0', '319fb0'):
            var = regs.get('3')
            if var and var[0] == 'sp' and var[1] is not None:
                stack[var[1]] = ('r', ('int', 37))
                stack[var[1] + 4] = ('r', regs.get('4'))
        if target in SETTERS:
            name = regs.get('5'); var = regs.get('6')
            rec = {'site': addr, 'setter': target, 'table': regs.get('4') and str(regs.get('4')),
                   'name': name[1] if name and name[0] == 'str' else None}
            if var and var[0] == 'sp' and var[1] is not None:
                t = stack.get(var[1]); v = stack.get(var[1] + 4)
                rec['type'] = t[1][1] if t and t[0] == 'r' and t[1] and t[1][0] == 'int' else None
                if v and v[0] == 'f': rec['value'] = v[1]; rec['kind'] = 'float-slot'
                elif v and v[1]:
                    rec['value'] = v[1][1]; rec['kind'] = v[1][0]
            if rec.get('type') == 2 and rec.get('kind') in ('int', 'addr') and isinstance(rec.get('value'), int):
                rec['value'] = struct.unpack('>f', struct.pack('>I', rec['value'] & 0xffffffff))[0]
                rec['kind'] = 'float-bits'
            if rec.get('type') == 1 and isinstance(rec.get('value'), int) and rec['value'] >= 0x80000000:
                rec['value'] -= 1 << 32
            out.append(rec)
        # volatile registers are clobbered by calls
        for k in [str(i) for i in range(0, 13)]: regs.pop(k, None)
        for k in [str(i) for i in range(0, 14)]: fregs.pop(k, None)
        if returned_string is not None:
            regs['3'] = returned_string
    elif ops and not op.startswith(('st', 'cmp', 'b', 'mt', 'fcmp')):
        (fregs if op.startswith('f') else regs).pop(ops[0], None)

json.dump(out, open(OUT, 'w'), indent=1)
print(len(out), 'setter calls,', sum(1 for o in out if o.get('name')), 'named,',
      sum(1 for o in out if o.get('value') is not None), 'with values')
