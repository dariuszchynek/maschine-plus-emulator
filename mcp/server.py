"""Local stdio MCP server. Python >= 3.9, standard library only."""
import json
import os
from pathlib import Path
import socket
import stat
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "out/Maschine+ emulator.app/Contents/MacOS/Maschine+ emulator"
SOCKET = Path(f"/tmp/maschine_plus_emulator-{os.getuid()}/panel.sock")
VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")
TOOLS = {}


def integer(low, high):
    return {"type": "integer", "minimum": low, "maximum": high}


def choice(*values):
    return {"type": "string", "enum": list(values)}


def tool(name, description, **properties):
    TOOLS["mp_" + name] = {
        "name": "mp_" + name, "description": description,
        "inputSchema": {"type": "object", "properties": properties,
                        "required": list(properties), "additionalProperties": False}}


text = {"type": "string", "minLength": 1, "maxLength": 700000}
value = integer(0, 4095)
tool("guest", "Switch native/guest audio routing. Stops audio on transition.", enabled=integer(0,1))
tool("pcm", "Queue legacy or headless guest audio. Base64 interleaved S32_LE 4ch, 48 kHz, pair 0 or 1.", pair=integer(0,1), data=text)
tool("checkpoint", "One in-memory native panel checkpoint. Includes LCD, controls and LEDs. Excludes audio, SD and VM.", action=choice("save","restore","clear"))
tool("midi", "Send one MIDI channel voice message to guest ALSA. Use second=0 for two-byte messages.", status=integer(128,239), first=integer(0,127), second=integer(0,127))
if "--vm-control" in sys.argv:
    tool("vm", "Manage the configured local VM. Requires an opted-in host. Stop discards the VM overlay.", action=choice("status","system","lab","efi","stop","save","restore"))
tool("meters", "Playback levels, WAV slots, underruns, drops, shared PCM, clock correction and guest packet gaps.")
tool("layout", "Panel geometry, HID bit names, and all 103 LED names in wire order.")
tool("pointer", "Drive the native view mouse handlers using coordinates from the panel PNG, origin top left. Down inside a control before drag or up.", action=choice("down", "drag", "up"), x=integer(0,1477), y=integer(0,1346))
tool("host", "Enable (1) or disable (0) audio, virtual MIDI input or local pad monitoring during a VM. All off at startup.", device=choice("audio", "midi", "local_monitor"), enabled=integer(0, 1))
tool("state", "Read held controls, LEDs, analog values, pads, seq, and HID 01 hex. Pad arrays are 1..16 in printed order.")
tool("events", "Input history after seq, up to 256 reports. Use since=0 for all buffered events.", since=integer(0, 2147483647))
tool("button", "Button or sensor from mp_layout.bits, e.g. SHIFT, PLAY, TOUCH1, TOUCH_4D, ENTER, UP. Hold modifiers with down and up.", id=text, action=choice("down", "up", "tap"))
tool("pad", "Printed pad number. Hit/tap velocity 1..4095. Pressure requires down. Pass value=0 for up.", pad=integer(1, 16), action=choice("down", "pressure", "up", "tap"), value=value)
tool("turn", "Relative steps of encoder 0 (4D) or 1..8 (screen knobs). Touch is a separate button.", encoder=integer(0, 8), delta=integer(-10000, 10000))
tool("strip", "Two strip positions, zero means released.", first=value, second=value)
tool("analog", "0 pedal, 1 mic, 2 phones, 3 line.", channel=integer(0, 3), value=value)
tool("led", "Override one LED by name with color*4+mode, 0 off, -1 restore diagnostic behavior.", id=text, value=integer(-1, 127))
tool("report", "Apply HID output 80 or 81, including ID, 63 or 42 bytes as hex without spaces.", hex=text)
tool("rgb565", "Load a base64 big-endian RGB565 frame from the USB display model.", screen=integer(0, 1), data=text)
tool("lcd", "Replace screen 0 left or 1 right with base64 raw BGRX8888, 480x272, or 'auto' for diagnostics.", screen=integer(0, 1), data=text)
tool("capture", "Read current panel or LCD as PNG. Renders the simulator only.", target=choice("panel", "left", "right", "inspector"))
tool("reset", "Reset simulated controls, displays, LED overrides and input log. Serial remains monotonic.")
tool("sequence", "Run ordered input steps, e.g. [{\"op\":\"button\",\"id\":\"SHIFT\",\"action\":\"down\"}]. Optional delay_ms after each step. Returns final state. No rollback.",
     steps={"type": "array", "minItems": 1, "maxItems": 64,
            "items": {"type": "object", "required": ["op"], "properties": {
                "op": choice("button", "pad", "turn", "strip", "analog", "led", "report", "pointer"),
                "delay_ms": integer(0, 1000)}, "additionalProperties": True}})


def connect(launch):
    def attempt():
        info = SOCKET.parent.lstat()
        if not stat.S_ISDIR(info.st_mode) or info.st_uid != os.getuid() or info.st_mode & 0o077:
            raise PermissionError("Unsafe IPC directory")
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(8)
        try:
            s.connect(str(SOCKET))
            return s
        except OSError:
            s.close()
            raise
    try:
        return attempt()
    except (FileNotFoundError, ConnectionRefusedError):
        if not launch:
            raise RuntimeError("No simulator attached. Start the native app or enable --launch.")
    if not APP.is_file():
        raise RuntimeError(f"No native build at {APP}")
    subprocess.Popen([str(APP)], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     stderr=subprocess.DEVNULL, start_new_session=True)
    for _ in range(100):
        time.sleep(.05)
        try:
            return attempt()
        except (FileNotFoundError, ConnectionRefusedError):
            pass
    raise RuntimeError("Native simulator did not become ready")


def exchange(op, args, launch=False):
    with connect(launch) as s:
        s.sendall((json.dumps(dict(args, op=op), separators=(",", ":"), ensure_ascii=False) + "\n").encode())
        with s.makefile("rb") as stream:
            reply = json.loads(stream.read(16 * 1024 * 1024))
    if "error" in reply:
        raise ValueError(reply["error"])
    return reply


def validate(name, args):
    if name not in TOOLS or not isinstance(args, dict):
        raise ValueError("Unknown tool or invalid arguments")
    specs = TOOLS[name]["inputSchema"]["properties"]
    if set(args) != set(specs):
        raise ValueError("Expected parameters: " + ", ".join(specs))
    for k, rule in specs.items():
        v = args[k]
        if rule["type"] == "integer":
            ok = type(v) is int and rule["minimum"] <= v <= rule["maximum"]
        elif rule["type"] == "string":
            ok = isinstance(v, str) and 0 < len(v) <= 700000 and "\x00" not in v and ("enum" not in rule or v in rule["enum"])
        else:
            ok = isinstance(v, list) and 1 <= len(v) <= 64
        if not ok:
            raise ValueError("Invalid parameter: " + k)


def call(name, args, launch=False):
    validate(name, args)
    if name == "mp_sequence":
        script = []
        total = 0
        for item in args["steps"]:
            if not isinstance(item, dict):
                raise ValueError("Expected a sequence of objects")
            params = item.copy()
            op = params.pop("op", None)
            delay = params.pop("delay_ms", 0)
            if op not in ("button", "pad", "turn", "strip", "analog", "led", "report", "pointer"):
                raise ValueError("Invalid step")
            if type(delay) is not int or not 0 <= delay <= 1000:
                raise ValueError("Invalid delay")
            total += delay
            validate("mp_" + op, params)
            script.append((op, params, delay))
        if total > 5000:
            raise ValueError("Sequence exceeds 5 seconds")
        for i, (op, params, delay) in enumerate(script):
            try:
                exchange(op, params, launch and i == 0)
            except Exception as exc:
                raise ValueError(f"Step {i+1}: {exc}") from exc
            if delay:
                time.sleep(delay / 1000)
        return exchange("state", {})
    return exchange(name[3:], args, launch)


def rpc(req, launch=False):
    def error(code, message):
        return {"jsonrpc": "2.0", "id": req.get("id"), "error": {"code": code, "message": message}}
    if req.get("jsonrpc") != "2.0" or not isinstance(req.get("method"), str):
        return error(-32600, "Invalid Request")
    if "id" not in req:
        return None
    method = req["method"]
    params = req.get("params", {})
    if not isinstance(params, dict):
        return error(-32602, "Expected params object")
    if method == "initialize":
        v = params.get("protocolVersion")
        result = {"protocolVersion": v if v in VERSIONS else VERSIONS[0],
                  "serverInfo": {"name": "maschine_plus_emulator", "version": "0.1.0"},
                  "capabilities": {"tools": {"listChanged": False}}}
    elif method == "ping":
        result = {}
    elif method == "tools/list":
        result = {"tools": list(TOOLS.values())}
    elif method == "tools/call":
        try:
            data = call(params["name"], params.get("arguments", {}), launch)
            if "png" in data:
                content = {"type": "image", "mimeType": "image/png", "data": data["png"]}
            else:
                content = {"type": "text", "text": json.dumps(data, separators=(",", ":"))}
            result = {"content": [content]}
        except Exception as exc:
            result = {"isError": True, "content": [{"type": "text", "text": str(exc)}]}
    else:
        return error(-32601, "Method not found")
    return {"jsonrpc": "2.0", "id": req["id"], "result": result}


def use_headless(backend=None):
    global exchange
    from headless import Backend
    if backend is None:backend=Backend()
    exchange=backend.exchange
    for name in backend.unsupported | {'mp_vm'}:
        TOOLS.pop(name,None)
    TOOLS["mp_capture"]["inputSchema"]["properties"]["target"]=choice("left","right")
    TOOLS["mp_capture"]["description"]="Capture a submitted LCD frame as PNG."
    TOOLS["mp_sequence"]["inputSchema"]["properties"]["steps"]["items"]["properties"]["op"]["enum"].remove("pointer")
    return backend


if __name__ == "__main__":
    if "--headless" in sys.argv:
        use_headless()
    for line in sys.stdin.buffer:
        try:
            request = json.loads(line)
            reply = rpc(request if isinstance(request, dict) else {}, "--launch" in sys.argv)
        except (ValueError, UnicodeError):
            reply = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "Parse error"}}
        if reply is not None:
            print(json.dumps(reply, separators=(",", ":")), flush=True)
