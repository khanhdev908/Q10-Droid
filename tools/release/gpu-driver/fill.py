#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
"""Puts the Adreno driver into a downloaded release, on the computer of the person who installs it.

    fill.py <release folder> <driver folder>

<driver folder> is the result of devices/classic/android/graphics/fetch-blobs.sh and patch-blobs.sh. The release's
vendor.img holds marked blocks where the driver belongs (placeholders.py). Every driver file is compared with
files.json and every block must be found exactly once before anything is changed. The new image is written beside
the old one and takes its place at the end, together with its size and SHA-256 in release.json. The result holds the
driver: do not pass it on.
"""
import hashlib
import json
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
BLOCK = 4096
MARK = re.compile(rb'Q10-GPU-PLACE (\S{1,100}) ([0-9]{6})\n')


def digest_of(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as source:
        for part in iter(lambda: source.read(1 << 22), b''):
            digest.update(part)
    return digest.hexdigest()


def load_driver(folder):
    with open(os.path.join(HERE, 'files.json'), encoding='utf-8') as source:
        files = json.load(source)['files']
    driver = {}
    for item in files:
        with open(os.path.join(folder, item['path']), 'rb') as source:
            data = source.read()
        if len(data) != item['size'] or hashlib.sha256(data).hexdigest() != item['sha256']:
            sys.exit('not the expected file: ' + item['path'])
        driver[item['path']] = data
    return driver


def find_places(image):
    places = {}
    at = 0
    with open(image, 'rb') as source:
        while True:
            block = source.read(BLOCK)
            if not block:
                return places
            found = MARK.match(block)
            if found:
                key = (found.group(1).decode('ascii', 'replace'), int(found.group(2)))
                if key in places:
                    sys.exit('a place is there twice: %s %d' % key)
                places[key] = at
            at += BLOCK


def main(release, folder):
    image = os.path.join(release, 'vendor.img')
    description = os.path.join(release, 'release.json')
    with open(description, encoding='utf-8') as source:
        data = json.load(source)
    assets = [asset for asset in data['assets'] if asset['role'] == 'vendor.img']
    if len(assets) != 1 or assets[0]['file'] != 'vendor.img' or assets[0].get('packed'):
        sys.exit('release.json does not name one unpacked vendor.img')
    if digest_of(image) != assets[0]['sha256']:
        sys.exit('vendor.img is not the one release.json names: download the release again')
    driver = load_driver(folder)
    places = find_places(image)
    if not places:
        sys.exit('no places for the driver in vendor.img: it was filled before, or is of another release')
    wanted = {(name, number) for name, content in driver.items() for number in range((len(content) + BLOCK - 1) // BLOCK)}
    if set(places) != wanted:
        sys.exit('the places in vendor.img do not match the driver (%d found, %d wanted)' % (len(places), len(wanted)))
    new = image + '.new'
    shutil.copyfile(image, new)
    with open(new, 'r+b') as target:
        for (name, number), at in places.items():
            target.seek(at)
            target.write(driver[name][number * BLOCK:(number + 1) * BLOCK].ljust(BLOCK, b'\0'))
    if find_places(new):
        sys.exit('places are left in the new image')
    assets[0]['sha256'] = digest_of(new)
    with open(description + '.new', 'w', encoding='utf-8') as target:
        json.dump(data, target, indent=2, sort_keys=True)
        target.write('\n')
    os.replace(new, image)
    os.replace(description + '.new', description)
    print('The driver is in vendor.img (%d files). Do not pass this folder on.' % len(driver))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
