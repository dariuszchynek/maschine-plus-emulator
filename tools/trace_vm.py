"""Inject pad wire reports at a fixed cadence into the guest, independently of the UI."""
from pathlib import Path
import base64
import sys
import time
from compare_trace import packets,compare
from verify_wire import verify

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'vm'))
from panel_vm import server,arguments,call,run

class Trace:
    def __init__(self,path,folder):
        self.data=iter(packets(path))
        self.start=time.monotonic()
        self.page=False
        self.finish=None
        self.sent=0
        self.folder=folder

    def __call__(self,link,now):
        if now-self.start>300:raise TimeoutError('No demo or incomplete trace')
        if not (link.started and link.received['0x80'] and link.received['0x81']):return
        if not self.page:
            call('button',id='SOFT2',action='tap')
            self.page=True
            self.after=now+1.5
            return
        if now<self.after or link.raw:return
        if self.finish is None:
            data=next(self.data,None)
            if data is not None:
                link.raw.append(data)
                self.sent+=1
                return
            self.finish=now+3
        if now<self.finish:return
        link.flush()
        self.folder.joinpath('result.png').write_bytes(base64.b64decode(call('capture',target='left')['png']))
        print('Sent',self.sent,'pad reports. Inspect the hit count in result.png.')
        return True

if __name__=='__main__':
    source=Path(sys.argv.pop(1))
    print(compare(source))
    dest=root/'evidence'/'wire'
    dest.mkdir(parents=True,exist_ok=True)
    server.use_headless()
    options=arguments(panel=True)
    with (dest/'serial.log').open('wb') as log:
        run(*options,check=Trace(source,dest),log=log)
    if options[3]:  # Demo Lab prints pad transitions on the serial console.
        verify(source,dest/'serial.log')
