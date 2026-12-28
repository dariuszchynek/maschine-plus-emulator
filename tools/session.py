"""Portable input recording and timed playback using the local simulator socket."""
import argparse
import json
from pathlib import Path
import sys
import time

root = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(root/'devices'),str(root/'mcp')]
import panel
import server


def action(ev):
    name = ev['control']
    raw = bytes.fromhex(ev['hex'])
    value = ev['value']
    if raw[0] == 2:
        pad, = panel.pads(raw)
        kind = {panel.Kind.HIT:'down', panel.Kind.PRESSURE:'pressure', panel.Kind.RELEASE:'up'}
        return dict(op='pad', pad=pad.number, action=kind[pad.kind], value=pad.raw)
    if name in panel.BITS:
        return dict(op='button', id=name, action='down' if value else 'up')
    if name == '4D' or name.startswith('KNOB'):
        return dict(op='turn', encoder=0 if name=='4D' else int(name[4:]), delta=value)
    if name == 'STRIP':
        a,b = panel.controls(raw).fingers
        return dict(op='strip', first=a, second=b)
    if name in ('PEDAL','MIC','PHONES','LINE'):
        return dict(op='analog', channel=('PEDAL','MIC','PHONES','LINE').index(name), value=value)
    raise ValueError(f'Cannot replay {name}. Start a new take after reset.')


def record(seconds):
    state = server.call('mp_state',{})
    seq = state['seq']
    start = time.monotonic()
    events = []
    first = None
    while True:
        batch = server.call('mp_events',dict(since=seq))
        if batch['lost']:
            raise RuntimeError('Event overflow. Recording would be incomplete.')
        for ev in batch['events']:
            if first is None:
                first = ev['us']
            events.append([ev['us']-first,action(ev)])
        seq = batch['seq']
        if time.monotonic()-start >= seconds:
            break
        time.sleep(.025)
    return dict(version=1, initial=state['controls_hex'], pads=state['velocity'], events=events)


def plan(doc):
    if doc.get('version')!=1 or not isinstance(doc.get('events'),list) or len(doc['events'])>100000:
        raise ValueError('Invalid recording')
    output = []
    last = 0
    for stamp, item in doc['events']:
        if type(stamp)!=int or not last<=stamp<=600000000:
            raise ValueError('Invalid input timestamp')
        args = item.copy()
        op = args.pop('op')
        if op not in ('button','turn','strip','analog','pad'):
            raise ValueError('Only input events may be replayed')
        server.validate('mp_'+op,args)
        output.append((stamp,'mp_'+op,args))
        last = stamp
    return output


def replay(doc):
    steps = plan(doc)
    state = server.call('mp_state',{})
    if state['velocity']!=doc['pads'] or state['controls_hex']!=doc['initial']:
        raise ValueError('Initial controls differ. Restore the original checkpoint first.')
    start = time.monotonic()
    late = 0
    for stamp, name, args in steps:
        deadline = start+stamp/1e6
        time.sleep(max(0,deadline-time.monotonic()))
        late = max(late,time.monotonic()-deadline)
        server.call(name,args)
    return len(steps), late


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode',choices=['record','play'])
    parser.add_argument('file',type=Path)
    parser.add_argument('--seconds',type=int,default=10)
    args = parser.parse_args()
    if args.mode=='record':
        if not 1<=args.seconds<=600:
            parser.error('Choose 1 to 600 seconds')
        doc=record(args.seconds)
        with args.file.open('x') as out:
            json.dump(doc,out,indent=2)
        print(len(doc['events']),'events')
    else:
        count,late=replay(json.loads(args.file.read_text()))
        print(count,'events, maximum scheduling delay %.2f ms'%(late*1000))
