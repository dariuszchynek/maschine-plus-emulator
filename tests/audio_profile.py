"""Measure fixed wall-time pad loads on an isolated Mac panel. Use a low monitoring level."""
import base64,json,os,subprocess,sys,tempfile,time
from pathlib import Path
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'vm'))
from panel_vm import server,arguments,call,run

class Sweep:
    def __init__(self,out,mode):
        self.out=out
        self.mode=mode
        self.start=time.monotonic()
        self.stage=-1
        self.rows=[]
        self.batch=os.getenv('MPE_PROFILE_BATCH')=='1'
        self.pads=[13,9,10,11,12,14,15,16,1,2,3,4,5,6,7,8]

    def read(self):
        return {**call('state')['host'],**call('meters')}

    def __call__(self,link,now):
        if now-self.start>300:raise TimeoutError(self.stage)
        if self.stage==-1:
            if link and not (link.started and link.received['lcd0'] and link.received['0x81']):return
            print('ready',now-self.start,flush=True)
            if link:call('button',id='SOFT8',action='tap')
            if self.mode=='hybrid':call('host',device='local_monitor',enabled=1)
            call('host',device='audio',enabled=1)
            self.stage=0
            self.next=now+3
            return
        if self.stage%2 and self.first is None:
            if self.read()['signal_frames']>self.before['signal_frames']:
                self.first=round((time.monotonic()-self.t)*1000,2)
        if now<self.next:return
        if not self.stage%2:
            if self.stage==8:
                (self.out/'inspector.png').write_bytes(base64.b64decode(call('capture',target='inspector')['png']))
                call('host',device='audio',enabled=0)
                return True
            self.n=[1,4,8,16][self.stage//2]
            self.before=self.read()
            self.first=None
            if not self.batch:server.exchange('arm_audio',{})
            self.t=time.monotonic()
            if self.batch:server.exchange('profile_pads',dict(count=self.n,down=1))
            else:
                for pad in self.pads[:self.n]:call('pad',pad=pad,action='down',value=700)
            self.next=self.t+2.5
        else:
            end=self.read()
            duration=time.monotonic()-self.t
            if self.batch:server.exchange('profile_pads',dict(count=self.n,down=0))
            else:
                for pad in self.pads[:self.n]:call('pad',pad=pad,action='up',value=0)
            row={k:end[k]-self.before[k] for k in ('usb_frames','signal_frames','frames','underruns','dropped_frames','clipped_frames') }
            row.update(pads=self.n,batch=self.batch,seconds=round(duration,3),first_signal_poll_ms=self.first,usb_fps=round(row['usb_frames']/duration),mode=self.mode)
            for k in ('shared','target','ppm','max_gap_us','first_hid_us','first_usb_us','first_render_us','usb_packets'):
                if k in end:row[k]=end[k]
            self.rows.append(row)
            print(json.dumps(row),flush=True)
            (self.out/'results.json').write_text(json.dumps(self.rows,indent=2))
            if link:
                (self.out/f'{self.n}.png').write_bytes(base64.b64decode(call('capture',target='left')['png']))
            self.next=time.monotonic()+3
        self.stage+=1

if __name__=='__main__':
    mode=sys.argv.pop(1)
    assert mode in ('native','hybrid','guest')
    out=root/'evidence'/'audio06'/sys.argv.pop(1)
    out.mkdir(parents=True,exist_ok=False)
    options=None if mode=='native' else arguments(panel=True)
    with tempfile.TemporaryDirectory() as work,(out/'guest.log').open('wb') as log:
        gui=subprocess.Popen([str(server.APP)],env=dict(os.environ,MPE_SD=work,MPE_AUTOMATED_PANEL="1"))
        try:
            for _ in range(120):
                if gui.poll() is not None:raise RuntimeError('GUI unavailable')
                try:state=call('state')
                except (RuntimeError,OSError):
                    time.sleep(.1)
                    continue
                assert Path(state['host']['sd']).resolve()==Path(work).resolve()
                break
            else:raise TimeoutError('GUI')
            sweep=Sweep(out,mode)
            if options:run(*options,check=sweep,log=log)
            else:
                while not sweep(None,time.monotonic()):time.sleep(.008)
        finally:
            gui.terminate()
            gui.wait(timeout=10)
