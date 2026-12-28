"""Loop a note through ALSA rawmidi and verify a storage signature inside a disposable VM."""
from pathlib import Path
import tempfile
import socket
import os
import subprocess
import threading
import time
import sys
import select

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'vm'))
import nativeos
from panel_vm import arguments

# Executed only in the guest on its ephemeral overlay.
SCRIPT = r"""
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev 2>/dev/null || true
modprobe snd-usb-audio
sleep 1
cat /proc/asound/cards
cat /proc/asound/card0/stream0
ls /dev/snd
python3 - <<'GUEST'
import os
with open('/dev/sdb','r+b',buffering=0) as disk:
    assert disk.read(16)==b'MPE-CARD-0123456'
    disk.seek(0)
    assert disk.write(b'MPE-EPHEMERAL-12')==16
    os.fsync(disk.fileno())
with open('/dev/sdb','rb') as disk:
    assert disk.read(16)==b'MPE-EPHEMERAL-12'
print('OVERLAY-'+'PASS')
GUEST
python3 -c 'import os; fd=os.open("/dev/snd/midiC0D0",os.O_RDWR);print("MPE-"+"READY",flush=True);os.write(fd,bytes([144,48,115]));print("RECEIVED-"+os.read(fd,3).hex(),flush=True)'
"""


def test(base,binary,bios):
    with tempfile.TemporaryDirectory(dir='/tmp') as tmp,socket.socket(socket.AF_UNIX) as bus:
        path=tmp+'/usb'
        bus.bind(path)
        bus.listen(1)
        bus.settimeout(8)
        sd=Path(tmp)/'card.img'
        with sd.open('xb') as f:
            f.write(b'MPE-CARD-0123456\n')
            f.truncate(64*1024*1024)
        cmd=nativeos.command(base,'shell')
        cmd[0]=str(binary)
        if bios: cmd+=['-L',str(bios)]
        cmd+=['-device','qemu-xhci,id=xhci','-device','usb-maschine-plus,bus=xhci.0']
        cmd+=nativeos.card_args(sd)
        with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                              env=dict(os.environ,MPE_BUS=path)) as vm:
            try:
                conn,_=bus.accept()
                midi=bytearray()
                def receive():
                    with conn.makefile('rb') as f:
                        while header:=f.read(4):
                            data=f.read(int.from_bytes(header[1:],'big'))
                            if header[0]==4:
                                midi.extend(data)
                                print('USB MIDI OUT',data.hex(),flush=True)
                threading.Thread(target=receive,daemon=True).start()
                start=time.monotonic()
                sent=ready=False
                log=bytearray()
                while time.monotonic()-start<70 and vm.poll() is None:
                    if select.select([vm.stdout],[],[],.2)[0]:
                        data=os.read(vm.stdout.fileno(),16384)
                        sys.stdout.buffer.write(data)
                        sys.stdout.flush()
                        log.extend(data)
                    if not sent and b'# ' in log[-50:] and b'init' in log:
                        vm.stdin.write(SCRIPT.encode())
                        vm.stdin.flush()
                        sent=True
                    if not ready and b'MPE-READY' in log:
                        time.sleep(.5)  # let ALSA submit the first bulk IN transfer
                        conn.sendall(bytes.fromhex('7f 09 90 40 77').ljust(64,b'\0'))
                        ready=True
                    if b'RECEIVED-904077' in log and bytes.fromhex('09903073') in midi:
                        assert b'OVERLAY-PASS' in log
                        with sd.open('rb') as original:
                            assert original.read(16)==b'MPE-CARD-0123456'
                        print('PASS: isolated storage and bidirectional rawmidi')
                        return
                raise TimeoutError('No complete USB loopback')
            finally:
                vm.terminate()
                vm.wait(timeout=10)


if __name__=='__main__':
    test(*arguments())
