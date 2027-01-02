#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright The bb2droid Authors
"""Puts the Wi-Fi and Bluetooth files of your Q10 into the vendor partition of the card that is in the phone.

    python3 devices/q10/scripts/q10-wifi-card.py <vendor.img the card was made from> [--camera FILE] [--check | --undo]

Saves a whole Android build. Works on a copy of the image (debugfs, e2fsck), then sends only the MiB that differ,
over ssh, with BB10 running. The card is written only when it holds the partition table of this project and the
vendor file system of exactly that image; every MiB is read back. --check stops before the first write, --undo puts
the image's own contents back. Run q10-stage-firmware.sh first (local/firmware/). SSH=~/q10ssh by default.

--camera FILE: the second step, for a card that has the Wi-Fi files: adds the camera module camera.q10.so (built by
q10-camera.sh) and its two small files; again with a newer module replaces it. --undo then goes back to Wi-Fi alone.
"""
import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
CAMERA = os.path.join(ROOT, 'devices', 'classic', 'android', 'device', 'camera-q10')
WIFI = os.path.join(ROOT, 'devices', 'classic', 'android', 'device', 'wifi')
STAGED = os.path.join(ROOT, 'local', 'firmware', 'android')
OUT = os.path.join(ROOT, 'devices', 'q10', 'scripts', 'out')
SSH = os.environ.get('SSH', os.path.expanduser('~/q10ssh'))
TOOL = os.path.join(ROOT, 'bb10', 'boot-chooser', 'out', 'sha256-file')
CARD = '/dev/emmc/sd0'
DIR = '/var/rootdata/bb2droid'
SUM = DIR + '/sha256-file'
MIB = 1 << 20


def die(text):
    sys.exit('DỪNG: ' + text)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(path):
    with open(path, 'rb') as source:
        return source.read()


def phone(command, data=None):
    done = subprocess.run([SSH, command], input=data if data is not None else b'', stdout=subprocess.PIPE)
    if done.returncode:
        die('lệnh trên Q10 lỗi (%d): %s' % (done.returncode, command))
    return done.stdout


def debugfs(image, *commands, write=False):
    path = shutil.which('debugfs', path=os.environ.get('PATH', '') + ':/sbin:/usr/sbin') or die('chưa có debugfs (e2fsprogs)')
    done = subprocess.run([path] + (['-w'] if write else []) + ['-f', '-', image],
                          input='\n'.join(commands).encode() + b'\n', stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return done.stdout.decode('utf-8', 'replace')


def files():
    """(path in the image, source file, SELinux label)"""
    with open(os.path.join(WIFI, 'proprietary-files-wifi.txt'), encoding='utf-8') as listing:
        pins = [line.strip().split('|') for line in listing if '|' in line and not line.startswith('#')]
    found = []
    for path, digest in pins:
        source = os.path.join(STAGED, path)
        if not os.path.isfile(source) or sha(read(source)) != digest:
            die('thiếu hoặc sai file %s: chạy sh devices/q10/scripts/q10-stage-firmware.sh trước' % source)
        label = 'vendor_configs_file' if path.startswith('vendor/etc/') else 'vendor_file'
        found.append((path[len('vendor'):], source, label))
    found.append(('/etc/q20-firmware.txt', os.path.join(WIFI, 'q20-firmware.txt'), 'vendor_configs_file'))
    return found


def camera_files(module):
    if read(module)[:7] != b'\x7fELF\x01\x01\x01':
        die('%s không phải thư viện 32-bit' % module)
    return [('/lib/hw/camera.q20.so', module, 'vendor_hal_file'),
            ('/etc/init/init.q10.camera.rc', os.path.join(CAMERA, 'init.q10.camera.rc'), 'vendor_configs_file'),
            ('/etc/permissions/q10-camera.xml', os.path.join(CAMERA, 'q10-camera.xml'), 'vendor_configs_file'),
            ('/etc/media_profiles_V1_0.xml', os.path.join(CAMERA, 'media_profiles_V1_0.xml'), 'vendor_configs_file')]


def patch(image, target, listing):
    shutil.copyfile(image, target)
    if 'shared_blocks' in debugfs(target, 'features'):
        die('ảnh vendor dùng shared_blocks, không sửa trực tiếp được')
    with tempfile.TemporaryDirectory() as tmp:
        for n, (path, source, label) in enumerate(listing):
            parent = os.path.dirname(path)
            commands = []
            if 'Type: directory' not in debugfs(target, 'stat ' + parent):
                debugfs(target, 'mkdir ' + parent, 'sif %s mode 040755' % parent, write=True)
            if 'Type: regular' in debugfs(target, 'stat ' + path):
                commands.append('rm ' + path)
            plain, context = os.path.join(tmp, 'f%d' % n), os.path.join(tmp, 'c%d' % n)
            shutil.copyfile(source, plain)
            with open(context, 'wb') as out:
                out.write(b'u:object_r:%s:s0\0' % label.encode())
            # debugfs before 1.46 takes the target of write as a bare name in its current folder.
            commands += ['cd ' + parent, 'write %s %s' % (plain, os.path.basename(path)), 'sif %s mode 0100644' % path, 'sif %s uid 0' % path,
                         'sif %s gid 0' % path, 'ea_set -f %s %s security.selinux' % (context, path)]
            log = debugfs(target, *commands, write=True)
            back = os.path.join(tmp, 'b%d' % n)
            debugfs(target, 'dump %s %s' % (path, back))
            if not os.path.isfile(back) or read(back) != read(source):
                die('ghi %s vào ảnh không thành công:\n%s' % (path, log))
            print('  %s' % path)
    fsck = shutil.which('e2fsck', path=os.environ.get('PATH', '') + ':/sbin:/usr/sbin') or die('chưa có e2fsck')
    done = subprocess.run([fsck, '-fn', target], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if done.returncode:
        die('e2fsck báo ảnh mới có lỗi:\n' + done.stdout.decode('utf-8', 'replace'))


def patched(image, kind, listing):
    """A copy of the image with these files. Named after its inputs and kept: a second run must compare the card with
    the same bytes (inode times differ from one patched copy to the next)."""
    inputs = sha(read(image)) + ''.join(path + sha(read(source)) for path, source, _ in listing)
    target = os.path.join(OUT, 'vendor-%s-%s.img' % (kind, sha(inputs.encode())[:12]))
    if not os.path.isfile(target):
        print('== Thêm %d file vào bản sao của ảnh vendor' % len(listing))
        patch(image, target + '.part', listing)
        os.replace(target + '.part', target)
    return target


def card_sums(start, numbers):
    """SHA-256 of single MiB of the card, by number within the partition"""
    command = 'for i in %s; do %s -m $i 1 %s </dev/null || exit 1; done' % (
        ' '.join(str(start + n) for n in numbers), SUM, CARD)
    found = re.findall(r'^SHA256FILE sha256=([0-9a-f]{64})', phone(command).decode(), re.M)
    if len(found) != len(numbers):
        die('không đọc được thẻ')
    return dict(zip(numbers, found))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('image')
    parser.add_argument('--camera', metavar='FILE')
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--check', action='store_true')
    group.add_argument('--undo', action='store_true')
    options = parser.parse_args()
    size = os.path.getsize(options.image)
    if size % MIB or not 0 < size <= 1024 * MIB:
        die('%s không phải ảnh vendor ext4 thô' % options.image)
    os.makedirs(OUT, exist_ok=True)
    target = patched(options.image, 'wifi', files())
    old, new, on_card = read(options.image), read(target), []
    if options.camera:
        # An earlier camera module may be on the card: those copies are kept in OUT too.
        old, new = new, read(patched(target, 'camera', camera_files(options.camera)))
        on_card = [os.path.join(OUT, name) for name in sorted(os.listdir(OUT)) if re.match(r'vendor-camera-\w+\.img$', name)]
    if options.undo:
        old, new = new, old

    if not os.path.isfile(TOOL):
        print('== Build sha256-file')
        if subprocess.run(['bash', os.path.join(ROOT, 'bb10', 'boot-chooser', 'build.sh')]).returncode:
            die('build sha256-file lỗi')
    print('== Kiểm tra thẻ trong Q10')
    if b'QNX' not in phone('uname -s'):
        die('Q10 không ở BB10')
    phone('mkdir -p %s && cat > %s.new && chmod 755 %s.new && mv %s.new %s' % (DIR, SUM, SUM, SUM, SUM), read(TOOL))
    sector = phone('dd if=%s bs=512 count=1 2>/dev/null </dev/null' % CARD)
    if len(sector) != 512 or sector[510:] != b'\x55\xaa':
        die('thẻ không có bảng phân vùng')
    parts = [struct.unpack('<B3xB3xII', sector[446 + 16 * n:462 + 16 * n]) for n in range(4)]
    if [part[1] for part in parts] != [0x0c, 0x83, 0x83, 0x83] or parts[2][3] * 512 != size or parts[2][2] % 2048:
        die('bảng phân vùng của thẻ không phải của bb2droid: %r' % (parts,))
    start = parts[2][2] // 2048
    if on_card:
        first = card_sums(start, [0])[0]
        if first not in (sha(old[:MIB]), sha(new[:MIB])):
            for path in on_card:
                copy = read(path)
                if len(copy) == size and sha(copy[:MIB]) == first:
                    old = copy
    changed = [n for n in range(size // MIB) if old[n * MIB:(n + 1) * MIB] != new[n * MIB:(n + 1) * MIB]]
    now = card_sums(start, changed)
    def is_new(n):
        return now[n] == sha(new[n * MIB:(n + 1) * MIB])

    # MiB 0 has the superblock and the group descriptors, so it tells which file system this is. It is written last:
    # when only it is wrong, an earlier run was cut off there. Another MiB may be half written for the same reason.
    if 0 not in changed:
        die('ảnh mới không khác ảnh cũ ở superblock: không như mong đợi')
    if not is_new(0) and now[0] != sha(old[:MIB]) and not all(is_new(n) for n in changed if n):
        die('phân vùng vendor trên thẻ không phải ảnh này%s. Chưa ghi gì.' %
            (' (chưa có file Wi-Fi?)' if options.camera else ''))
    todo = [n for n in changed if not is_new(n)]
    print('  vendor ở MiB %d, cần ghi %d MiB' % (start, len(todo)))
    if options.check:
        print('OK: kiểm tra xong, chưa ghi gì')
        return
    if not todo:
        print('OK: thẻ đã có sẵn')
        return
    # BB10 must not have the card mounted while it is written.
    phone('if mount | grep -q "^%s"; then umount /accounts/1000/removable/sdcard; fi; '
          'if mount | grep -q "^%s"; then exit 1; fi' % (CARD, CARD))
    print('== Ghi thẻ (đừng rút thẻ, đừng tắt Q10)')
    for n in sorted(todo, reverse=True):                         # MiB 0, the superblock, last
        data = new[n * MIB:(n + 1) * MIB]
        phone('dd of=%s ibs=65536 obs=1048576 seek=%d >/dev/null 2>&1' % (CARD, start + n), data)
        if card_sums(start, [n])[n] != sha(data):
            die('MiB %d đọc lại không khớp. Chạy lại lệnh này để ghi tiếp.' % n)
        print('  MiB %d OK' % n)
    print('OK: ' + ('đã trả thẻ về ảnh cũ' if options.undo else 'thẻ đã có phần camera của Q10' if options.camera
                   else 'thẻ đã có firmware Wi-Fi và Bluetooth của Q10'))


if __name__ == '__main__':
    main()
