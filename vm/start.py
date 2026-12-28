"""Own a fresh macOS panel and an isolated QEMU instance as one session."""
import os
import signal
import subprocess
import sys
import time
from panel_vm import arguments,run,server,call


def main():
    options=arguments(panel=True)
    if not server.APP.is_file():
        raise SystemExit('Build Maschine+ emulator first with sh build.sh')
    try:
        call('state')
    except (RuntimeError,OSError):
        pass
    else:
        raise SystemExit('Close the running Maschine+ emulator window before starting a VM.')
    # An unexpected host exit must not leave the VM detached.
    def interrupted(*args):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM,interrupted)
    signal.signal(signal.SIGHUP,interrupted)
    with subprocess.Popen([str(server.APP)],stdin=subprocess.DEVNULL) as gui:
        try:
            for _ in range(120):
                if gui.poll() is not None:
                    raise SystemExit('Panel did not launch')
                try:
                    call('state')
                    break
                except (RuntimeError,OSError):
                    time.sleep(.1)
            else:
                raise TimeoutError('No panel socket')
            print('Maschine+ emulator • close the window or press Ctrl+C to stop the disposable VM.',flush=True)
            run(*options)
        except KeyboardInterrupt:
            pass
        except (RuntimeError,OSError):
            if gui.poll() is None:
                raise
        finally:
            if gui.poll() is None:
                gui.terminate()
                try:
                    gui.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    gui.kill()


if __name__=='__main__':
    os.umask(0o077)
    main()
