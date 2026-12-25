#!/usr/bin/env python3
"""Split or reconstruct an existing ISO byte for byte, using Python 3.9+."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import sys

LIMIT = 1_999_999_999
BLOCK = 2 ** 20


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def valid_name(name):
    require(isinstance(name, str) and re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9._-]*\.iso', name),
            'Expected a simple ISO file name')
    return name


def copy_bytes(src, dst, count, total):
    digest = hashlib.sha256()
    while count > 0:
        piece = src.read(min(BLOCK, count))
        require(piece, 'Unexpected end of input')
        if dst:
            dst.write(piece)
        total.update(piece)
        digest.update(piece)
        count -= len(piece)
    return digest.hexdigest()


def split(iso, output, limit=LIMIT):
    name = valid_name(iso.name)
    size = iso.stat().st_size
    require(size > 0 and 0 < limit <= LIMIT, 'Invalid ISO or size limit')
    output.mkdir(parents=True, exist_ok=False)
    total = hashlib.sha256()
    parts = []
    with iso.open('rb') as src:
        for offset in range(0, size, limit):
            part = output / f'{name}.{len(parts)+1:03d}'
            count = min(size-offset, limit)
            with part.open('xb') as dst:
                digest = copy_bytes(src, dst, count, total)
            parts.append([count, digest])
            print(f'{part.name}  {count:,} bytes  {digest}')
        require(not src.read(1), 'File grew during split')
    manifest = output / (name + '.parts.json')
    with manifest.open('x', encoding='utf-8') as f:
        json.dump(dict(name=name, size=size, parts=parts, sha256=total.hexdigest()), f, indent=2)
        f.write('\n')
    print(f'{manifest}  SHA-256 {total.hexdigest()}')
    return manifest


def verify(manifest, dst=None):
    with manifest.open(encoding='utf-8') as f:
        meta = json.load(f)
    name = valid_name(meta['name'])
    parts = meta['parts']
    require(isinstance(parts, list) and parts, 'No parts')
    total = hashlib.sha256()
    size = 0
    for i, (count, expected) in enumerate(parts, 1):
        part = manifest.with_name(f'{name}.{i:03d}')
        require(type(count) is int and 0 < count <= LIMIT and not part.is_symlink()
                and part.is_file() and part.stat().st_size == count, f'Invalid part {i}')
        with part.open('rb') as src:
            require(copy_bytes(src, dst, count, total) == expected and not src.read(1),
                    f'Checksum mismatch for {part.name}')
        size += count
    require(size == meta['size'] and total.hexdigest() == meta['sha256'], 'ISO checksum mismatch')
    print(f'OK  {size:,} bytes  SHA-256 {total.hexdigest()}')


def join(manifest, output):
    with output.open('xb') as dst:
        try:
            verify(manifest, dst)
            dst.flush()
            os.fsync(dst.fileno())
        except BaseException:
            dst.close()
            output.unlink(missing_ok=True)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='action', required=True)
    for command in ('split', 'verify', 'join'):
        p = commands.add_parser(command)
        p.add_argument('path', type=Path, help='input ISO for split, .parts.json for verify/join')
        if command != 'verify':
            p.add_argument('output', type=Path, help='new directory for split or new ISO file for join')
    a = parser.parse_args()
    try:
        if a.action == 'split':
            split(a.path, a.output)
        elif a.action == 'verify':
            verify(a.path)
        else:
            join(a.path, a.output)
    except (ValueError, TypeError, KeyError, OSError) as e:
        sys.exit(f'Error: {e}')


if __name__ == '__main__':
    main()
