"""One private in-session QEMU checkpoint for Lab sessions."""
import copy
import json
import socket
import time


class Checkpoint:
    def __init__(self):
        self.saved = None
        self.path = None

    def _request(self, command, **args):
        self.stream.write(json.dumps(dict(execute=command, arguments=args)).encode()+b'\n')
        while True:
            result = json.loads(self.stream.readline(65536))
            if 'error' in result:
                raise RuntimeError(result['error'])
            if 'return' in result:
                return result['return']

    def apply(self, link, state, restore=False):
        if not self.path or not state['host']['guest'] or not link.started:
            raise RuntimeError('Expected an active guest')
        if set(state['held']) - {'DC_PRESENT'} or any(state['velocity']) or any(state['strip']) or link.raw:
            raise RuntimeError('Release all controls before checkpointing')
        if restore and (not self.saved or (state['host'].get('headless') and self.saved[0]!=state['controls_hex'])):
            raise RuntimeError('Missing checkpoint or changed initial controls')
        with socket.socket(socket.AF_UNIX) as sock:
            sock.settimeout(120)
            sock.connect(self.path)
            with sock.makefile('rwb',buffering=0) as self.stream:
                if 'QMP' not in json.loads(self.stream.readline(65536)):
                    raise RuntimeError('No QMP greeting')
                self._request('qmp_capabilities')
                self._request('stop')
                self._drain(link)
                action = 'loadvm' if restore else 'savevm'
                reply = self._request('human-monitor-command', **{'command-line':action+' lab'})
                if reply.strip():
                    raise RuntimeError(reply)
                if self._request('query-status')['running']:
                    raise RuntimeError('Expected a paused VM')
                with link.lock:
                    if restore:
                        _, link.display, link.reports = copy.deepcopy(self.saved)
                        link.pending = dict(link.reports)
                        for i,count in enumerate(link.display.count):
                            if count:
                                link.pending[i] = None
                    else:
                        self.saved = copy.deepcopy((state['controls_hex'],link.display,link.reports))
                link.flush()
                self._request('cont')

    @staticmethod
    def _drain(link):
        # The receiver remains active while virtual CPUs are paused.
        previous = None
        for _ in range(50):
            with link.lock:
                observed = (link.audio_frames, sum(link.received.values()))
            if observed == previous:
                link.flush()
                return
            previous = observed
            time.sleep(.04)
        raise TimeoutError('USB output is still changing')
