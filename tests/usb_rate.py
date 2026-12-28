"""Feed digital silence from guest ALSA without the Python demo or a GUI."""
import mmap,os,select,socket,struct,subprocess,sys,tempfile,time
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'vm'))
import nativeos
from panel_vm import arguments

script=b"""
mount -t proc proc /proc
mount -t sysfs sys /sys
mount -t devtmpfs dev /dev 2>/dev/null || true
modprobe snd-usb-audio
sleep 1
python3 - <<'GUEST'
from ctypes import *
import time
lib=CDLL('libasound.so.2')
pcm=c_void_p()
assert lib.snd_pcm_open(byref(pcm),b'hw:0',0,0)==0
assert lib.snd_pcm_set_params(pcm,lib.snd_pcm_format_value(b'S32_LE'),3,4,48000,0,85000)==0
buf=create_string_buffer(512*16)
start=time.monotonic()
errors=n=0
while time.monotonic()-start<8:
    rc=lib.snd_pcm_writei(pcm,buf,512)
    if rc<0:
        errors+=1
        assert lib.snd_pcm_recover(pcm,rc,1)>=0
    else:n+=rc
print('GUEST'+'-RATE',n,errors,flush=True)
lib.snd_pcm_close(pcm)
GUEST
echo DONE''MPE
"""

def measure(base,binary,bios):
    with tempfile.TemporaryDirectory(dir='/tmp') as tmp,socket.socket(socket.AF_UNIX) as bus:
        path=tmp+'/usb'
        bus.bind(path)
        bus.listen(1)
        bus.settimeout(15)
        cmd=nativeos.command(base,'shell')
        cmd[0]=str(binary)
        if bios:cmd+=['-L',str(bios)]
        cmd+=['-device','qemu-xhci,id=xhci','-device','usb-maschine-plus,bus=xhci.0']
        audio=tmp+'/mpe.pcm'
        with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,
            env=dict(os.environ,MPE_BUS=path,MPE_PCM=audio)) as vm:
            try:
                conn,_=bus.accept()
                with conn,open(audio,'rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as busmap:
                    start=time.monotonic()
                    sent=False
                    log=b''
                    while time.monotonic()-start<75:
                        if select.select([vm.stdout],[],[],.1)[0]:
                            chunk=os.read(vm.stdout.fileno(),65536)
                            if not chunk:break
                            log+=chunk
                            if not sent and b'sh-5.1# ' in log:
                                vm.stdin.write(script)
                                vm.stdin.flush()
                                sent=True
                            if b'DONEMPE' in log:break
                    print(log[-550:].decode(errors='replace'))
                    frames,packets,lost,last,gap=struct.unpack_from('=5Q',busmap,8)
                    print('frames',frames,'packets',packets,'nominal_fps',frames/8,'max_gap_us',gap)
                    assert b'GUEST-RATE' in log and frames and frames==48*packets
            finally:
                vm.terminate()
                vm.wait(timeout=10)

if __name__=='__main__':measure(*arguments())
