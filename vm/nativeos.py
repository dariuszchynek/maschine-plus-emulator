"""Private, offline NativeOS 2.4.0 direct boot. Never mount an image on macOS."""
import argparse
import bz2
import hashlib
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile

ARCHIVE = '5b1de56e41681ee628705c49197a6d79643f46015c17d1bcef6d9d482cee8d94'
KERNEL = '1768fdba31fbc7cfed206f7fd82d22229e1ff5441ff29d6c95e49b406ee0a711'
SIZE = 14539573248
MIB = 1 << 20


def digest(path):
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError('Only regular files are supported')
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(MIB), b''):
            h.update(chunk)
    return h.hexdigest()


def prepare(archive, directory):
    if digest(archive) != ARCHIVE:
        raise ValueError('Unexpected archive version or checksum')
    debugfs = shutil.which('debugfs') or '/opt/homebrew/opt/e2fsprogs/sbin/debugfs'
    directory.mkdir(mode=0o700, parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(dir=directory) as tmp:
        base = Path(tmp)
        with bz2.open(archive, 'rb') as src, (base/'dev.wic').open('xb') as disk, (base/'root.ext4').open('xb') as root:
            zeros = bytes(MIB)
            for i in range((SIZE + MIB - 1) // MIB):
                block = src.read(MIB)
                if len(block) != min(MIB, SIZE - i * MIB):
                    raise ValueError('Short image')
                for target in ([disk, root] if 42 <= i < 9258 else [disk]):
                    if block == zeros:
                        target.seek(MIB, 1)
                    else:
                        target.write(block)
            if src.read(1):
                raise ValueError('Unexpected trailing data')
            disk.truncate()
            root.truncate()
        subprocess.run([debugfs, '-R', 'dump /boot/bzImage-5.15.189-rt87-yocto-preempt-rt bzImage',
                        'root.ext4'], cwd=base, check=True)
        if digest(base/'bzImage') != KERNEL:
            raise ValueError('Kernel hash mismatch')
        for name in ['dev.wic', 'bzImage']:
            (base/name).chmod(0o400)
            (base/name).rename(directory/name)


def card_args(image):
    if not stat.S_ISREG(image.lstat().st_mode) or image.stat().st_size%512:
        raise ValueError('Expected a sector-aligned raw card file')
    return ['-drive', 'file='+str(image.absolute()).replace(',', ',,')+',format=raw,if=none,id=sd,snapshot=on',
            '-device','usb-storage,bus=xhci.0,drive=sd']


def command(directory, mode):
    disk = directory/'dev.wic'
    kernel = directory/'bzImage'
    if not stat.S_ISREG(disk.lstat().st_mode) or disk.stat().st_size != SIZE or digest(kernel) != KERNEL:
        raise ValueError('Expected extracted NativeOS 2.4.0 regular files')
    args = ['qemu-system-x86_64', '-machine', 'q35,accel=tcg', '-cpu', 'max',
            '-smp', '2', '-m', '2048', '-nodefaults', '-no-user-config',
            '-display', 'none', '-nic', 'none', '-monitor', 'none', '-serial', 'stdio',
            '-no-reboot', '-kernel', str(kernel),
            '-drive', 'file=' + str(disk).replace(',', ',,') + ',format=raw,if=none,id=os,snapshot=on',
            '-device', 'ide-hd,drive=os,bus=ide.0']
    if mode=='efi':
        code=directory/'edk2-code.fd'
        template=directory/'edk2-vars.fd'
        if digest(code)!='3c50ff1f61152d1d859c091714b2eb491fcaba53aefdb6449714de12cc31dfae':
            raise ValueError('Expected QEMU 11.2.0 edk2-x86_64-code.fd')
        if digest(template)!='5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e':
            raise ValueError('Expected QEMU 9.2.0 edk2-i386-vars.fd')
        args=args[:args.index('-serial')]
        return args+['-serial','null','-serial','stdio','-no-reboot',
            '-drive','if=pflash,unit=0,format=raw,readonly=on,file='+str(code).replace(',',',,'),
            '-drive','if=pflash,unit=1,format=raw,snapshot=on,file='+str(template).replace(',',',,'),
            '-drive','file='+str(disk).replace(',',',,')+',format=raw,if=none,id=os,snapshot=on',
            '-device','qemu-xhci,id=xhci',
            '-device','usb-storage,drive=os,bus=xhci.0,bootindex=1']
    opts = 'root=/dev/sda2 rootfstype=ext4 rootwait rw console=ttyS0,115200 earlyprintk=serial,ttyS0,115200'
    if mode == 'shell':
        opts += ' init=/bin/sh'
    return args + ['-append', opts]


if __name__ == '__main__':
    os.umask(0o077)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=['prepare', 'shell', 'system'])
    parser.add_argument('directory', type=Path)
    parser.add_argument('--archive', type=Path)
    args = parser.parse_args()
    base = args.directory.resolve()
    if args.mode == 'prepare':
        if not args.archive:
            parser.error('specify --archive FILE.wic.bz2')
        prepare(args.archive, base)
    else:
        cmd = command(base, args.mode)
        os.execvp(cmd[0], cmd)
