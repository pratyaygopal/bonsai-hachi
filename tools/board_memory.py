#!/usr/bin/env python3
"""Build/install/verify a KV260 boot-time reservation using its existing FIT.

Run on the board with dtc/fdtget/fdtput installed. Build is unprivileged; install,
rollback, and verify need root. This tool never reboots automatically.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    return subprocess.check_output([str(a) for a in args], text=True).strip()


def cells(path, node, prop):
    return [int(v, 16) for v in run('fdtget', '-t', 'x', path, node, prop).split()]


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') else hashlib.sha256(f.read()).hexdigest()


def split64(value):
    return [value >> 32, value & 0xffffffff]


def build(args, cfg):
    args.output.mkdir(parents=True, exist_ok=True)
    dt_name = run('fdtget', '-t', 's', args.fit, '/configurations/' + cfg['fit_config'], 'fdt')
    source = args.output / 'base.dtb'
    data = run('fdtget', '-t', 'bx', args.fit, '/images/' + dt_name, 'data')
    source.write_bytes(bytes(int(v, 16) for v in data.split()))
    # This transformation is specifically for the observed two-cell K26 map.
    if cells(source, '/', '#address-cells') != [2] or cells(source, '/', '#size-cells') != [2]:
        raise ValueError('Unexpected root address cell widths')
    if cells(source, '/reserved-memory', '#address-cells') != [2] or cells(source, '/reserved-memory', '#size-cells') != [2]:
        raise ValueError('Unexpected reserved-memory cell widths')
    if cells(source, '/memory@0', 'reg') != [0, 0, 0, 0x80000000, 8, 0, 0, 0x80000000]:
        raise ValueError('Unexpected physical DDR map')
    base, size = cfg['ddr_base'], cfg['ddr_bytes']
    if (base, size) != (0x800000000, 0x80000000):
        raise ValueError('Only the audited upper 2 GiB K26 reservation is supported')
    node = '/reserved-memory/' + cfg['reserved_node']
    children = run('fdtget', '-l', source, '/reserved-memory').splitlines()
    if cfg['reserved_node'] in children:
        raise ValueError('Base DT already contains a BitNet reservation')
    for child in children:
        values = cells(source, '/reserved-memory/' + child, 'reg')
        if len(values) % 4:
            raise ValueError('Unsupported existing reservation')
        for i in range(0, len(values), 4):
            start = (values[i] << 32) | values[i+1]
            end = start + (values[i+2] << 32) + values[i+3]
            if start < base + size and base < end:
                raise ValueError('Accelerator region overlaps an existing reservation')
    result = args.output / 'user-override.dtb'
    shutil.copyfile(source, result)
    run('fdtput', '-c', result, node)
    encoded = split64(base) + split64(size)
    run('fdtput', '-t', 'x', result, node, 'reg', *(f'{x:x}' for x in encoded))
    run('fdtput', result, node, 'no-map')
    if cells(result, node, 'reg') != encoded or set(run('fdtget', '-p', result, node).splitlines()) != {'no-map', 'reg'}:
        raise ValueError('Generated reservation failed validation')
    # Prove that removing our new node restores the entire original DT graph.
    check = args.output / 'roundtrip.dtb'
    shutil.copyfile(result, check)
    run('fdtput', '-r', check, node)
    original = run('dtc', '-q', '-s', '-I', 'dtb', '-O', 'dts', source)
    restored = run('dtc', '-q', '-s', '-I', 'dtb', '-O', 'dts', check)
    check.unlink()
    if original != restored:
        raise ValueError('Unexpected changes outside the reservation')
    (args.output / 'user-override.dts').write_text(run('dtc', '-q', '-I', 'dtb', '-O', 'dts', result) + '\n')
    metadata = dict(board=cfg, fit_sha256=digest(args.fit), base_sha256=digest(source),
                    override_sha256=digest(result), fit_dtb=dt_name)
    (args.output / 'reservation.json').write_text(json.dumps(metadata, indent=2) + '\n')
    print(json.dumps(metadata, indent=2))


def install(args, cfg):
    metadata = json.loads((args.output / 'reservation.json').read_text())
    source = args.output / 'user-override.dtb'
    if metadata['board'] != cfg or digest(source) != metadata['override_sha256'] or digest(args.fit) != metadata['fit_sha256']:
        raise ValueError('Staged reservation or FIT changed since validation')
    boot_script = (args.boot / 'boot.scr.uimg').read_bytes()
    if b'user-override.dtb' not in boot_script:
        raise ValueError('Installed boot script does not advertise the override path')
    target = args.boot / 'user-override.dtb'
    backup = args.boot / 'bitnet-memory-backup'
    if backup.exists():
        saved = json.loads((backup / 'reservation.json').read_text())
        if target.exists() and digest(target) == saved['override_sha256'] == metadata['override_sha256']:
            print('Reservation already installed; verify after reboot')
            return
        raise ValueError('Existing reservation transaction differs; inspect or roll back first')
    backup.mkdir()
    metadata['previous_override'] = target.exists()
    if target.exists():
        shutil.copyfile(target, backup / 'user-override.dtb')
    shutil.copyfile(args.boot / 'boot.scr.uimg', backup / 'boot.scr.uimg')
    (backup / 'reservation.json').write_text(json.dumps(metadata, indent=2) + '\n')
    temporary = args.boot / 'bitnet-override.tmp'
    shutil.copyfile(source, temporary)
    os.sync()
    temporary.replace(target)
    os.sync()
    print('Installed validated DT override; reboot is required. Original boot script/FIT are unchanged.')


def rollback(args):
    backup = args.boot / 'bitnet-memory-backup'
    metadata = json.loads((backup / 'reservation.json').read_text())
    target = args.boot / 'user-override.dtb'
    if not target.exists() or digest(target) != metadata['override_sha256']:
        raise ValueError('Override was changed externally; refusing to replace it')
    if metadata['previous_override']:
        temporary = args.boot / 'bitnet-override.tmp'
        shutil.copyfile(backup / 'user-override.dtb', temporary)
        os.sync()
        temporary.replace(target)
    else:
        target.unlink()
    os.sync()
    # Preserve the audit/backup, allow a later explicit installation transaction.
    backup.rename(args.boot / ('bitnet-memory-restored-' + str(os.getpid())))
    print('Original DT selection restored; reboot is required')


def verify(cfg, dt=Path('/sys/firmware/devicetree/base'), iomem=Path('/proc/iomem')):
    node = dt / 'reserved-memory' / cfg['reserved_node']
    expected = split64(cfg['ddr_base']) + split64(cfg['ddr_bytes'])
    if (node / 'reg').read_bytes() != struct.pack('>4I', *expected) or not (node / 'no-map').exists():
        raise ValueError('Live device tree has no matching no-map reservation')
    low, high = cfg['ddr_base'], cfg['ddr_base'] + cfg['ddr_bytes']
    entries = []
    for line in iomem.read_text().splitlines():
        m = re.fullmatch(r'\s*([0-9a-f]+)-([0-9a-f]+) : (.+)', line)
        if m:
            start, end, name = int(m[1], 16), int(m[2], 16) + 1, m[3]
            entries.append((start, end, name))
            if name == 'System RAM' and start < high and low < end:
                raise ValueError('Linux System RAM still overlaps accelerator DDR')
    if not any(end - start > 1024**2 and name == 'System RAM' for start, end, name in entries):
        raise ValueError('Physical memory map is masked or unavailable; run as root')
    print(f'PASS: live no-map reservation [{low:#x}, {high:#x}) is excluded from Linux System RAM')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=['build', 'install', 'verify', 'rollback'])
    parser.add_argument('--board', type=Path, default=ROOT / 'boards/kv260/memory.json')
    parser.add_argument('--fit', type=Path, default=Path('/boot/firmware/image.fit'))
    parser.add_argument('--boot', type=Path, default=Path('/boot/firmware'))
    parser.add_argument('--output', type=Path, default=ROOT / 'build/board/reservation')
    args = parser.parse_args()
    cfg = json.loads(args.board.read_text())
    if args.command != 'build' and os.geteuid() != 0:
        parser.error('This command requires root on the KV260')
    if args.command == 'build':
        build(args, cfg)
    elif args.command == 'install':
        install(args, cfg)
    elif args.command == 'rollback':
        rollback(args)
    else:
        verify(cfg)
