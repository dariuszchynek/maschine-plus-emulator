"""Decode the dual-screen bulk OUT transfers of the 2.4.0 display driver."""
import struct

W, H = 480, 272


class Displays:
    def __init__(self):
        self.pixels = [bytearray(W*H*2) for _ in range(2)]
        self.count = [0, 0]

    def update(self, packet):
        if len(packet) < 28 or packet[:2] != b'\x84\0' or packet[2] > 1 or packet[3] != 0x60:
            raise ValueError('Invalid window header')
        screen = packet[2]
        x, y, w, h, opcode, pairs = struct.unpack_from('>6H', packet, 8)
        if not w or not h or x+w > W or y+h > H or opcode or pairs*2 != w*h:
            raise ValueError('Invalid window bounds or pixel count')
        if len(packet) != 28+2*w*h or packet[-8:] != bytes((3,0,0,0,64,0,screen,0)):
            raise ValueError('Invalid window length or terminator')
        pixels = memoryview(packet)[20:-8]
        target = self.pixels[screen]
        if w == W:
            target[y*W*2:(y+h)*W*2] = pixels
        else:
            for i in range(h):
                offset = ((y+i)*W+x)*2
                target[offset:offset+2*w] = pixels[i*2*w:(i+1)*2*w]
        self.count[screen] += 1
        return screen
