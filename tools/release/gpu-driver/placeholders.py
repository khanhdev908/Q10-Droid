#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
"""Files that keep the place of the Adreno driver in an image that is passed on.

    placeholders.py <files.json> <output folder>

The driver (devices/classic/android/graphics/README.md) may not be passed on. An image built with
Q20_GFX_BLOBS=<output folder> holds, under the driver's names, files of the same sizes made of marked blocks;
fill.py on the computer of the person who installs it overwrites them with the driver that person downloaded.
Every 4096-byte block starts with a line of its own (file, block number), so that fill.py finds it in the raw
image without reading the file system, and no two blocks are alike.
"""
import hashlib
import json
import os
import sys

BLOCK = 4096


def marker(name, number):
    return ('Q10-GPU-PLACE %s %06d\n' % (name, number)).encode()


def blocks(name, size):
    for number in range((size + BLOCK - 1) // BLOCK):
        head = marker(name, number)
        fill = hashlib.sha256(head).hexdigest().encode() * (BLOCK // 64)
        yield (head + fill)[:min(BLOCK, size - number * BLOCK)]


def main(sizes, out):
    with open(sizes, encoding='utf-8') as source:
        files = json.load(source)['files']
    for item in files:
        if item['size'] % BLOCK and item['size'] % BLOCK < 128:
            sys.exit('%s: the last block is too short for its mark' % item['path'])
        path = os.path.join(out, item['path'])
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as target:
            for block in blocks(item['path'], item['size']):
                target.write(block)
    print('%d files' % len(files))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
