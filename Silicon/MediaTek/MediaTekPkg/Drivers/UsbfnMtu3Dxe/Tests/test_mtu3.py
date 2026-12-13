#!/usr/bin/env python3
"""Run the actual controller code against mocked MMIO, with ASan and UBSan."""
from pathlib import Path
import subprocess
import tempfile

source = Path(__file__).resolve().parents[1]
root = next(p for p in source.parents if (p / 'Mu_Basecore/MdePkg').is_dir())
include = root / 'Mu_Basecore/MdePkg/Include'
with tempfile.TemporaryDirectory(prefix='mtu3-test-') as temp:
    binary = str(Path(temp) / 'mtu3-test')
    subprocess.run([
        'cc', '-std=gnu11', '-fshort-wchar', '-ffunction-sections', '-fdata-sections',
        '-fsanitize=address,undefined', '-g', '-Wl,--gc-sections',
        '-include', str(include / 'PiDxe.h'),
        '-I' + str(include), '-I' + str(include / 'X64'), '-I' + str(source),
        '-I' + str(root / 'Silicon/MediaTek/MediaTekPkg/Include'),
        str(source / 'Mtu3Core.c'), str(source / 'Mtu3Endpoint.c'),
        str(source / 'Tests/Mtu3Test.c'), '-o', binary,
    ], check=True)
    subprocess.run([binary], check=True)
