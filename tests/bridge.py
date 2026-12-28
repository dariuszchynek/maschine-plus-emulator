"""Measure equal, low-level PCM pulses through both Mac playback paths, without a guest."""
import ctypes as c
import json,mmap,os,socket,statistics,subprocess,sys,tempfile,threading,time
from pathlib import Path
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'vm'))
from panel_vm import server,call,PanelLink
lib=c.CDLL(str(root/'out/packet.so'))
lib.mpe_init.argtypes=[c.c_void_p]
lib.mpe_init.restype=c.c_size_t
lib.mpe_packet.argtypes=[c.c_void_p,c.c_char_p]
lib.mpe_packet.restype=c.c_uint64
pulse=(b'\0\0\x80\0'*4+b'\0\0\x80\xff'*4)*24
quiet=bytes(768)

def trial(folder,shared):
    name=folder/'mpe.pcm'
    stop=threading.Event()
    request=threading.Event()
    stamps=[]
    link=PanelLink()
    a,b=socket.socketpair()
    with a,b,name.open('x+b') as file:
        os.fchmod(file.fileno(),0o600)
        file.truncate(lib.mpe_init(None))
        with mmap.mmap(file.fileno(),0) as mem:
            address=c.addressof(c.c_char.from_buffer(mem)) if shared else None
            if shared:lib.mpe_init(address)
            def produce():
                tick=time.monotonic()
                while not stop.is_set():
                    data=pulse if request.is_set() else quiet
                    t=lib.mpe_packet(address,data)
                    if data is pulse:
                        stamps.append(t)
                        request.clear()
                    if not shared:a.sendall(b'\x03\x00\x03\x00'+data)
                    tick+=.001
                    time.sleep(max(0,tick-time.monotonic()))
            def flush():
                while not stop.is_set():
                    start=time.monotonic()
                    link.flush()
                    stop.wait(max(0,start+1/30-time.monotonic()))
            workers=[threading.Thread(target=produce)]
            if not shared:workers.extend([threading.Thread(target=link.receive,args=(b,)),threading.Thread(target=flush)])
            server.exchange('guest',dict(enabled=1,**({'bus':str(name)} if shared else {})))
            try:
                if shared:
                    try:call('pcm',pair=0,data='AAAAAAAAAAAAAAAAAAAAAA==')
                    except ValueError as exc:assert 'owns' in str(exc)
                    else:raise AssertionError('Conflicting PCM writer accepted')
                call('host',device='audio',enabled=1)
                for w in workers:w.start()
                time.sleep(.65)
                samples=[]
                for i in range(24):
                    arm=server.exchange('arm_audio',{})['armed_us']
                    request.set()
                    time.sleep(.65+.007*(i%7))
                    render=call('meters')['first_render_us']
                    if render and len(stamps)==i+1:
                        samples.append(round((render+arm-stamps[-1])/1000,3))
                meters=call('meters')
                assert meters['shared']==shared
                print(json.dumps(dict(shared=shared,observed=len(samples),ms=samples,
                      median=statistics.median(samples),p95=sorted(samples)[int(.95*(len(samples)-1))],
                      underruns=meters['underruns'],silent_trim=meters['silent_trim'],lost=meters['dropped_frames'])),flush=True)
                assert min(samples)>=0
                if shared:assert len(samples)==24
            finally:
                stop.set()
                workers[0].join(timeout=2)
                a.shutdown(socket.SHUT_WR)
                for w in workers[1:]:w.join(timeout=3)
                call('guest',enabled=0)
    name.unlink()

if __name__=='__main__':
    with tempfile.TemporaryDirectory() as work:
        gui=subprocess.Popen([str(server.APP)],env=dict(os.environ,MPE_SD=work,MPE_AUTOMATED_PANEL='1'))
        try:
            for _ in range(120):
                try:state=call('state')
                except (RuntimeError,OSError):
                    time.sleep(.1)
                    continue
                assert Path(state['host']['sd']).resolve()==Path(work).resolve()
                break
            else:raise TimeoutError('No fresh GUI')
            for shared in (False,True):trial(Path(work),shared)
        finally:
            gui.terminate()
            gui.wait(timeout=10)
