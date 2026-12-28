"""Verify guest rollback and continued USB operation after restoring."""
import base64
from pathlib import Path
import sys
import time

root = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'vm'))
from checkpoint import Checkpoint
from panel_vm import server,call,arguments,run

dest = root/'evidence'/'rollback'


class Check:
    def __init__(self):
        self.slot = Checkpoint()
        self.start = time.monotonic()
        self.stage = 0

    def __call__(self, link, now):
        if now-self.start>300:
            raise TimeoutError(f'No guest response at stage {self.stage}')
        if not (link.started and link.audio_frames and len(link.reports)==2 and link.received['lcd0']):
            return
        if self.stage and (now<self.after or link.received['lcd0']<=self.last):
            return
        link.flush()
        state = call('state')
        page = state['leds']['SOFT2'] & 2
        if self.stage == 0:
            if page: raise AssertionError('Expected Events on startup')
            self.slot.apply(link,state)
            print('Saved Lab VM',round(time.monotonic()-now,2),'s')
            call('button',id='SOFT2',action='tap')
        elif self.stage == 1:
            if not page: return
            self.slot.apply(link,state,restore=True)
            print('Restored Lab VM',round(time.monotonic()-now,2),'s')
        elif self.stage == 2:
            if page: return
            # The demo must interpret the button as a fresh navigation event.
            call('button',id='SOFT2',action='tap')
        elif self.stage == 3:
            if not page: return
            self.lit = link.lit[9]
            call('pad',pad=10,action='down',value=3300)
        elif self.stage == 4:
            if link.lit[9]<=self.lit: return
            call('pad',pad=10,action='up',value=0)
        else:
            assert not state['leds']['PAD10']&2
            print('PASS: save, page change, restore, fresh navigation, pad LED on and off')
            return True
        dest.joinpath(f'{self.stage}.png').write_bytes(base64.b64decode(call('capture',target='left')['png']))
        self.stage += 1
        self.last = link.received['lcd0']
        self.after = time.monotonic()+1.5


if __name__ == '__main__':
    dest.mkdir(parents=True,exist_ok=True)
    server.use_headless()
    test = Check()
    with (dest/'serial.log').open('wb') as log:
        run(*arguments(),lab=True,check=test,log=log,checkpoint=test.slot)
