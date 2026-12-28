from pathlib import Path
import base64
import subprocess
import sys
import smoke as s

with subprocess.Popen([sys.executable,'-B',str(s.ROOT/'mcp/server.py'),'--headless'],
                      stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True) as s.server:
    try:
        s.rpc("initialize",protocolVersion="2025-11-25",capabilities={},clientInfo={"name":"ci","version":"1"})
        names={tool['name'] for tool in s.rpc("tools/list")["tools"]}
        assert 'mp_checkpoint' not in names and 'mp_capture' in names
        t=s.tool
        t("reset")
        start=t("state")['seq']
        t("sequence",steps=[dict(op='button',id='SHIFT',action='down'),
                            dict(op='turn',encoder=1,delta=-3),
                            dict(op='pad',pad=2,action='tap',value=2250)])
        h=t('events',since=start)
        assert not h['lost'] and len(h['events'])==4,h
        assert t("state")['knobs'][0]==997
        t("turn",encoder=0,delta=2500)
        assert t("events",since=start)['lost']
        t("led",id="PAD1",value=60)
        assert t("state")['leds']['PAD1']==60
        result=s.rpc('tools/call',name='mp_button',arguments=dict(id='FOO',action='down'))
        assert result.get('isError')
        for op,colour in [('rgb565',b'\xf8\0'),('lcd',b'\0\0\xff\0')]:
            t(op,screen=1,data=base64.b64encode(colour*480*272).decode())
            data=t('capture',target='right')
            assert data.startswith(b'\x89PNG')
            if op=='rgb565':first=data
            else:assert first==data
        print('PASS: headless MCP, HID, LED, equivalent red frames in RGB565 and BGRX')
    finally:
        s.server.stdin.close()
