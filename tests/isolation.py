"""Portable regressions for offline boot commands and private wire replay."""
import base64
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

root=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(root/'vm'),str(root/'tools')]
import nativeos
from verify_wire import verify
from compare_trace import compare


class Checks(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base=Path(temp.name)

    def test_isolation(self):
        disk=self.base/'dev.wic'
        disk.write_bytes(b'fake')
        digests={'bzImage':nativeos.KERNEL,
                 'edk2-code.fd':'3c50ff1f61152d1d859c091714b2eb491fcaba53aefdb6449714de12cc31dfae',
                 'edk2-vars.fd':'5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e'}
        with patch.object(nativeos,'SIZE',4), patch.object(nativeos,'digest',lambda p:digests[p.name]):
            for mode in ('shell','system','efi'):
                args=nativeos.command(self.base,mode)
                self.assertEqual(args[args.index('-nic')+1],'none')
                self.assertIn('-nodefaults',args)
                self.assertIn('-no-user-config',args)
                self.assertFalse(set(args)&{'-netdev','-virtfs','-fsdev','-net'})
                drives=[args[i+1] for i,x in enumerate(args) if x=='-drive']
                self.assertEqual(len(drives),3 if mode=='efi' else 1)
                for drive in drives:
                    self.assertTrue({'snapshot=on','readonly=on'} & set(drive.split(',')))
                    self.assertIn('format=raw',drive)
        card=self.base/'a,b.img'
        card.write_bytes(bytes(512))
        self.assertIn('a,,b.img',nativeos.card_args(card)[1])
        self.assertIn('snapshot=on',nativeos.card_args(card)[1])
        alias=self.base/'link'
        alias.symlink_to(card)
        with self.assertRaises(ValueError):nativeos.card_args(alias)
        with self.assertRaises(ValueError):nativeos.prepare(card,self.base/'invalid')
        self.assertFalse((self.base/'invalid').exists())

    def test_feedback(self):
        trace=self.base/'input'
        log=self.base/'serial'
        def write(raw):
            trace.write_text('TRACE '+base64.b64encode(zlib.compress(raw)).decode())
        write(bytes.fromhex('04 02 0c 1f ff 04 02 0c 30 00'))
        self.assertEqual(compare(trace)['pairs_by_pad'],{1:1})
        hit='Pad 1    hit, velocity 100%\n'
        release='Pad 1    released\n'
        log.write_text(hit+release)
        verify(trace,log)
        for wrong in (hit,release+hit,hit.replace('100','99')+release,hit+release+release):
            log.write_text(wrong)
            with self.assertRaises(ValueError):verify(trace,log)
        write(bytes.fromhex('04 02 0c'))
        with self.assertRaises(ValueError):compare(trace)


if __name__=='__main__':unittest.main()
