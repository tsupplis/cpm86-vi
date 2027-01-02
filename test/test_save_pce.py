#!/usr/bin/env python3
"""Run saveprb against real DOS and Concurrent CP/M kernels, on private images."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def run(*args, **kwargs):
    return subprocess.run(args,check=True,**kwargs)
# Files the probes do not use, removed from the private copy of each system
# disk to make room for a probe, its startup files and its output.
SPARE_FILES = {
    'ccpm31': ('0:help.hlp', '0:startup.0'),
    'cdos41': ('0:ed.cmd', '0:pip.cmd', '0:sdir.cmd'),
}


def main():
    dos=ROOT
    with tempfile.TemporaryDirectory(prefix='visavepce.') as directory:
        work=Path(directory); env=os.environ.copy();env['SAVE_TEST_OUTPUT']=str(work/'programs')
        run('sh',str(ROOT/'test/saveruntime'),env=env)
        for target,source,cfg,program,exitprog in (
            ('dos11',dos / 'ref/pcdos-1.1.img',dos/'pcdos.cfg','save.com',dos/'ref/pceexit.com'),
            ('dosplus',ROOT / 'ref/dosplus-1.2.img',ROOT/'dosplus.cfg','save.cmd',ROOT / 'ref/pceexit.cmd'),
            ('ccpm31',ROOT / 'ref/ccpm86-3.1.img',ROOT/'ccpm86.cfg','save.cmd',ROOT / 'ref/pceexit.cmd'),
            ('cdos41',ROOT / 'ref/cdos-4.1.img',ROOT/'cdos41.cfg','save.cmd',ROOT / 'ref/pceexit.cmd')):
            dest=work/target;dest.mkdir();shutil.copyfile(source,dest/'boot.img')
            text=cfg.read_text()
            if target=='cdos41':
                text=text.replace('size    = 384K','size    = 640K')
            text=re.sub(r'^path = .*',f'path = "{cfg.parent}/rom"',text,count=1)
            boot_path = f'"ref/{source.name}"'
            if text.count(boot_path) != 1:
                raise ValueError(f'{cfg} must reference {boot_path} exactly once')
            text = text.replace(boot_path, '"boot.img"')
            text=text.replace('path = "rom"',f'path = "{cfg.parent}/rom"')
            text=text.replace('file    = "rom/',f'file    = "{cfg.parent}/rom/')
            text=text.replace('driver = "sdl"','driver = "null"')
            text=text.replace('driver      = "sdl:lowpass=0"','driver      = "null"')
            text=text.replace('driver      = "sdl:lowpass=5000"','driver      = "null"')
            text=re.sub(r'disk \{[^{}]*file\s*= \"cpmtest.img\"[^{}]*\}', '', text)
            (dest/'pce.cfg').write_text(text)
            command=b'SAVE' if target=='dos11' else b'SAVE LRBC'
            image=str(dest/'boot.img')
            cpm=target in ('ccpm31','cdos41')
            if cpm:
                twist = str(ROOT / 'tools/pack_floppy_order.py')
                shutil.copyfile(ROOT / 'diskdefs',dest/'diskdefs')
                run(twist,'untwist',image,str(dest/'logical.img'))
                run('cpmrm','-f','cpm86-320','logical.img',*SPARE_FILES[target],cwd=dest)
                (dest/'startup.0').write_bytes(b'SUBMIT CHECK\r\n\x1a')
                (dest/'check.sub').write_bytes(command+b'\r\nPCEEXIT\r\n\x1a')
                run('cpmcp','-f','cpm86-320','logical.img',str(work/'programs'/program),str(exitprog),'startup.0','check.sub','0:',cwd=dest)
                if target=='cdos41':
                    (dest/'startup1.bat').write_bytes(command+b'\r\nPCEEXIT\r\n\x1a')
                    run('cpmcp','-f','cpm86-320','logical.img','startup1.bat','0:',cwd=dest)
                run(twist,'twist',str(dest/'logical.img'),image)
            else:
                if target=='dosplus':
                    # The stock image has only 15 KiB free. Leave room for the
                    # larger probe, old/new save files and the result report.
                    # This removes an unused editor from the private copy only.
                    run('mdel','-i',image,'::DOSPLUS/ED.CMD')
                (dest/'autoexec.bat').write_bytes(command+b'\r\nPCEEXIT\r\n')
                for p in (work/'programs'/program,exitprog,dest/'autoexec.bat'):
                    run('mcopy','-o','-i',image,str(p),'::'+p.name.upper())
            # PCEEXIT returns 0 or 1; require the on-disk guest result instead.
            video=['-g','vga'] if target=='cdos41' else []
            subprocess.run([os.environ.get('PCE','pce-ibmpc'),'-c','pce.cfg','-t','null','-r','-l','pce.log']+video,cwd=dest,timeout=60)
            if cpm:
                run(twist,'untwist',image,str(dest/'result.img'))
                run('cpmcp','-f','cpm86-320','result.img','0:result.txt','result.txt',cwd=dest)
                raw=(dest/'result.txt').read_bytes()
            else:
                raw=subprocess.check_output(['mtype','-i',image,'::RESULT.TXT'])
            report=raw.replace(b'\x1a',b'').decode()
            print(target,report.strip())
            assert report.strip()=='VI SAVE PASS: 0 failures',report
if __name__=='__main__':main()
