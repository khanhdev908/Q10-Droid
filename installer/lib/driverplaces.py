# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
"""The marked blocks of a vendor image where the Adreno driver belongs (fork).

A published image cannot carry the driver. tools/release/gpu-driver/placeholders.py gives the build files of the same
size whose every 4096-byte block says which block of which file belongs there; this finds and fills them in the finished
image, so that nobody who installs a release needs a tool for ext4.
"""
import re

from .transport import Refusal

BLOCK = 4096
MARK = re.compile(rb'Q10-GPU-PLACE (\S{1,100}) ([0-9]{6})\n')


def find_places(image):
    """{(path, number of the block in that file): offset in the image}. Raises Refusal when one is there twice."""
    places, at = {}, 0
    with open(image, 'rb') as source:
        while True:
            piece = source.read(BLOCK * 1024)
            if not piece:
                return places
            start = piece.find(b'Q10-GPU-PLACE ')
            while start >= 0:
                found = MARK.match(piece, start)
                if found and start % BLOCK == 0:
                    key = (found.group(1).decode('ascii', 'replace'), int(found.group(2)))
                    if key in places:
                        raise Refusal('release', 'A place for the driver is in the image twice: %s %d' % key)
                    places[key] = at + start
                start = piece.find(b'Q10-GPU-PLACE ', start + 1)
            at += len(piece)


def fill(image, places, driver):
    """Write driver {path: bytes} into the places of the image. Every place must be of the driver and the other way
    round. Raises Refusal."""
    wanted = {(name, number) for name, data in driver.items() for number in range((len(data) + BLOCK - 1) // BLOCK)}
    if set(places) != wanted:
        raise Refusal('release', 'The places for the driver in the image do not match the driver (%d found, %d wanted).'
                      % (len(places), len(wanted)))
    with open(image, 'r+b') as target:
        for (name, number), at in places.items():
            target.seek(at)
            target.write(driver[name][number * BLOCK:(number + 1) * BLOCK].ljust(BLOCK, b'\0'))
