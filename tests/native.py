"""Start our own diagnostic GUI and stop only the spawned process."""
from pathlib import Path
import base64
import sys
import subprocess
import time
import tempfile
import threading
import wave
import os

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'mcp'))
import server
sys.path.insert(0,str(root/"tools"))
import session

def run():
    with tempfile.TemporaryDirectory() as work:
        with wave.open(str(Path(work)/'PAD16.wav'),'wb') as wav:
            wav.setparams((1,2,48000,0,'NONE',''))
            wav.writeframes((b'\x00\x01'*48+b'\x00\xff'*48)*120)
        child=subprocess.Popen([str(server.APP)],env=dict(os.environ,MPE_SD=work))
        try:
            for _ in range(100):
                if child.poll() is not None:
                    raise RuntimeError('Maschine+ emulator exited. Close other instances first.')
                try:
                    state=server.call('mp_state',{})
                except (OSError, RuntimeError):
                    time.sleep(.1)
                    continue
                if Path(state['host']['sd']).resolve()!=Path(work).resolve():
                    raise RuntimeError('Refusing to drive another instance')
                break
            else:
                raise TimeoutError('No socket')
            for name in ('smoke','extended','capture'):
                subprocess.run([sys.executable,'-B',str(root/'tests'/f'{name}.py')],check=True,timeout=90)
            server.call('mp_reset',{})
            server.call('mp_checkpoint',dict(action='save'))
            def play():
                time.sleep(.15)
                server.call("mp_sequence",{"steps":[
                    dict(op="button",id="SHIFT",action="down"),
                    dict(op="turn",encoder=3,delta=-15),
                    dict(op="strip",first=1700,second=3123),
                    dict(op="pad",pad=16,action="down",value=992,delay_ms=45),
                    dict(op="pad",pad=16,action="pressure",value=1830),
                    dict(op="pad",pad=16,action="up",value=0),
                    dict(op="analog",channel=2,value=904),
                    dict(op="button",id="SHIFT",action="up")]})
            player=threading.Thread(target=play)
            player.start()
            doc=session.record(.8)
            player.join()
            expected=server.call("mp_state",{})
            assert len(doc['events'])==8,doc
            server.call('mp_checkpoint',dict(action='restore'))
            count,late=session.replay(doc)
            assert server.call("mp_state",{})['controls_hex']==expected['controls_hex']
            print("Replayed",count,"events, worst scheduling delay",round(late*1000,3),"ms")
            server.call('mp_reset',{})
            server.call('mp_host',dict(device='audio',enabled=1))
            try:
                server.call('mp_pad',dict(pad=16,action='tap',value=4095))
                for _ in range(100):
                    meters=server.call('mp_meters',{})
                    if meters['peak']>0: break
                    time.sleep(.005)
                assert meters['loaded_pad_mask']==1<<15 and abs(meters['peak']-1/128)<1e-5,meters
                assert meters['clipped_frames']==0
                print('WAV pad 16',meters)
            finally:
                server.call('mp_host',dict(device='audio',enabled=0))
            server.call('mp_guest',dict(enabled=1))
            try:
                data=server.call('mp_capture',dict(target='left'))['png']
                (root/'evidence'/'waiting.png').write_bytes(base64.b64decode(data))
                server.call('mp_host',dict(device='audio',enabled=1))
                assert server.call('mp_host',dict(device='local_monitor',enabled=1))['local_monitor']
                server.call('mp_pad',dict(pad=16,action='tap',value=4095))
                time.sleep(.15)
                state=server.call('mp_state',{})['host']
                assert state['signal_frames']>0 and state['audio']
                assert server.call('mp_meters',{})['loaded_pad_mask']==1<<15
                assert not server.call('mp_host',dict(device='local_monitor',enabled=0))['local_monitor']
                assert server.call('mp_meters',{})['loaded_pad_mask']==0
                server.call('mp_host',dict(device='local_monitor',enabled=1))
            finally:
                state=server.call('mp_guest',dict(enabled=0))
                assert not any(state[k] for k in ('guest','audio','local_monitor'))
            print('PASS: local WAV monitor selection, USB routing and detach reset')
        finally:
            if child.poll() is None: child.terminate()
            child.wait(timeout=10)

if __name__=='__main__':
    run()
