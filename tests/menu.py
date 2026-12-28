"""Boot and stop through the native menu's shared controller, without switching apps."""
from pathlib import Path
import tempfile
import os
import subprocess
import sys
import time

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'mcp'))
import server

mode=sys.argv[1]
assert mode in ('system','lab','efi')
with tempfile.TemporaryDirectory() as work:
    child=subprocess.Popen([str(server.APP)],env=dict(os.environ,MPE_SD=work,MPE_ALLOW_VM='1'))
    try:
        for i in range(120):
            try:
                state=server.call('mp_state',{})
            except (OSError,RuntimeError):
                time.sleep(.1)
                continue
            assert Path(state['host']['sd']).resolve()==Path(work).resolve()
            break
        else:
            raise TimeoutError('No fresh GUI')
        assert server.exchange('vm',dict(action=mode))['running']
        start=time.monotonic()
        try:
            while time.monotonic()-start<300:
                state=server.call('mp_state',{})
                if not server.exchange('vm',dict(action='status'))['running']:
                    raise RuntimeError('VM exited early')
                if state['host']['usb_frames'] and state['custom_lcd'][0]:
                    print('Native session received audio and LCD after',round(time.monotonic()-start,1),'s')
                    break
                time.sleep(.5)
            else:
                raise TimeoutError('No LCD/audio')
            if mode=='lab':
                def wait_for(check):
                    end=time.monotonic()+25
                    while time.monotonic()<end:
                        if check():return
                        time.sleep(.1)
                    raise TimeoutError('Lab checkpoint test')
                def status():
                    return server.exchange('vm',dict(action='status'))
                def panel():
                    return server.call('mp_state',{})
                def checkpoint(op):
                    assert server.exchange('vm',dict(action=op))['pending']
                    wait_for(lambda:not status()['pending'])
                def pads():
                    server.call('mp_button',dict(id='SOFT2',action='tap'))
                    wait_for(lambda:panel()['leds']['SOFT2']&2)
                wait_for(lambda:panel()['leds']['SOFT2']==124)
                server.call('mp_pad',dict(pad=4,action='down',value=2800))
                checkpoint('save')
                assert not status()['saved']
                server.call('mp_pad',dict(pad=4,action='up',value=0))
                time.sleep(2)
                checkpoint('save')
                assert status()['saved']
                pads()
                server.call('mp_turn',dict(encoder=1,delta=75))
                assert panel()['knobs'][0]==75
                time.sleep(2)
                checkpoint('restore')
                assert panel()['knobs'][0]==0 and panel()['leds']['SOFT2']==124
                pads()
                server.call('mp_pad',dict(pad=12,action='down',value=3000))
                wait_for(lambda:panel()['leds']['PAD12']&2)
                server.call('mp_pad',dict(pad=12,action='up',value=0))
                wait_for(lambda:not panel()['leds']['PAD12']&2)
                print('PASS: Lab menu rejects held pads, restores controls and continues USB')

        finally:
            server.exchange('vm',dict(action='stop'))
        for _ in range(100):
            if not server.exchange('vm',dict(action='status'))['running']:
                break
            time.sleep(.1)
        state=server.call('mp_state',{})
        assert not state['host']['guest'] and not any(state['custom_lcd'])
        assert not server.exchange('vm',dict(action='status'))['running']
        print('PASS: native VM controller boot and cleanup',mode)
    finally:
        child.terminate()
        child.wait(timeout=10)
