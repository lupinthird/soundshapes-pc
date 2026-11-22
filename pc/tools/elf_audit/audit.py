#!/usr/bin/env python3
"""Join the PS3 EBOOT GameMonkey API inventory with the PC host and retail script usage.

Inputs (see run_audit.sh):
  elf_tables.json  - gmFunctionEntry tables (bindings.py)
  elf_consts.json  - values stored through the global/table setters (constants.py)
  host_api.json    - `gm_run --dump-api` output: globals registered before scripts run
  gm_run.cpp       - host source, for method bindings and stub detection
  script dirs      - extracted base/patch PSARC contents

Outputs (to OUTDIR): elf_api.json, host_bindings.json, script_usage.json, diff.json, diff.md
"""
import collections, json, os, re, sys

ELF_TABLES, ELF_CONSTS, HOST_API, HOST_SRC, OUTDIR = sys.argv[1:6]
SCRIPT_DIRS = sys.argv[6:]

# Global objects whose methods come from a registered type (script name -> ELF type).
INSTANCE_TYPES = {
    'GameSystem': 'GAMESYSTEM', 'Video': 'VIDEO', 'Audio': 'AUDIO', 'Input': 'INPUT', 'Physics': 'PHYSICS',
    'EntityManager': 'ENTITYMANAGER', 'ColourManager': 'COLOURMANAGER', 'Logger': 'LOGGER',
    'AIHelper': 'AIHELPER',
    'GameMonkeyScript': 'GAMEMONKEYSCRIPTMODULE', 'ParticleManager': 'PARTICLEMANAGER',
    'AnimationModule': 'ANIMATIONMODULE', 'MainSequencer': 'SEQUENCER',
}

# Unnamed ELF tables, labelled from their member names and registering code.
UNNAMED_HINTS = [
    ('setAsPauseProcess', 'PROCESS(script-process natives)'),
    ('getNoteWithPositionAndOffset', 'SEQUENCE/NOTE natives'),
    ('cppRebirth', 'ENTITY(lifecycle natives)'),
    ('redrawSauceBase', 'ENTITYBASE natives'),
    ('getGroundCountOnScreen', 'GAMEPROCESS natives'),
    ('getSampleInfo', 'INSTRUMENT'),
    ('getRightNormal', 'REALPOINT(vector methods)'),
    ('ReverseFind', 'GM_STRING type library'),
]

# Host receivers: the enclosing gm_run.cpp function that binds a method table -> ELF types it implements.
# A host method only counts as present for the ELF types mapped to the function that binds it.
_ITERATORS = ['gm_collidingShapeList', 'gm_jointsOnMe', 'gm_emptyIterator', 'gm_getAllEntities',
              'gm_collidingEntities', 'gm_audioAllVoices', 'raycastQuery']
_PROCESS = ['installProcessMethods', 'ensureGroundProcess', 'startProcess']
# Entity behaviors also receive the process methods (installProcessMethods on each behavior).
_ENTITY = ['bindEntityShell', 'installEntityBehaviorMethods'] + _PROCESS
HOST_RECEIVERS = {
    'PHYSICSBODY': ['makeBody', 'contactGroundBody'],
    'MULTIBODYPHYSICSDATA': ['bindPhysics'],
    'VMDRAWLIST': ['bindDrawSurface'], 'VIDEODRAWBUFFER': ['bindDrawSurface'],
    'ENTITY': _ENTITY, 'ENTITYBASE natives': _ENTITY, 'ENTITY(lifecycle natives)': _ENTITY,
    'PROCESS': _PROCESS, 'PROCESS(script-process natives)': _PROCESS, 'GAMEPROCESS natives': _PROCESS,
    # The host installs the PS3's unnamed sequence/note natives on process tables.
    'SEQUENCE/NOTE natives': _PROCESS,
    'ANIMATION': ['bindHostAnimMethods'],
    'SAVEREQUEST': ['saveTicket'],
    'FILE': ['nativeFileType'],
    'PHYSICSJOINT': ['gm_createJoint'],
    'PHYSICSSHAPECOLLECTIONDEF': ['gm_shapeDef', 'ensureGlobalShapeDef'],
    'PHYSICSSHAPE': ['pushBodyShapeById'],
    'REALPOINT': ['makeVec'], 'REALPOINT(vector methods)': ['makeVec'],
    'GM_STRING type library': ['gmBindStringLib'],
    'PULSEPERC': ['gm_pulsePerc'], 'LFO': ['makeLfo'], 'ENVELOPE': ['gm_envelope'], 'ALARM': ['gm_alarm'],
    'RANDOM': ['gm_randomObject'],
    'COLLISIONINFO': ['gm_getCollisionInfo'], 'SHAPECOLLISIONINFO': ['gm_shapeCollisionInfo'],
    'ENTITYBASE::MIXERPARAMS': ['bindMixerChannel'], 'ENTITYBASE::TELESCOPE': ['gm_addTelescope'],
    'MATRIX4': ['gm_createMatrix'], 'COLOUR': ['makeColour'],
    'VMSHAPE': ['bindVideoShapeMethods', 'gm_dlBeginShape'],
    'INSTRUMENT': ['gm_instrument'], 'TEXTURE': ['ensureLoadingTexture', 'gm_getTexture'],
    'SEQUENCERACTION': ['bindSeqAction'],
    'SEQUENCERTRIGGER': ['makeSeqTrigger'],
    'Video': ['ensureVideoLibrary'],
}
for _t in ('SEQUENCER', 'SEQUENCERTRIGGER', 'INT', 'REAL', 'ENTITY', 'PROCESS', 'PHYSICSJOINT'):
    HOST_RECEIVERS[_t + 'LISTREFCONTAINER'] = _ITERATORS
HOST_RECEIVERS['SEQUENCERTRIGGERLISTREFCONTAINER'] = _ITERATORS + ['gm_seqGetAllTriggers']
# Binding sites that are test fixtures rather than API.
HOST_RECEIVER_IGNORE = {'runHostSelfTests'}


def load(path):
    with open(path) as f:
        return json.load(f)


# ---------------------------------------------------------------- ELF side
tables = load(ELF_TABLES)
consts = load(ELF_CONSTS)
elf_types = collections.OrderedDict()   # type -> {method: code}
elf_globals = collections.OrderedDict()  # global function -> {code, table}
for t in tables:
    names = [e['name'] for e in t['entries']]
    near = [s for r in t['registered_by'] for s in r['nearby_strings'] if s.isupper() or '::' in s]
    counts = [c for r in t['registered_by'] for c in r['li']]
    is_global_lib = any(c[0] == '5' and c[1] == len(names) for c in counts) and not near
    if not t['registered_by'] or (len(names) == 1 and names[0] in {'dearchiver_lookupCacheLock', 'UNKNOWN', 'OggS', 'data', 'Error'}):
        continue
    if is_global_lib:
        for e in t['entries']:
            elf_globals[e['name']] = {'code': e['code'], 'table': t['va']}
        continue
    tname = near[0] if near else None
    if not tname:
        for hint, label in UNNAMED_HINTS:
            if hint in names:
                tname = label
    tname = tname or f'UNNAMED@{t["va"]}'
    if len(names) == 1 and names[0] == tname:
        # constructor registered as a global function of the same name
        elf_globals[names[0]] = {'code': t['entries'][0]['code'], 'table': t['va'], 'constructor': True}
        continue
    bucket = elf_types.setdefault(tname, {})
    for e in t['entries']:
        if e['name'] == tname:
            elf_globals[e['name']] = {'code': e['code'], 'table': t['va'], 'constructor': True}
        else:
            bucket[e['name']] = e['code']

elf_values = {}
for c in consts:
    n = c.get('name')
    value_type = {1: 'int', 2: 'float'}.get(c.get('type'))
    if c.get('type') == 37 and c.get('kind') == 'str':
        value_type = 'string'
    if not n or value_type is None:
        continue
    # Only global registrations: upper-case identifiers or known global scalars.
    if not (n[0].isupper() or n in ('true', 'false')):
        continue
    elf_values.setdefault(n, {'type': value_type, 'value': c.get('value'), 'site': c['site']})

# ---------------------------------------------------------------- host side
src = open(HOST_SRC).read()
host_api = load(HOST_API)
bodies = {}
for m in re.finditer(r'int GM_CDECL (\w+)\(gmThread\*[^)]*\)\s*\{', src):
    i, depth = m.end(), 1
    while depth and i < len(src):
        depth += {'{': 1, '}': -1}.get(src[i], 0)
        i += 1
    bodies[m.group(1)] = src[m.end():i - 1]


def is_stub(fn):
    body = bodies.get(fn)
    if body is None:
        return False
    flat = re.sub(r'\s+', ' ', body).strip()
    if 'Param' in flat or '->Set(' in flat or 'Get(' in flat or len(flat) > 140:
        return False
    return bool(re.fullmatch(r'(\w+->Push(Null|Int\(-?\d+\)|Float\([-\d.f]+\))\(?\)?; )?return GM_OK;', flat))


# Enclosing top-level function for each source line (definitions start at column 0 and end with '{').
_line_owner, _cur = [], None
for _ln in src.split('\n'):
    _d = re.match(r'^[A-Za-z][^;]*?\b(\w+)\(.*\)\s*(?:const\s*)?\{\s*$', _ln)
    if _d:
        _cur = _d.group(1)
    _line_owner.append(_cur)

host_methods = collections.defaultdict(set)  # name -> functions
host_receivers = collections.defaultdict(lambda: collections.defaultdict(set))  # receiver -> name -> functions
for m in re.finditer(r'(?:bindMethod|installMethod|bindVideoFn|RegisterTypeLibraryFunction)\([^;]*?"([A-Za-z_]\w*)",\s*(\w+)', src):
    receiver = _line_owner[src.count('\n', 0, m.start(1))]
    if receiver in HOST_RECEIVER_IGNORE:
        continue
    host_methods[m.group(1)].add(m.group(2))
    host_receivers[receiver][m.group(1)].add(m.group(2))
# The screen-extent methods are installed from an array, not literal bindMethod calls.
extent_block = re.search(r'void installExtentGetters\([^)]*\)\s*\{(.*?)\n\}', src, re.S)
if extent_block:
    getters = re.search(r'const char\* getters\[\]\s*=\s*\{([^}]*)\}', extent_block.group(1))
    if getters:
        for name in re.findall(r'"(\w+)"', getters.group(1)):
            for receiver, fn in (('bindEntityShell', 'gm_entityExtentShell'),
                                 ('installEntityBehaviorMethods', 'gm_extent')):
                if re.search(r'\binstallExtentGetters\(machine,\s*\w+,\s*' + fn + r'\)', src):
                    host_methods[name].add(fn)
                    host_receivers[receiver][name].add(fn)
if re.search(r'\bgmBindStringLib\s*\(&machine\)', src):
    string_lib = os.path.join(os.path.dirname(HOST_SRC), '../../gamemonkeyengine_win/gmsrc/src/binds/gmStringLib.cpp')
    with open(string_lib) as f:
        string_source = f.read()
    string_table = string_source.split('static gmFunctionEntry s_stringLib[]', 1)[1].split('};', 1)[0]
    for name, fn in re.findall(r'\{"(\w+)",\s*(\w+)\}', string_table):
        host_methods[name].add(fn)
        host_receivers['gmBindStringLib'][name].add(fn)
_mapped = {r for rs in HOST_RECEIVERS.values() for r in rs}
unmapped_receivers = sorted(r for r in host_receivers if r not in _mapped)
host_lib = collections.defaultdict(set)
for m in re.finditer(r'RegisterLibraryFunction\("(\w+)",\s*(\w+)(?:,\s*"(\w+)")?', src):
    host_lib[(m.group(3) or '', m.group(1))].add(m.group(2))

host_globals = {k: v for k, v in host_api.items()}

# ---------------------------------------------------------------- script usage
method_use = collections.Counter()
global_use = collections.Counter()
ident_use = collections.Counter()
defined = set()
files_by_name = collections.defaultdict(set)
for root_dir in SCRIPT_DIRS:
    for root, _dirs, files in os.walk(root_dir):
        for fn in files:
            if not fn.endswith('.gm'):
                continue
            path = os.path.join(root, fn)
            rel = os.path.relpath(path, root_dir)
            text = open(path, encoding='latin-1').read()
            text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
            text = re.sub(r'//[^\n]*', ' ', text)
            text = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
            for m in re.finditer(r'(?:\.|->)\s*([A-Za-z_]\w*)\s*\(', text):
                method_use[m.group(1)] += 1
                files_by_name[m.group(1)].add(rel)
            for m in re.finditer(r'(?<![\w.>])([A-Za-z_]\w*)\s*\(', text):
                global_use[m.group(1)] += 1
                files_by_name[m.group(1)].add(rel)
            for m in re.finditer(r'(?<![\w.>])([A-Z][A-Z0-9_]{2,})\b', text):
                ident_use[m.group(1)] += 1
                files_by_name[m.group(1)].add(rel)
            for m in re.finditer(r'(?:global\s+|^\s*|\.)\s*([A-Za-z_]\w*)\s*=\s*function', text, flags=re.M):
                defined.add(m.group(1))
            for m in re.finditer(r'global\s+([A-Za-z_]\w*)\s*=', text):
                defined.add(m.group(1))

# ---------------------------------------------------------------- diff
rows = []


def add(kind, owner, name, status, uses, detail=''):
    rows.append({'kind': kind, 'owner': owner, 'name': name, 'status': status, 'script_uses': uses,
                 'script_defined': name in defined, 'files': sorted(files_by_name.get(name, []))[:5],
                 'detail': detail})


for tname, methods in elf_types.items():
    instance = next((k for k, v in INSTANCE_TYPES.items() if v == tname), None)
    receivers = HOST_RECEIVERS.get(instance or tname)
    for name, code in methods.items():
        fns = set()
        for r in receivers or ():
            fns |= host_receivers.get(r, {}).get(name, set())
        if instance:
            member = host_globals.get(instance, {}).get('members', {}).get(name)
            if member:
                fns |= host_lib.get((instance, name), set()) or {'<registered>'}
        if not fns and tname.startswith('UNNAMED@') and name in host_methods:
            status = 'unresolved'  # unidentified ELF table; the name is bound on some host receiver
        elif not fns:
            status = 'missing-other-receiver' if name in host_methods else 'missing'
        elif all(is_stub(f) for f in fns if f.startswith('gm_')) and any(f.startswith('gm_') for f in fns):
            status = 'stub'
        else:
            status = 'present'
        add('method', instance or tname, name, status, method_use.get(name, 0), f'elf={code}')

for name, info in elf_globals.items():
    h = host_globals.get(name)
    fns = host_lib.get(('', name), set())
    if not h:
        status = 'missing'
    elif fns and all(is_stub(f) for f in fns):
        status = 'stub'
    else:
        status = 'present'
    add('constructor' if info.get('constructor') else 'function', '', name, status, global_use.get(name, 0),
        f'elf={info["code"]}')

for name, v in elf_values.items():
    h = host_globals.get(name)
    if not h:
        status = 'missing'
        detail = f'elf={v["value"]!r}' if v['value'] is not None else 'elf value not recovered'
    else:
        hv = h.get('value')
        ev = v['value']
        detail = f'elf={ev!r} host={hv!r}'
        if ev is None:
            status = 'present-elf-value-unknown'
        elif v['type'] == 'int':
            # Integers compare exactly as 32-bit patterns (GM ints are 32-bit; -1 == 0xffffffff).
            # A host float only matches if it is integral; the type difference is still reported.
            hi = hv if isinstance(hv, int) else int(hv) if isinstance(hv, float) and hv.is_integer() else None
            same = hi is not None and (hi & 0xffffffff) == (ev & 0xffffffff)
            status = 'present' if same else 'value-mismatch'
            if same and isinstance(hv, float):
                detail += ' (host registers a float)'
        elif v['type'] == 'string':
            status = 'present' if isinstance(hv, str) and hv == ev else 'value-mismatch'
        else:
            # ELF floats are float32 literals: allow float32 rounding only.
            same = isinstance(hv, (int, float)) and abs(hv - ev) <= 1e-6 * max(1.0, abs(ev))
            status = 'present' if same else 'value-mismatch'
    add('constant', '', name, status, ident_use.get(name, 0) + global_use.get(name, 0), detail)


# Host-only globals that the ELF never registers (possible inventions or script-provided names).
elf_names = set(elf_globals) | set(elf_values) | set(INSTANCE_TYPES)
host_only = sorted(k for k in host_globals if k not in elf_names and not k.startswith('__'))

os.makedirs(OUTDIR, exist_ok=True)
json.dump({'types': elf_types, 'globals': elf_globals, 'values': elf_values},
          open(os.path.join(OUTDIR, 'elf_api.json'), 'w'), indent=1, sort_keys=True)
json.dump({'methods': {k: sorted(v) for k, v in host_methods.items()},
           'receivers': {r: {k: sorted(v) for k, v in ms.items()} for r, ms in host_receivers.items()},
           'unmapped_receivers': unmapped_receivers,
           'library': {f'{k[0]}.{k[1]}' if k[0] else k[1]: sorted(v) for k, v in host_lib.items()},
           'stubs': sorted(f for f in bodies if is_stub(f))},
          open(os.path.join(OUTDIR, 'host_bindings.json'), 'w'), indent=1, sort_keys=True)
json.dump({'methods': method_use, 'globals': global_use, 'identifiers': ident_use, 'defined': sorted(defined)},
          open(os.path.join(OUTDIR, 'script_usage.json'), 'w'), indent=1, sort_keys=True)
json.dump({'rows': rows, 'host_only_globals': host_only}, open(os.path.join(OUTDIR, 'diff.json'), 'w'), indent=1)

summary = collections.Counter((r['kind'], r['status']) for r in rows)
used = collections.Counter((r['kind'], r['status']) for r in rows if r['script_uses'] and not r['script_defined'])
with open(os.path.join(OUTDIR, 'diff.md'), 'w') as out:
    out.write('# PS3 EBOOT vs PC host API diff (generated by pc/tools/elf_audit)\n\n')
    out.write('| kind | status | total | used by retail scripts |\n|---|---|---|---|\n')
    for k in sorted(summary):
        out.write(f'| {k[0]} | {k[1]} | {summary[k]} | {used.get(k, 0)} |\n')
    out.write('\nThis report lists only rows that need attention; `present` rows are omitted, and unreferenced '
              'gaps are names only. The complete inventory, every row, is in `diff.json`.\n')
    out.write('\nMethods are matched per receiver: the host function that binds them must map to the ELF type '
              '(`HOST_RECEIVERS` in audit.py). `missing-other-receiver` means the name is bound only on other '
              'receivers; `unresolved` means an unidentified ELF table whose name the host binds somewhere. ELF types without any host receiver: '
              + ', '.join(f'`{t}`' for t in sorted(elf_types) if t not in HOST_RECEIVERS and not any(v == t for v in INSTANCE_TYPES.values())) + '.\n')
    if unmapped_receivers:
        out.write('\nUnmapped host receivers (their methods match no ELF type): '
                  + ', '.join(f'`{r}`' for r in unmapped_receivers) + '\n')
    for status in ('value-mismatch', 'missing', 'stub', 'missing-other-receiver', 'unresolved', 'present-elf-value-unknown'):
        sel = sorted((r for r in rows if r['status'] == status and r['script_uses'] and not r['script_defined']),
                     key=lambda r: -r['script_uses'])
        out.write(f'\n## {status} (script-referenced, {len(sel)})\n\n| kind | owner | name | uses | detail | example files |\n|---|---|---|---|---|---|\n')
        for r in sel:
            out.write(f"| {r['kind']} | {r['owner']} | `{r['name']}` | {r['script_uses']} | {r['detail']} | {', '.join(r['files'][:3])} |\n")
    for status in ('missing', 'stub'):
        sel = sorted(r['owner'] + '.' + r['name'] if r['owner'] else r['name'] for r in rows
                     if r['status'] == status and not (r['script_uses'] and not r['script_defined']))
        out.write(f'\n## {status} (not referenced by retail scripts, {len(sel)})\n\n')
        out.write(', '.join(f'`{s}`' for s in sel) + '\n')
    out.write(f'\n## Host-only globals ({len(host_only)})\n\n' + ', '.join(f'`{s}`' for s in host_only) + '\n')
print({f'{k[0]}/{k[1]}': v for k, v in sorted(summary.items())})
print('script-used:', {f'{k[0]}/{k[1]}': v for k, v in sorted(used.items())})
