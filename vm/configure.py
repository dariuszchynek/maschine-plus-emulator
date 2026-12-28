"""Write local-only macOS menu settings. No images or paths enter source control."""
import os
from pathlib import Path
import plistlib
import sys
import nativeos
from panel_vm import arguments

directory, binary, bios = arguments()
nativeos.command(directory,'system')
if not binary.is_file() or not os.access(binary,os.X_OK):
    raise SystemExit('Missing custom QEMU executable')
if not bios or not bios.is_dir():
    raise SystemExit('Pass --bios with the QEMU pc-bios directory')
root=Path(__file__).resolve().parents[1]
out=root/'out'
out.mkdir(exist_ok=True)
options=dict(Directory=str(directory), Binary=str(binary), BIOS=str(bios.resolve()),
             Python=sys.executable, Adapter=str(root/'vm/panel_vm.py'))
try:
    nativeos.command(directory,'efi')
except (ValueError,FileNotFoundError):
    options['EFI']=False
else:
    options['EFI']=True
with (out/'VM.plist').open('wb') as stream:
    plistlib.dump(options,stream)
print('Menu configured. EFI:',options['EFI'])
