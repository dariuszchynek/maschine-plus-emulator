"""Check the NI demo's serial feedback against the original pad reports."""
from pathlib import Path
import re
import sys
from compare_trace import packets


def transitions(source):
    for data in packets(source):
        for key, tag, low in zip(data[1::3], data[2::3], data[3::3]):
            if not (key or tag or low):
                break
            pad = 13 - 4 * (key // 4) + key % 4
            if tag >> 4 == 1:
                raw = (tag & 15) * 256 + low
                yield pad, round(raw * 100 / 4095)
            elif tag >> 4 == 3:
                yield pad, None


def verify(source, log):
    expected = list(transitions(source))
    pattern = r'Pad (\d+)[ \t]+(?:hit, velocity (\d+)%|released)'
    actual = [(int(pad), int(level) if level else None)
              for pad, level in re.findall(pattern, log.read_text(errors='replace'))]
    if not expected or len(expected) != len(actual):
        raise ValueError(f'Expected {len(expected)} transitions, received {len(actual)}')
    for index, (wanted, got) in enumerate(zip(expected, actual), 1):
        if wanted != got:
            raise ValueError(f'Transition {index}: expected {wanted}, received {got}')
    print(f'PASS: {len(expected)} matching pad transitions including rounded hit velocities')


if __name__ == '__main__':
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
