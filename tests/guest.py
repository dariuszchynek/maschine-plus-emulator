"""End-to-end check. Starts a private GUI with temporary SD, then a disposable guest."""
import base64
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

root = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'vm'))
from panel_vm import arguments,run,call,server

headless = '--headless' in sys.argv
if headless:
    sys.argv.remove('--headless')
    server.use_headless()
out = root/'evidence'/('headless' if headless else 'vm')


def capture(name,target='left'):
    data = base64.b64decode(call('capture',target=target)['png'])
    (out/(name+'.png')).write_bytes(data)
    return data


class Demo:
    def __init__(self):
        self.start = time.monotonic()
        self.stage = 0
        self.next = self.start
        self.last = None

    def __call__(self, link, now):
        if now-self.start > 330:
            raise TimeoutError('No demo response at stage '+str(self.stage))
        if now < self.next:
            return
        if not (link.started and all(link.received[k] for k in ('0x80','0x81','lcd0')) and (args[3] or link.received['lcd1'])):
            return
        link.flush()
        state = call('state')
        print('Stage',self.stage,round(now-self.start,2),dict(link.received),
              'soft2',state['leds']['SOFT2'],'pad13',state['leds']['PAD13'],flush=True)
        if self.stage == 0:
            assert state['custom_lcd']==[True,not args[3]]
        elif self.stage == 1:
            if not headless or not args[3]:capture('right','right')
            self.first = capture('events')
            self.soft = state['leds']['SOFT2']
            call('button',id='SOFT2',action='tap')
        elif self.stage == 2:
            self.blank = capture('pads')
            assert self.blank != self.first and self.soft != state['leds']['SOFT2']
            self.old = state['leds']['PAD13']
            self.bright = list(link.lit)
            if not headless:call('host',device='audio',enabled=1)
            call('pad',pad=13,action='down',value=3680)
            call('pad',pad=13,action='pressure',value=2460)
        elif self.stage == 3:
            held = capture('held')
            if not headless:capture('panel','panel')
            assert held != self.blank and link.lit[12]>self.bright[12]
            print('Pad13 peaks',link.peak,'frames',link.audio_frames,flush=True)
            assert link.audio_frames>0
            if not headless:print('Playback meters',call('meters'),'signal',state['host']['signal_frames'],flush=True)
            call('pad',pad=13,action='up',value=0)
        elif self.stage == 4:
            capture('released')
            assert state['leds']['PAD13'] == self.old
            print('Guest page switch, pad press and release via USB passed')
            if not headless:
                assert call('host',device='local_monitor',enabled=1)['local_monitor']
                self.pad8=link.lit[7]
                call('pad',pad=8,action='down',value=400)
                self.stage=4.5
                self.next=now+2
                return
        if self.stage in (4,4.5):
            if not headless:
                assert state['host']['signal_frames']>0 and link.lit[7]>self.pad8
                assert call('meters')['buffered']==0
                call('pad',pad=8,action='up',value=0)
                print('PASS: local pad monitor and simultaneous USB LED response')
                call('host',device='audio',enabled=0)
                assert not call('host',device='local_monitor',enabled=0)['local_monitor']
            self.stage=4
            for pad in range(1,17):
                call('pad',pad=pad,action='down',value=2250)
        elif self.stage == 5:
            capture('chord')
            assert all(a>b for a,b in zip(link.lit,self.bright)),link.lit
            for pad in range(1,17):
                call('pad',pad=pad,action='up',value=0)
            call('button',id='SOFT3',action='tap')
        elif self.stage == 6:
            self.knobs=capture('knobs')
            for n in range(1,9):
                call('turn',encoder=n,delta=n*32)
            call("strip",first=4095,second=0)
            call('strip',first=2050,second=0)
        elif self.stage == 7:
            assert min(link.peak)>0,link.peak
            assert self.knobs!=capture('turned')
            assert state['leds']['STRIP1'] and not state['leds']['STRIP25']
            call('strip',first=0,second=0)
            call('button',id='SOFT8',action='tap')
        elif self.stage==8:
            capture('system')
            print('PASS: all pads, eight knobs, strip, four-channel audio')
            return True
        self.stage += 1
        self.next = now + 2


if __name__ == '__main__':
    args = arguments(panel=True)
    out.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory() as work, (out/'serial.log').open('wb') as log:
        if headless:
            run(*args,check=Demo(),log=log)
            sys.exit(0)
        gui = subprocess.Popen([str(server.APP)],env=dict(os.environ,MPE_SD=work))
        try:
            for _ in range(100):
                if gui.poll() is not None: raise RuntimeError('GUI unavailable')
                try:
                    state=call('state')
                except (RuntimeError,OSError):
                    time.sleep(.1)
                    continue
                if Path(state['host']['sd']).resolve()!=Path(work).resolve():
                    raise RuntimeError('Close other Maschine+ emulator instances first')
                break
            else:
                raise TimeoutError('GUI startup')
            run(*args,check=Demo(),log=log)
        finally:
            gui.terminate()
            gui.wait(timeout=10)
