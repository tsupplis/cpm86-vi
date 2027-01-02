#!/usr/bin/env python3
"""Verify yank segments on real kernels using private copies of boot images."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import tempfile

from test_save_pce import SPARE_FILES

ROOT = Path(__file__).resolve().parents[1]


def run(*args, **kwargs):
    return subprocess.run(args, check=True, **kwargs)


def main():
    dos = ROOT
    exitcmd = ROOT / 'ref/pceexit.cmd'
    with tempfile.TemporaryDirectory(prefix='viyankpce.') as directory:
        work = Path(directory)
        env = os.environ.copy()
        env['YANK_TEST_OUTPUT'] = str(work / 'programs')
        run('python3', str(ROOT / 'test/test_yank_runtime.py'), env=env)
        for target, image, config, program, exitprog in (
            ('dos11', dos / 'ref/pcdos-1.1.img', dos / 'pcdos.cfg',
             'yank11.exe', dos / 'ref/pceexit.com'),
            ('dos11com', dos / 'ref/pcdos-1.1.img', dos / 'pcdos.cfg',
             'yank11.com', dos / 'ref/pceexit.com'),
            ('dosplus', ROOT / 'ref/dosplus-1.2.img', ROOT / 'dosplus.cfg',
             'yank.cmd', exitcmd),
            ('dosplus2', ROOT / 'ref/dosplus-1.2.img', ROOT / 'dosplus.cfg',
             'yank.exe', exitcmd),
            ('ccpm31', ROOT / 'ref/ccpm86-3.1.img', ROOT / 'ccpm86.cfg',
             'yank.cmd', exitcmd),
            ('cdos41', ROOT / 'ref/cdos-4.1.img', ROOT / 'cdos41.cfg',
             'yank.cmd', exitcmd),
        ):
            dest = work / target
            dest.mkdir()
            shutil.copyfile(image, dest / 'boot.img')
            text = config.read_text()
            if target == 'cdos41':
                text = text.replace('size    = 384K', 'size    = 640K')
            if target == 'dos11':
                text = text.replace('size    = 128K', 'size    = 256K')
            text = re.sub(r'^path = .*', f'path = "{config.parent}/rom"',
                          text, count=1)
            text = re.sub(
                rf'file\s*=\s*"ref/{re.escape(image.name)}"',
                'file = "boot.img"', text)
            text = text.replace('file    = "rom/',
                                f'file    = "{config.parent}/rom/')
            text = text.replace('driver = "sdl"', 'driver = "null"')
            text = re.sub(r'driver\s*=\s*"sdl:lowpass=\d+"',
                          'driver = "null"', text)
            text = re.sub(r'disk \{[^{}]*file\s*= "cpmtest.img"[^{}]*\}',
                          '', text)
            (dest / 'pce.cfg').write_text(text)
            boot = str(dest / 'boot.img')
            cpm = target in ('ccpm31', 'cdos41')
            if cpm:
                twist = str(ROOT / 'tools/pack_floppy_order.py')
                shutil.copyfile(ROOT / 'diskdefs', dest / 'diskdefs')
                run(twist, 'untwist', boot, str(dest / 'logical.img'))
                run('cpmrm', '-f', 'cpm86-320', 'logical.img',
                    *SPARE_FILES[target], cwd=dest)
                (dest / 'startup.0').write_bytes(b'SUBMIT CHECK\r\n\x1a')
                (dest / 'check.sub').write_bytes(b'YANK\r\nPCEEXIT\r\n\x1a')
                run('cpmcp', '-f', 'cpm86-320', 'logical.img',
                    str(work / 'programs' / program), str(exitprog),
                    'startup.0', 'check.sub', '0:', cwd=dest)
                if target == 'cdos41':
                    (dest / 'startup1.bat').write_bytes(
                        b'YANK\r\nPCEEXIT\r\n\x1a')
                    run('cpmcp', '-f', 'cpm86-320', 'logical.img',
                        'startup1.bat', '0:', cwd=dest)
                run(twist, 'twist', str(dest / 'logical.img'), boot)
            else:
                (dest / 'autoexec.bat').write_bytes(
                    (Path(program).stem.upper() + '\r\nPCEEXIT\r\n').encode())
                for path in (work / 'programs' / program, exitprog,
                             dest / 'autoexec.bat'):
                    run('mcopy', '-o', '-i', boot, str(path),
                        '::' + path.name.upper())
            video = ['-g', 'vga'] if target == 'cdos41' else []
            subprocess.run(
                [os.environ.get('PCE', 'pce-ibmpc'), '-c', 'pce.cfg',
                 '-t', 'null', '-r', '-l', 'pce.log'] + video,
                cwd=dest, timeout=60)
            if cpm:
                run(twist, 'untwist', boot, str(dest / 'result.img'))
                run('cpmcp', '-f', 'cpm86-320', 'result.img',
                    '0:result.txt', 'result.txt', cwd=dest)
                raw = (dest / 'result.txt').read_bytes()
            else:
                raw = subprocess.check_output(
                    ['mtype', '-i', boot, '::RESULT.TXT'])
            report = raw.replace(b'\x1a', b'').decode().strip()
            print(target, report, flush=True)
            assert report == 'VI YANK PASS: 0 failures', report


if __name__ == '__main__':
    main()
