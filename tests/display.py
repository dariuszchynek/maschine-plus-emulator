import struct
import unittest
import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'devices'))
from display import Displays, W, H


def rectangle(screen,x,y,w,h,colour):
    header = bytes((0x84,0,screen,0x60,0,0,0,0))
    header += struct.pack('>6H',x,y,w,h,0,w*h//2)
    return header + struct.pack('>H',colour)*(w*h) + bytes((3,0,0,0,64,0,screen,0))


class WindowTests(unittest.TestCase):
    def test_partial(self):
        lcd = Displays()
        lcd.update(rectangle(1,0,0,W,H,0x07e0))
        lcd.update(rectangle(1,W-2,H-2,2,2,0xf800))
        self.assertEqual(lcd.count,[0,2])
        self.assertEqual(lcd.pixels[1][-6:],bytes.fromhex('07e0 f800 f800'))
        self.assertEqual(lcd.pixels[1][-W*2-4:-W*2],bytes.fromhex('f800 f800'))
        self.assertFalse(any(lcd.pixels[0]))

    def test_invalid(self):
        lcd = Displays()
        good = rectangle(0,0,0,2,1,7)
        for bad in [good[:-1],good+b'x',good[:-2]+b'\1\0',rectangle(1,479,271,2,1,1),
                    rectangle(2,0,0,2,1,1),rectangle(0,0,0,0,1,0)]:
            with self.assertRaises(ValueError):
                lcd.update(bad)
        self.assertEqual(lcd.count,[0,0])


if __name__ == '__main__':
    unittest.main()
