"""Integration with the running native GUI. Requires the MIDI helper in out."""
import smoke as s
import subprocess
import time
import json
import base64
from pathlib import Path
import tempfile
import sys
import hashlib

t = s.tool
root = s.ROOT
evidence = root / "evidence"
evidence.mkdir(exist_ok=True)
sys.path.insert(0,str(root / "devices"))
import panel as wire

def check():
    s.rpc("initialize",protocolVersion="2025-11-25",capabilities={},clientInfo={"name":"local-extended","version":"1"})
    s.server.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    assert len(s.rpc("tools/list")["tools"])==22
    state=t("state")
    assert not state["host"]["audio"] and not state["host"]["midi"]
    t("reset")
    t("turn",encoder=3,delta=91)
    t("checkpoint",action="save")
    t("reset")
    before=t("state")["seq"]
    t("checkpoint",action="restore")
    restored=t("state")
    assert restored["seq"]>before and restored["knobs"][2]==91
    assert not t("checkpoint",action="clear")["saved"]
    t("reset")
    ref=t("layout")
    assert [name or f"RESERVED{i}" for i,name in enumerate(ref["bits"])]==wire.BITS
    assert ref["leds"]==wire.LAMPS
    print("MCP 22 tools. HID and LED layout matches Python codec.")
    with tempfile.TemporaryFile(dir=state["host"]["sd"]) as f:
        f.write(b"sd-check"); f.seek(0);assert f.read()==b"sd-check"
    print("SD temporary read/write passed.")
    for i in range(4):t("analog",channel=i,value=1234+i)
    for i in range(1,9):t("turn",encoder=i,delta=1000+i)
    t("turn",encoder=0,delta=19)
    t("strip",first=41,second=2099)
    c=wire.controls(bytes.fromhex(t("state")["controls_hex"]))
    assert (c.pedal,c.mic,c.phones,c.line)==tuple(range(1234,1238))
    assert c.knobs==tuple(range(1,9)) and c.encoder==3 and c.fingers==(41,2099)
    for x,y,key in [(169,584,"UP"),(169,721,"DOWN"),(99,653,"LEFT"),(239,653,"RIGHT")]:
        t("pointer",action="down",x=x,y=y)
        assert key in t("state")["held"]
        t("pointer",action="up",x=x,y=y)
    for x,y,x2,y2,k in [(430,495,430,456,"knob"),(100,890,500,890,"strip"),(835,1210,835,1160,"pad")]:
        t("pointer",action="down",x=x,y=y)
        t("pointer",action="drag",x=x2,y=y2)
        st=t("state")
        t("pointer",action="up",x=x2,y=y2)
        if k=="knob":assert st["knobs"][0]==31
        if k=="strip":assert st["strip"][0]>3000
        if k=="pad":assert st["pressure"][0]>st["velocity"][0]
    print("Analog, encoders, 4D directions, native pointer drags passed.")
    scene={key:(i%31+1,i%4) for i,key in enumerate(wire.LAMPS)}
    for report in wire.led_reports(scene):t("report",hex=report.hex())
    assert t("state")["leds"]=={k:4*c+m for k,(c,m) in scene.items()}
    t("led",id="PAD1",value=0);assert t("state")["leds"]["PAD1"]==0
    t("led",id="PAD1",value=-1);assert t("state")["leds"]["PAD1"]!=0
    t("reset")
    for n,target in enumerate(("left","right")):
        old=t("capture",target=target)
        t("lcd",screen=n,data=base64.b64encode(b"\x00\x80\xff\x00"*(480*272)).decode())
        assert old!=t("capture",target=target)
        t("lcd",screen=n,data="auto")
        assert old==t("capture",target=target)
    print("103 LEDs and both LCD uploads/restore passed.")
    for op,args in [("pad",dict(pad=17,action="tap",value=1)),("pad",dict(pad=1,action="pressure",value=1)),
                    ("button",dict(id="INVALID",action="down")),("report",dict(hex="81")),("lcd",dict(screen=0,data="abc"))]:
        assert s.rpc("tools/call",name="mp_"+op,arguments=args).get("isError")
    t("turn",encoder=0,delta=2048)
    hist=t("events",since=0)
    assert hist["lost"] and len(hist["events"])==256
    print("Invalid calls rejected, history overflow passed.")
    t("reset")
    try:
        assert t("host",device="audio",enabled=1)["audio"]
        time.sleep(.15)
        t("pad",pad=1,action="tap",value=1500)
        time.sleep(.25)
        assert t("meters")["frames"]>0
        audio=t("state")["host"]
        assert audio["signal_frames"]>0 and audio["audio_frames"]>audio["signal_frames"],audio
        print("CoreAudio frames",audio["audio_frames"],"nonzero",audio["signal_frames"])
    finally:t("host",device="audio",enabled=0)
    try:
        assert t("host",device="midi",enabled=1)["midi"]
        time.sleep(.2)
        for status,value,expected in [(144,127,4095),(160,64,2064),(128,0,0)]:
            subprocess.run([str(root/"out/midi-check"),str(status),str(value)],check=True,timeout=8)
            actual=t("state")["pressure"][0]
            assert actual==expected,(status,value,actual,expected)
        print("CoreMIDI note on, poly pressure and note off passed.")
    finally:t("host",device="midi",enabled=0)
    t("reset")
    print("Host toggles restored to off.")

if __name__=="__main__":
    with subprocess.Popen([sys.executable,str(root/"mcp/server.py")],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as s.server:
        try:check()
        finally:s.server.stdin.close()
