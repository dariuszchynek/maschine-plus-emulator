"""Replay normalized pad events through the C++ core, checking each wire triple."""
import base64
from collections import Counter
import json
from pathlib import Path
import sys
import zlib

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'mcp'))
from headless import Backend


def packets(path):
    if path.stat().st_size>8*1024*1024:
        raise ValueError('Trace exceeds 8 MiB')
    payload, = [line.split()[1] for line in path.read_text().splitlines() if line.startswith('TRACE ')]
    decoder=zlib.decompressobj()
    raw=decoder.decompress(base64.b64decode(payload,validate=True),16*1024*1024)
    if not decoder.eof or decoder.unused_data:
        raise ValueError('Incomplete, oversized or trailing compressed stream')
    pos=0
    while pos<len(raw):
        size=raw[pos]
        pos+=1
        data=raw[pos:pos+size]
        pos+=size
        if not (1<=size<=64 and len(data)==size and data[0]==2 and size%3==1):
            raise ValueError('Malformed pad report')
        yield data


def compare(path):
    model=Backend()
    counts=Counter()
    held=set()
    maximum=0
    coverage=Counter()
    for data in packets(path):
        counts['packets']+=1
        for i in range(1,len(data),3):
            triple=data[i:i+3]
            key,tag,low=triple
            if not any(triple):break
            kind,raw=tag>>4,(tag&15)*256+low
            if key>15 or kind>4:raise ValueError('Invalid event')
            number=13-4*(key//4)+key%4
            if kind in (0,2):
                counts['contact_skipped']+=1
                continue
            if kind==4 and number not in held:
                counts['inactive_pressure_skipped']+=1
                continue
            if kind==1:
                if number in held:raise ValueError('Repeated hit')
                held.add(number)
                maximum=max(maximum,len(held))
            if kind==3:
                held.remove(number)
                coverage[number]+=1
            seq=model.lib.mpe_sequence()
            model.input('pad',number,kind,raw)
            event,=model.events(seq)['events']
            if bytes.fromhex(event['hex'])[1:4]!=triple:
                raise ValueError(f'Wire mismatch at report {counts["packets"]}')
            counts[{1:'hit',3:'release',4:'pressure'}[kind]]+=1
    if held or any(model.state()['velocity']):
        raise ValueError('Stuck pads at end of trace')
    return dict(counts=counts,peak_simultaneous=maximum,pairs_by_pad=dict(sorted(coverage.items())))


if __name__=='__main__':
    print(json.dumps(compare(Path(sys.argv[1])),indent=2))
