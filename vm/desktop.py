"""Portable Qt 5.15 / 6 desktop. Optional guest, LCD and HID, no audio output."""
import ctypes as c
from pathlib import Path
import sys
import time
from panel_vm import server,arguments,run,call
from headless import Backend


class Desktop(Backend):
    def __init__(self,guest):
        super().__init__('desktop.so')
        self.lib.mpe_frame.argtypes=[c.c_int,c.c_char_p]
        self.lib.mpe_frame.restype=None
        self.lib.mpe_window.restype=None
        self.lib.mpe_close.restype=None
        self.lib.mpe_capture.argtypes=[c.c_char_p]
        self.lib.mpe_window(int(guest))
        self.updated=time.monotonic()
        self.page=False

    def exchange(self,op,args,launch=False):
        result=super().exchange(op,args,launch)
        if op=='rgb565':
            slot=args['screen']
            self.lib.mpe_frame(slot,self.frames[slot][1])
        return result

    def tick(self):
        if not self.lib.mpe_tick():
            raise KeyboardInterrupt

    def preview(self,path):
        if not self.lib.mpe_capture(str(path).encode()):
            raise RuntimeError('Cannot write preview')


def main():
    preview='--preview' in sys.argv
    if preview:sys.argv.remove('--preview')
    config=arguments(panel=True) if len(sys.argv)>1 else None
    window=Desktop(bool(config))
    server.use_headless(window)
    out=Path(__file__).resolve().parents[1]/'evidence'
    if preview:out.mkdir(exist_ok=True)
    try:
        if config:
            start=time.monotonic()
            def check(link,now):
                if preview and now-start>300:
                    raise TimeoutError("No complete guest response for preview")
                if now-window.updated>=1/30:
                    window.tick()
                    window.updated=now
                if preview and link.started and link.received['0x81'] and link.audio_frames>0:
                    if not window.page:
                        call('button',id='SOFT2',action='tap')
                        window.page=now
                        window.previous=link.received['lcd0']
                        window.hit=None
                    elif window.hit is None and window.state()['leds']['SOFT2']&2 and link.received['lcd0']>window.previous:
                        window.hit=now
                        window.previous=link.received['lcd0']
                        call('pad',pad=10,action='down',value=3300)
                    elif window.hit and now-window.hit>1 and link.received['lcd0']>window.previous and link.lit[9]:
                        link.flush()
                        window.preview(out/'desktop-vm.png')
                        call('pad',pad=10,action='up',value=0)
                        return True
            run(*config,check=check)
        elif preview:
            for n in range(1,9):call('turn',encoder=n,delta=n*100)
            call('pad',pad=9,action='down',value=3230)
            call('strip',first=2470,second=0)
            window.tick()
            window.preview(out/'desktop.png')
        else:
            while True:
                window.tick()
                time.sleep(1/40)
    except KeyboardInterrupt:
        pass
    finally:
        window.lib.mpe_close()


if __name__=='__main__':main()
