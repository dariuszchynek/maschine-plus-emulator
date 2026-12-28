"""Run an offline NativeOS guest with the Maschine+ emulator USB device."""
import argparse
import mmap
import struct
import array
import base64
import collections
import os
from pathlib import Path
import socket
import select
import subprocess
import sys
import tempfile
import threading
import time

import nativeos
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'devices'))
sys.path.insert(0, str(ROOT/'mcp'))
from display import Displays
import server


def call(name, **args):
    try:
        return server.call('mp_'+name, args)
    except socket.timeout:
        if name not in ('rgb565','state','events','report'):
            raise
        print('Retrying panel operation',name,flush=True)
        return server.call('mp_'+name, args)


class PanelLink:
    def __init__(self,stats=None):
        self.stats=stats
        self.display = Displays()
        self.reports = {}
        self.pending = {}
        self.midi = collections.deque(maxlen=128)
        self.raw = collections.deque(maxlen=128)
        self.lock = threading.Lock()
        self.received = collections.Counter()
        self.started = False
        self.error = None
        self.lit = [0]*16
        self.sent = 0
        self.peak = [0]*4
        self.audio_frames = 0
        self.pcm = bytearray()
        self.audio_lost = 0

    def receive(self, conn):
        try:
            with conn.makefile('rb') as f:
                while True:
                    header = f.read(4)
                    if len(header) != 4:
                        raise EOFError('Guest disconnected')
                    ep = header[0]
                    size = int.from_bytes(header[1:], 'big')
                    if size > 1<<20:
                        raise ValueError('Oversized USB transfer')
                    data = f.read(size)
                    if len(data) != size:
                        raise EOFError('Short USB transfer')
                    if not data:
                        continue
                    with self.lock:
                        if ep == 2:
                            screen = self.display.update(data)
                            self.pending[screen] = None
                            self.received['lcd'+str(screen)] += 1
                        elif ep == 4:
                            if size%4 or size>512:
                                raise ValueError('Invalid MIDI transfer')
                            self.midi.append(data.hex())
                            self.received['midi'] += size//4
                        elif ep == 3:
                            if size%16:
                                raise ValueError('Unaligned USB audio')
                            pcm = array.array('i',data)
                            if sys.byteorder!='little':
                                pcm.byteswap()
                            self.audio_frames += size//16
                            if len(self.pcm)+size<=16384*16:
                                self.pcm.extend(data)
                            else:
                                self.audio_lost += size//16
                            for ch in range(4):
                                self.peak[ch] = max(self.peak[ch],max(map(abs, pcm[ch::4])))
                        elif ep == 1:
                            if data[:4] == b'\xf4\x01\x40\x02':
                                self.started = True
                                print('USB standalone mode', flush=True)
                            elif (data[0],size) in ((128,63),(129,42)):
                                self.reports[data[0]] = data
                                self.pending[data[0]] = data
                                if data[0]==129:
                                    for slot in range(16):
                                        if data[26+(slot^12)]&2:
                                            self.lit[slot] += 1
                            self.received[hex(data[0])] += 1
        except Exception as exc:
            self.error = exc

    def flush(self):
        if self.stats is not None:
            # Read counters only. The audio payload never enters Python.
            self.audio_frames=struct.unpack_from('=Q',self.stats,8)[0]
            self.peak=list(struct.unpack_from('=4I',self.stats,56))
        if self.error:
            raise self.error
        with self.lock:
            midi=list(self.midi)
            self.midi.clear()
            pcm = self.pcm
            self.pcm = bytearray()
            todo = self.pending
            self.pending = {}
            for key in todo:
                if key < 2:
                    todo[key] = bytes(self.display.pixels[key])
        for packet in midi:
            server.exchange("midiout",dict(hex=packet))
        if pcm:
            call('pcm',pair=0,data=base64.b64encode(pcm).decode())
        for key,data in todo.items():
            if key < 2:
                call('rgb565',screen=key,data=base64.b64encode(data).decode())
            else:
                call('report',hex=data.hex())

    def run(self, conn, child, check=None):
        seq = call('state')['seq']
        rx = threading.Thread(target=self.receive,args=(conn,),daemon=True)
        rx.start()
        redraw = 0
        ready = False
        try:
            while child.poll() is None:
                now = time.monotonic()
                if now >= redraw:
                    self.flush()
                    redraw = now + 1/30
                if self.started and not ready:
                    state = call('state')
                    seq = state['seq']
                    conn.sendall(bytes.fromhex(state['controls_hex']).ljust(64,b'\0'))
                    ready = True
                if ready:
                    if self.raw:
                        raw=self.raw.popleft()
                        if not 1<=len(raw)<=64 or raw[0]!=2:
                            raise ValueError('Expected pad report')
                        conn.sendall(raw.ljust(64,b'\0'))
                        self.sent+=1
                    batch = call('events',since=seq)
                    if batch['lost']:
                        raise RuntimeError('Input queue overflow')
                    for ev in batch['events']:
                        payload = bytes.fromhex(ev['hex'])
                        if len(payload) not in (42,64):
                            raise ValueError('Invalid panel report')
                        conn.sendall(payload.ljust(64,b'\0'))
                        self.sent += 1
                    seq = batch['seq']
                if check and check(self,now):
                    return
                time.sleep((.002 if self.stats is not None else .008) if ready else .02)
            if child.returncode or check:
                raise RuntimeError(f'VM exited with {child.returncode}')
        finally:
            print('USB OUT',dict(self.received),'IN',self.sent,'audio',self.audio_frames,'peaks',self.peak,flush=True)


def serial_start(child,log,efi):
    """Synchronize with the guest shell or the EFI payload's serial prompt."""
    serial=child.stdout
    def expect(*markers):
        end=time.monotonic()+75
        tail=b''
        while time.monotonic()<end:
            if not select.select([serial],[],[],1)[0]:
                continue
            chunk=os.read(serial.fileno(),16384)
            if not chunk:
                raise RuntimeError('Early guest exit')
            log.write(chunk)
            log.flush()
            tail=(tail+chunk)[-8192:]
            if any(marker in tail for marker in markers):
                return tail
        raise TimeoutError('No guest response: '+repr(markers))

    if efi:
        prompt=b'barebox EFI payload:/'
        response=expect(prompt)
        if b'unknown.1/boot/bzImage' not in response:
            raise RuntimeError('Unexpected barebox startup')
        for command in (b'PARTITION_A=usbdisk0.1', b'boot application'):
            time.sleep(.15)
            for char in command+b'\r':
                child.stdin.write(bytes([char]))
                child.stdin.flush()
                time.sleep(.008)
            response=expect(prompt,b'Loading MS-DOS executable')
            if command not in response or b'No such file' in response:
                raise RuntimeError('Barebox command failed: '+repr(command))
        if b'Loading MS-DOS executable' not in response:
            raise RuntimeError('Barebox did not load kernel')
    else:
        expect(b'sh-5.1# ')
        block=b"""
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev 2>/dev/null || true
mount -t tmpfs tmpfs /run
mount -t tmpfs tmpfs /tmp
mkdir -p /dev/shm
mount -t tmpfs tmpfs /dev/shm
modprobe snd-usb-audio
modprobe ni_mh1071_display
sleep 1
cat /proc/asound/cards /sys/class/graphics/fb*/name
/usr/bin/ni-maschine-plus-demo --buffer 2048
"""
        frames=int(os.getenv("MPE_LAB_BUFFER","2048"))
        if frames not in (256,512,1024,2048,4096,8192):raise ValueError('Invalid Lab buffer')
        child.stdin.write(block.replace(b'--buffer 2048',f'--buffer {frames}'.encode()))
    child.stdin.flush()
    def drain():
        while True:
            data=os.read(serial.fileno(),16384)
            if not data:
                return
            log.write(data)
            log.flush()
    threading.Thread(target=drain,daemon=True).start()


def run(directory, binary, bios, lab=False, card=None, efi=False, check=None, log=None, checkpoint=None):
    cmd = nativeos.command(directory,'efi' if efi else 'shell' if lab else 'system')
    cmd[0] = str(binary)
    if lab:
        cores=os.getenv('MPE_LAB_CORES','2')
        if cores not in ('1','2','4'):raise ValueError('Invalid CPU count')
        cmd[cmd.index('-smp')+1]=cores
        cache=os.getenv('MPE_TCG_CACHE')
        if cache:
            if cache not in ('64','128','512'):raise ValueError('Expected 64, 128 or 512 MiB cache')
            cmd[cmd.index('-machine')+1]='q35'
            cmd.extend(['-accel','tcg,tb-size='+cache])
    if bios:
        cmd.extend(['-L',str(bios)])
    if not efi: cmd.extend(['-device','qemu-xhci,id=xhci'])
    cmd.extend(['-device','usb-maschine-plus,bus=xhci.0'])
    if card:
        cmd.extend(nativeos.card_args(card))
    with tempfile.TemporaryDirectory(dir='/tmp') as tmp, socket.socket(socket.AF_UNIX) as bus:
        if checkpoint is not None:
            if not lab or card or efi or not check:
                raise ValueError('Checkpoints require a Lab test without external storage')
            checkpoint.path = tmp+'/qmp'
            cmd.extend(['-qmp','unix:'+checkpoint.path+',server=on,wait=off'])
        path = tmp+'/panel'
        bus.bind(path)
        bus.listen(1)
        bus.settimeout(12)
        env=dict(os.environ,MPE_BUS=path)
        env.pop('MPE_PCM',None)
        audio=Path(tmp)/'mpe.pcm'
        if sys.platform=='darwin' and not call('state')['host'].get('headless') and os.getenv('MPE_AUDIO')!='legacy':
            env['MPE_PCM']=str(audio)
        with subprocess.Popen(cmd,env=env,
                              stdin=subprocess.PIPE if check or lab or efi or not sys.stdin.isatty() else None,
                              stdout=subprocess.PIPE if lab or efi else log) as child:
            try:
                conn,_ = bus.accept()
                with conn:
                    if lab or efi:
                        serial_start(child,log or sys.stdout.buffer,efi)
                    stats=None
                    if audio.exists():
                        with audio.open('rb') as f:
                            stats=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
                        server.exchange('guest',dict(enabled=1,bus=str(audio)))
                        audio.unlink()
                        print('PCM shared memory enabled',flush=True)
                    else:
                        call('guest',enabled=1)
                    try:
                        PanelLink(stats).run(conn,child,check)
                    finally:
                        if stats is not None:stats.close()
                        try:
                            call('guest',enabled=0)
                        except (OSError,RuntimeError):
                            pass
            finally:
                if child.poll() is None:
                    child.terminate()
                    try:
                        child.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        child.kill()


def arguments(panel=False):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path)
    parser.add_argument('--binary',type=Path,required=True)
    parser.add_argument('--bios',type=Path)
    if panel:
        modes=parser.add_mutually_exclusive_group()
        modes.add_argument('--efi',action='store_true',help='Use EDK II and the guest barebox USB loader')
        modes.add_argument('--lab',action='store_true',help='Minimal guest with a longer demo audio buffer')
        parser.add_argument('--card',type=Path,help='Optional raw USB storage image, ephemeral writes')
    args = parser.parse_args()
    base = args.directory.resolve(),args.binary.resolve(),args.bios
    return base+(args.lab,args.card,args.efi) if panel else base


class LabMenu:
    def __init__(self):
        from checkpoint import Checkpoint
        self.slot = Checkpoint()
        self.next = 0

    def __call__(self, link, now):
        if now < self.next or not link.started:
            return
        self.next = now + .15
        action = server.exchange('lab_status',dict(status='poll'))['request']
        if not action:
            return
        state = call('state')
        if set(state['held']) - {'DC_PRESENT'} or any(state['velocity']) or any(state['strip']):
            server.exchange('lab_status',dict(status='busy'))
            return
        self.slot.apply(link,state,restore=action==6)
        server.exchange('lab_status',dict(status='done'))
        print('Lab checkpoint',action,round(time.monotonic()-now,3),'s',flush=True)


if __name__ == '__main__':
    menu = '--menu-checkpoint' in sys.argv
    if menu:sys.argv.remove('--menu-checkpoint')
    args = arguments(panel=True)
    call('state')
    try:
        # Keep serial input open for sessions started without a terminal.
        if menu:
            handler = LabMenu()
            run(*args,check=handler,checkpoint=handler.slot)
        else:
            run(*args)
    except KeyboardInterrupt:
        pass
