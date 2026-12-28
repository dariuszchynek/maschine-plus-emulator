"""Opt-in end-to-end checks against a running, idle diagnostic simulator."""
import base64
import itertools
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ids = itertools.count(1)


def rpc(method, **params):
    req = dict(jsonrpc="2.0", id=next(ids), method=method, params=params)
    server.stdin.write(json.dumps(req) + "\n")
    server.stdin.flush()
    reply = json.loads(server.stdout.readline())
    assert reply["id"] == req["id"] and "result" in reply, reply
    return reply["result"]


def tool(name, **args):
    reply = rpc("tools/call", name="mp_" + name, arguments=args)
    assert not reply.get("isError"), reply
    result = reply["content"][0]
    return base64.b64decode(result["data"]) if result["type"] == "image" else json.loads(result["text"])


def run():
    rpc("initialize", protocolVersion="2025-11-25", capabilities={}, clientInfo={"name": "local-check", "version": "1"})
    server.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    assert "mp_capture" in {t["name"] for t in rpc("tools/list")["tools"]}
    state = tool("state")
    assert not state["host"]["audio"] and not state["host"]["midi"], "Disable audio and MIDI before the diagnostic sweep"
    tool("reset")
    ref = tool("layout")
    assert len(ref["bits"]) == 80 and len(set(ref["leds"])) == 103
    assert len(ref["areas"]) == 84
    for area in ref["areas"]:
        x, y, w, h = area["rect"]
        point = dict(x=round(x+w/2), y=round(y+h/2))
        name = area["id"]
        tool("pointer", action="down", **point)
        current = tool("state")
        tool("pointer", action="up", **point)
        if name.startswith("PAD") and name[3:].isdigit():
            assert current["velocity"][int(name[3:])-1], name
        elif name == "STRIP":
            assert current["strip"][0], name
        elif name == "4D":
            assert {"ENTER","TOUCH_4D"}.issubset(current["held"])
        else:
            assert name.replace("KNOB","TOUCH") in current["held"], name
    for bit, name in enumerate(ref["bits"]):
        if not name or name == "DC_PRESENT":
            continue
        tool("button", id=name, action="down")
        report = bytes.fromhex(tool("state")["controls_hex"])
        assert len(report) == 42 and report[0] == 1
        assert report[1 + bit // 8] & (1 << (bit % 8)), name
        tool("button", id=name, action="up")
    for pad in range(1, 17):
        seq = tool("pad", pad=pad, action="down", value=2748)["seq"]
        event = tool("events", since=seq-1)["events"][0]
        assert bytes.fromhex(event["hex"])[:4] == bytes([2, (pad - 1) ^ 12, 0x1a, 0xbc])
        tool("pad", pad=pad, action="pressure", value=1800)
        assert tool("state")["pressure"][pad-1] == 1800
        tool("pad", pad=pad, action="up", value=0)
    tool("reset")
    state = tool("sequence", steps=[
        dict(op="button", id="SHIFT", action="down"),
        dict(op="turn", encoder=1, delta=-1),
        dict(op="turn", encoder=0, delta=-1),
        dict(op="strip", first=2000, second=3072),
        dict(op="pad", pad=1, action="down", value=4095)])
    assert state["knobs"][0] == 999 and state["wheel"] == 15
    assert "SHIFT" in state["held"] and state["velocity"][0] == 4095
    assert struct.unpack_from("<HH", bytes.fromhex(state["controls_hex"]), 30) == (2000, 3072)
    folder = Path(tempfile.mkdtemp(prefix="mp-capture-"))
    for target, size in (("left", (480,272)), ("right", (480,272)), ("panel", (1478,1347))):
        png = tool("capture", target=target)
        assert png[:8] == b"\x89PNG\r\n\x1a\n" and struct.unpack(">II", png[16:24]) == size
        (folder / (target+".png")).write_bytes(png)
    print("PNG", folder)
    tool("report", hex="81" + "00"*37 + "26" + "00"*3)
    assert tool("state")["leds"]["PAD1"] == 38
    tool("lcd", screen=1, data=base64.b64encode(b"\x00\x80\xff\x00"*(480*272)).decode())
    assert tool("state")["custom_lcd"] == [False, True]
    tool("reset")
    assert not any(tool("state")["velocity"])
    print("MCP diagnostic sweep passed")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("Run without -O")
    with subprocess.Popen([sys.executable, str(ROOT / "mcp/server.py")], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as server:
        try:
            run()
        finally:
            server.stdin.close()
