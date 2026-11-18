#!/usr/bin/env python3
"""Read PS3 GameMonkey registration candidates; host matches are name-only."""

import argparse
import csv
from dataclasses import dataclass
from pathlib import Path
import re
import struct
import sys


@dataclass(frozen=True)
class Segment:
    offset: int
    address: int
    size: int
    memory_size: int
    flags: int


class Elf:
    def __init__(self, data):
        self.data = data
        if len(data) < 64 or data[:6] != b"\x7fELF\x02\x02":
            raise ValueError("Expected a big-endian ELF64 executable")
        if struct.unpack_from(">H", data, 18)[0] != 21:
            raise ValueError("Expected a PowerPC64 executable")
        offset = struct.unpack_from(">Q", data, 32)[0]
        size, count = struct.unpack_from(">HH", data, 54)
        if size < 56 or offset + size * count > len(data):
            raise ValueError("Invalid ELF program headers")
        self.segments = []
        for index in range(count):
            kind, flags, start, address, _, length, memory_size, _ = struct.unpack_from(
                ">IIQQQQQQ", data, offset + index * size
            )
            if kind == 1 and length:
                if start + length > len(data) or length > memory_size:
                    raise ValueError("Invalid ELF load segment")
                self.segments.append(Segment(start, address, length, memory_size, flags))

    def read(self, address, size):
        for segment in self.segments:
            relative = address - segment.address
            if 0 <= relative and relative + size <= segment.size:
                start = segment.offset + relative
                return self.data[start:start + size]
        return None

    def executable(self, address):
        return any(segment.flags & 1 and segment.address <= address < segment.address + segment.size
                   for segment in self.segments)

    def mapped(self, address):
        return any(segment.address <= address < segment.address + segment.memory_size
                   for segment in self.segments)

    def name(self, address):
        for segment in self.segments:
            relative = address - segment.address
            if 0 <= relative < segment.size:
                start = segment.offset + relative
                end = self.data.find(b"\0", start, min(start + 129, segment.offset + segment.size))
                if end < 0:
                    return None
                raw = self.data[start:end]
                if re.fullmatch(rb"[A-Za-z_][A-Za-z0-9_:]*", raw):
                    return raw.decode("ascii")
        return None


def registrations(elf, minimum_run=2):
    candidates = {}
    for segment in elf.segments:
        for relative in range((-segment.address) % 4, segment.size - 11, 4):
            address = segment.address + relative
            name_address, descriptor, flags = struct.unpack_from(
                ">III", elf.data, segment.offset + relative
            )
            name = elf.name(name_address)
            if not name:
                continue
            function = elf.read(descriptor, 8)
            if function is None:
                continue
            code, toc = struct.unpack(">II", function)
            if code % 4 or descriptor % 4 or not elf.executable(code) or not elf.mapped(toc):
                continue
            candidates[address] = (name, descriptor, code, flags)
    entries = []
    for address in sorted(candidates):
        if address - 12 in candidates:
            continue
        run = []
        current = address
        while current in candidates:
            name, descriptor, code, flags = candidates[current]
            run.append({
                "table_va": hex(address), "record_va": hex(current), "name": name,
                "descriptor_va": hex(descriptor), "code_va": hex(code), "flags": hex(flags),
            })
            current += 12
        if len(run) >= minimum_run:
            entries.extend(run)
    return entries


def host_bindings(source):
    matches = {}
    patterns = (
        r'RegisterLibraryFunction\(\s*"([^"]+)"\s*,\s*([A-Za-z_]\w*)',
        r'bindMethod\([^;{}]*?,\s*"([^"]+)"\s*,\s*([A-Za-z_]\w*)\s*\)',
        r'\{\s*"([^"]+)"\s*,\s*(gm_[A-Za-z_]\w*)\s*[,}]',
    )
    for pattern in patterns:
        for match in re.finditer(pattern, source):
            line = source.count("\n", 0, match.start()) + 1
            name, function = match.groups()
            matches.setdefault(name, set()).add(f"{function}:{line}")
    return matches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    parser.add_argument("--host", type=Path, default=Path(__file__).resolve().parents[1] / "src/gm_run.cpp")
    parser.add_argument("--name", help="Filter native names with a regular expression")
    parser.add_argument("--minimum-run", type=int, default=2,
                        help="Minimum number of adjacent 12-byte registration candidates (default: 2)")
    args = parser.parse_args()
    if args.minimum_run < 1:
        parser.error("--minimum-run must be positive")
    try:
        entries = registrations(Elf(args.elf.read_bytes()), args.minimum_run)
        hosts = host_bindings(args.host.read_text())
        selected = re.compile(args.name) if args.name else None
    except (OSError, ValueError, re.error) as error:
        parser.error(str(error))
    writer = csv.DictWriter(sys.stdout, fieldnames=(
        "table_va", "record_va", "name", "descriptor_va", "code_va", "flags", "host_candidates"
    ))
    writer.writeheader()
    for entry in entries:
        if selected and not selected.search(entry["name"]):
            continue
        writer.writerow(dict(entry, host_candidates=";".join(sorted(hosts.get(entry["name"], ())))))
    print(f"{len(entries)} candidates in {len({entry['table_va'] for entry in entries})} contiguous runs. "
          "Names are conservative; singleton registrations may be excluded. "
          "Host cross-references are lexical, include test bindings, and do not prove API coverage or semantic parity.",
          file=sys.stderr)


if __name__ == "__main__":
    main()
