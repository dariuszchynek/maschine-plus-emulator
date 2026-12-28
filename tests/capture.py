"""Capture panel and two LCDs through the local MCP adapter."""
from pathlib import Path
import subprocess
import smoke as s
import json
import hashlib

root=s.ROOT
out=root/'evidence'
out.mkdir(exist_ok=True)
command="python3"
args=[str(root/"mcp/server.py")]
with subprocess.Popen([command,*args],stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as s.server:
    s.rpc('initialize',protocolVersion='2025-11-25',capabilities={},clientInfo={'name':'capture','version':'1'})
    s.server.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    s.tool('reset')
    for i,angle in enumerate([580,390,710,320,480,810,260,660]):
        s.tool('turn',encoder=i+1,delta=angle)
    s.tool('turn',encoder=0,delta=6)
    s.tool('pad',action='down',pad=13,value=3680)
    s.tool('pad',action='pressure',pad=13,value=2460)
    for target in ['panel','left','right','inspector']:
        data=s.tool('capture',target=target)
        (out/(target+'.png')).write_bytes(data)
        print(target,len(data),hashlib.sha256(data).hexdigest())
    (out/'state.json').write_text(json.dumps(s.tool('state'),indent=2))
    s.tool('pad',action='up',pad=13,value=0)
    s.server.stdin.close()
