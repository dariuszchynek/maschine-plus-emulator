"""Pure MH1071 wire codec. No I/O. IDs from NativeOS 2.4.0 hardware demo."""
from dataclasses import dataclass
from enum import IntEnum
from struct import Struct

# Index = bit number in the little-endian 80-bit field.
BITS = (
    "ENTER PEDAL_PRESENT UP RIGHT DOWN LEFT SHIFT SOFT8 "
    "A B C D E F G H "
    "NOTES VOLUME SWING TEMPO NOTE_REPEAT LOCK FOOT_TIP FOOT_RING "
    "PAD_MODE KEYBOARD CHORDS STEP FIXED_VEL SCENE PATTERN EVENTS "
    "MIC_PRESENT VARIATION DUPLICATE SELECT SOLO MUTE PITCH MOD "
    "PERFORM RESTART ERASE TAP FOLLOW PLAY REC STOP "
    "MACRO SETTINGS PAGE_RIGHT SAMPLING MIXER PLUGIN RESERVED54 RESERVED55 "
    "CHANNEL IDEAS BROWSER PAGE_LEFT FILE AUTO RESERVED62 DC_PRESENT "
    "SOFT1 SOFT2 SOFT3 SOFT4 SOFT5 SOFT6 SOFT7 TOUCH_4D "
    "TOUCH8 TOUCH7 TOUCH6 TOUCH5 TOUCH4 TOUCH3 TOUCH2 TOUCH1"
).split()

# Index = output LED address. The last 16 are in USB pad order.
LAMPS = (
    "CHANNEL PLUGIN IDEAS MIXER BROWSER SAMPLING PAGE_LEFT PAGE_RIGHT FILE SETTINGS AUTO MACRO "
    "SOFT1 SOFT2 SOFT3 SOFT4 SOFT5 SOFT6 SOFT7 SOFT8 "
    "VOLUME SWING NOTE_REPEAT TEMPO LOCK PITCH MOD PERFORM NOTES A B C D E F G H "
    "RESTART ERASE TAP FOLLOW PLAY REC STOP SHIFT FIXED_VEL PAD_MODE KEYBOARD CHORDS STEP "
    "SCENE PATTERN EVENTS VARIATION DUPLICATE SELECT SOLO MUTE UP LEFT RIGHT DOWN"
).split()
LAMPS.extend(f'STRIP{i}' for i in range(1, 26))
LAMPS.extend(f'PAD{(i ^ 12) + 1}' for i in range(16))
LAMP_ID = {key: i for i, key in enumerate(LAMPS)}
_FIELDS = Struct('<10sB15H')


@dataclass(frozen=True)
class Controls:
    active: frozenset
    encoder: int
    knobs: tuple
    strip_clock: int
    fingers: tuple
    pedal: int
    mic: int
    phones: int
    line: int


def controls(packet: bytes) -> Controls:
    if packet[:1] != b'\x01' or len(packet) < 1 + _FIELDS.size:
        raise ValueError('Expected control report including ID and 41 payload bytes')
    bits, dial, *words = _FIELDS.unpack_from(packet, 1)
    mask = int.from_bytes(bits, 'little')
    active = frozenset(key for i, key in enumerate(BITS) if mask & (1 << i))
    return Controls(active, dial & 15, tuple(words[:8]), words[8],
                    tuple(words[9:11]), *words[11:])


def delta(previous, current, modulus):
    """Treat the first sample and an ambiguous half turn as new baselines."""
    if modulus not in (16, 1000) or not 0 <= current < modulus:
        raise ValueError('Invalid counter')
    if previous is None:
        return 0
    if not 0 <= previous < modulus:
        raise ValueError('Invalid previous counter')
    change = (current - previous) % modulus
    if change * 2 == modulus:
        return 0
    return change if change * 2 < modulus else change - modulus


class Kind(IntEnum):
    CONTACT = 0
    HIT = 1
    CONTACT_END = 2
    RELEASE = 3
    PRESSURE = 4


@dataclass(frozen=True)
class Pad:
    number: int  # printed 1..16
    kind: Kind
    raw: int     # 12 bits


def pads(packet: bytes) -> list[Pad]:
    if packet[:1] != b'\x02' or len(packet) > 64:
        raise ValueError('Expected pad report with ID')
    events = []
    for pos in range(1, len(packet), 3):
        triple = packet[pos:pos + 3]
        if len(triple) != 3:
            raise ValueError('Truncated pad event')
        key, tag, low = triple
        if not (key | tag | low):
            break
        if key >= 16:
            raise ValueError('Invalid pad index')
        events.append(Pad(1 + (key ^ 12), Kind(tag >> 4), (tag & 15) * 256 + low))
    return events


def led_reports(scene: dict[str, tuple[int, int]]) -> tuple[bytes, bytes]:
    """Full scene. Unspecified LEDs off. Monochrome lamps use palette 31."""
    values = bytearray(103)
    for key, (color, mode) in scene.items():
        if not 0 <= color <= 31 or not 0 <= mode <= 3:
            raise ValueError('Invalid palette index or brightness mode')
        values[LAMP_ID[key]] = (color * 4 + mode) if color else 0
    return b'\x80' + bytes(values[:62]), b'\x81' + bytes(values[62:])
