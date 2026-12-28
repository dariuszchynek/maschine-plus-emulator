"""Standard-library frontend for the shared C++ panel. No AppKit or audio I/O."""
import array
import base64
import ctypes as c
from pathlib import Path
import struct
import sys
import zlib

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'devices'))
import panel


def png(raw):
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    scan=b''.join(b'\0'+raw[i:i+1440] for i in range(0,len(raw),1440))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',480,272,8,2,0,0,0))+
            chunk(b'IDAT',zlib.compress(scan,1))+chunk(b'IEND',b''))


class Backend:
    unsupported={'mp_pointer','mp_host','mp_layout','mp_checkpoint','mp_meters'}

    def __init__(self,library="panel.so"):
        self.lib=c.CDLL(str(root/'out'/library))
        self.lib.mpe_error.restype=c.c_char_p
        self.lib.mpe_event.restype=c.c_char_p
        self.lib.mpe_sequence.restype=c.c_uint64
        self.lib.mpe_input.argtypes=[c.c_char_p,c.c_char_p,c.c_int,c.c_int,c.c_int]
        self.lib.mpe_output.argtypes=[c.c_char_p,c.c_uint]
        self.lib.mpe_event.argtypes=[c.c_uint64,c.c_void_p,c.POINTER(c.c_int),c.POINTER(c.c_int),c.POINTER(c.c_int64)]
        self.guest=False
        self.frames=[None,None]
        self.audio=0
        self.midi=[]
        self.input('reset')
        self.table=[bytes(((v>>11)*255//31,((v>>5)&63)*255//63,(v&31)*255//31)) for v in range(65536)]

    def check(self,rc):
        if rc:
            raise ValueError(self.lib.mpe_error().decode())

    def input(self,op,a=0,b=0,d=0,name=''):
        self.check(self.lib.mpe_input(op.encode(),name.encode(),a,b,d))

    def state(self):
        ctrl,led,values=(c.c_uint8*42)(),(c.c_uint8*103)(),(c.c_int*33)()
        self.lib.mpe_state(ctrl,led,values)
        x=panel.controls(bytes(ctrl))
        return dict(seq=self.lib.mpe_sequence(),controls_hex=bytes(ctrl).hex(),
                    velocity=values[:16],pressure=values[16:32],page=values[32],
                    analog=[x.pedal,x.mic,x.phones,x.line],knobs=list(x.knobs),wheel=x.encoder,
                    held=[k for k in panel.BITS if k in x.active],strip=list(x.fingers),
                    leds=dict(zip(panel.LAMPS,led)),custom_lcd=[x is not None for x in self.frames],
                    host=dict(guest=self.guest,audio=False,midi=False,usb_frames=self.audio,
                              midi_last=self.midi[-1] if self.midi else '',headless=True))

    def events(self,since):
        latest=self.lib.mpe_sequence()
        result=[]
        raw=(c.c_uint8*64)()
        count,value,stamp=c.c_int(),c.c_int(),c.c_int64()
        for seq in range(max(latest-255,since+1),latest+1):
            name=self.lib.mpe_event(seq,raw,c.byref(count),c.byref(value),c.byref(stamp))
            if name:
                result.append(dict(seq=seq,control=name.decode(),value=value.value,us=stamp.value,
                                   hex=bytes(raw[:count.value]).hex()))
        return dict(events=result,seq=latest,lost=bool(result and result[0]['seq']>since+1))

    def exchange(self,op,a,launch=False):
        if op=='state': return self.state()
        if op=='events': return self.events(a['since'])
        if op=='capture':
            if a['target']=='panel':
                raise ValueError('Headless capture supports left and right only')
            frame=self.frames[int(a['target']=='right')]
            if frame is None: raise ValueError('No framebuffer submitted yet')
            return {'png':base64.b64encode(png(self.decode(frame))).decode()}
        if op=='guest':
            self.guest=bool(a['enabled'])
            self.audio=0
            return self.state()['host']
        if op=='button':
            if a['action']=='tap' and a['id'] in self.state()['held']: raise ValueError('Already held')
            self.input(op,a['action']!='up',name=a['id'])
            if a['action']=='tap':self.input(op,0,name=a['id'])
        elif op=='pad':
            kind={'down':1,'tap':1,'up':3,'pressure':4}[a['action']]
            self.input(op,a['pad'],kind,a['value'])
            if a['action']=='tap':self.input(op,a['pad'],3,0)
        elif op=='turn':self.input(op,a['encoder'],a['delta'])
        elif op=='analog':self.input(op,a['channel'],a['value'])
        elif op=='strip':self.input(op,a['first'],a['second'])
        elif op=='reset':
            self.input(op)
            self.frames=[None,None]
        elif op=='led':self.input(op,a['value'],name=a['id'])
        elif op=='report':
            data=bytes.fromhex(a['hex'])
            self.check(self.lib.mpe_output(data,len(data)))
        elif op=='midi' and self.guest:self.input(op,a['status'],a['first'],a['second'])
        elif op=='midiout' and self.guest:self.midi=[a['hex'][-8:]]
        elif op=='pcm' and self.guest:
            data=base64.b64decode(a['data'],validate=True)
            if not data or len(data)%16 or len(data)>262144: raise ValueError('Bad PCM')
            self.audio+=len(data)//16
        elif op in ('lcd','rgb565'):
            screen=a['screen']
            if a['data']=='auto' and op=='lcd':
                self.frames[screen]=None
            else:
                data=base64.b64decode(a['data'],validate=True)
                if op=='rgb565' and len(data)==480*272*2:
                    self.frames[screen]=('565',data)
                elif op=='lcd' and len(data)==480*272*4:
                    self.frames[screen]=('bgrx',data)
                else:raise ValueError('Bad framebuffer size')
        else: raise ValueError('Unsupported headless action')
        return dict(seq=self.lib.mpe_sequence())

    def decode(self,frame):
        fmt,data=frame
        if fmt=='565':
            pixels=array.array('H',data)
            if sys.byteorder=='little':pixels.byteswap()
            return b''.join(map(self.table.__getitem__,pixels))
        rgb=bytearray(480*272*3)
        rgb[::3],rgb[1::3],rgb[2::3]=data[2::4],data[1::4],data[::4]
        return rgb
