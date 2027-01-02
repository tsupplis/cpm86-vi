#!/usr/bin/env python3
"""Launch shipped editor binaries; verify input, navigation, save, reopen and exit.

One regression step per binary. PCE boots real kernels. ANSI display layout
is not asserted on the supplied VT52 consoles, but input/save/exit are.
No test build or editor internals are substituted.
"""
import argparse
import hashlib
import os
from pathlib import Path
import pty
import re
import select
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BIN_DIR = Path(os.environ.get('VI_INTERACTIVE_BIN_DIR', ROOT))
PROGRAMS = ('vicp52.cmd','vicp100.cmd','vicpbios.cmd',
            'vid1tiny.com','vid1full.exe','vid2full.exe')

class Machine:
    def __init__(self, directory):
        self.directory = directory
        self.log = (directory / 'monitor.log').open('wb')
        self.fd, slave = pty.openpty()
        self.process = subprocess.Popen(
            [os.environ.get('PCE', 'pce-ibmpc'), '-c', str(directory / 'pce.cfg'), '-t', 'null', '-g', 'vga'],
            cwd=directory, stdin=slave, stdout=slave, stderr=slave,
            env={**os.environ, 'TERM': 'dumb'})  # plain monitor prompt
        os.close(slave)
        try:
            self.wait()
        except Exception:
            self.close()
            raise

    def send(self, command):
        os.write(self.fd, command.encode() + b'\n')

    def wait(self):
        result = bytearray()
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            ready, _, _ = select.select([self.fd], [], [], 0.02)
            if ready:
                block = os.read(self.fd, 65536)
                if not block:
                    raise RuntimeError('PCE closed its monitor')
                self.log.write(block)
                self.log.flush()
                result.extend(block)
            elif result.endswith(b'\n-'):
                return bytes(result)
            if self.process.poll() is not None:
                raise RuntimeError('PCE exited unexpectedly')
        raise TimeoutError('PCE monitor timeout: ' + str(self.directory))

    def command(self, command):
        self.send(command)
        return self.wait()

    def type(self, text):
        for char in text:
            key = {':': '+shift semicolon -shift', '\n': 'return',
                   ' ': 'space', '.': 'period', '=': 'equal',
                   '!': '+shift 1 -shift'}.get(char, char)
            self.command('key ' + key)
            self.command('c 80000')

    def memory(self, name, address, size):
        path = self.directory / name
        self.command(f'save {path} bin {address} {size:x}')
        return path.read_bytes()

    def screen(self):
        data = self.memory('screen.bin', 'b800:0', 4000)[::2]
        text = '\n'.join(data[i:i + 80].decode('cp437') for i in range(0, 2000, 80))
        (self.directory / 'screen.txt').write_text(text)
        return text

    def cursor(self):
        """Hardware cursor (row, column), read from the video controller."""
        def port(name):
            return int(self.command('i ' + name).decode('latin-1').split(':')[1].split()[0], 16)
        index = port('3d4')                   # the guest may be mid-sequence
        value = 0
        for register in (0x0e, 0x0f):
            self.command('o 3d4 %x' % register)
            value = value * 256 + port('3d5')
        self.command('o 3d4 %x' % index)
        return divmod(value, 80)

    def until_screen(self, pattern, boot=False):
        answered = set()
        for _ in range(240):
            self.command('c 1000000' if boot else 'c 100000')
            screen = self.screen()
            if re.search(pattern, screen, re.M):
                return screen
            if boot:
                for prompt in ('Enter new date:', 'Enter new time:'):
                    if prompt in screen and prompt not in answered:
                        self.type('\n')
                        answered.add(prompt)
        raise TimeoutError('Expected screen prompt: ' + pattern)

    def close(self):
        try:
            if self.process.poll() is None:
                self.send('q')
                deadline = time.monotonic() + 5
                while self.process.poll() is None and time.monotonic() < deadline:
                    ready, _, _ = select.select([self.fd], [], [], 0.05)
                    if ready:
                        try:
                            self.log.write(os.read(self.fd, 65536))
                        except OSError:
                            break
                if self.process.poll() is None:
                    self.process.terminate()
                    try:
                        self.process.wait(timeout=2)
                    except subprocess.TimeoutExpired:
                        self.process.kill()
                self.process.wait(timeout=5)
        finally:
            os.close(self.fd)
            self.log.close()


def run(*args):
    subprocess.run([str(a) for a in args], cwd=ROOT, check=True,
                   stdout=subprocess.DEVNULL)

def contents(raw):
    return raw.rstrip(b'\x1a\x00').replace(b'\r\n',b'\n')

def scrolling(machine, program, system):
    """Console scroll and line insert/delete on the real kernel; not saved.

    Line 1 is "tello" and the line just below the first screenful "mello":
    the rows they occupy show what the console did with each request.
    """
    rows = 24 if program.endswith('.cmd') else 25    # last row is the status
    last = rows - 2                                   # last document row
    def expect(step, first, final):
        for _ in range(20):         # DOS Plus needs ~3M steps per VT52 line
            machine.command('c 1000000')
            shown = machine.screen().split('\n')
            if program == 'vicp100.cmd':
                return                                # VT52 fixture console
            if shown[0].startswith(first) and shown[last].startswith(final) \
                    and not shown[rows - 1].startswith(('jello', 'mello', 'tello')):
                return
        raise AssertionError((step, system, program, shown))
    def keys(text):
        for start in range(0, len(text), 4):          # stay within typeahead
            machine.type(text[start:start + 4])
            machine.command('c 1000000')
    keys('yy' + 'p' * 30)
    keys(':1\nrt:%d\nrm:1\n' % rows)
    expect('top', 'tello', 'jello')
    keys('j' * (rows - 1))
    expect('scroll up', 'jello', 'mello')
    keys('k' * (rows - 1))
    expect('scroll down', 'tello', 'jello')
    keys('dd')
    expect('delete line', 'jello', 'mello')
    keys('u')
    expect('insert line', 'tello', 'jello')
    def press(name, count):                           # real navigation keys
        for start in range(0, count, 4):
            for _ in range(min(4, count - start)):
                machine.command('key ' + name)
                machine.command('c 80000')
            machine.command('c 1000000')
    if program == 'vicp100.cmd':
        return                # its keys are VT52 here: ESC A would append
    press('down', rows - 1)
    expect('down arrow', 'jello', 'mello')
    press('pageup', 1)
    expect('page up', 'tello', 'jello')
    press('pagedown', 1)
    press('up', rows - 1)
    expect('up arrow', 'tello', 'jello')

def pce_case(base, program, system):
    work=base/system;work.mkdir()
    dos1=system=='dos11'
    fat=dos1 or system=='dosplus'
    image = {
        'cpm86': 'cpm86-1.1.img',
        'ccpm86': 'ccpm86-3.1.img',
        'cdos41': 'cdos-4.1.img',
        'dosplus': 'dosplus-1.2.img',
        'dos11': 'pcdos-1.1.img',
    }[system]
    shutil.copyfile(ROOT/'ref'/image,work/'boot.img')
    if fat:
        run('mformat', '-C', '-i', work/'disk.img', '-t', '40', '-h', '2', '-s', '8', '::')
        run('mcopy','-o','-i',work/'disk.img',BIN_DIR/program,'::')
    else:
        run('python3', ROOT/'tools/pack_floppy_320.py', work/'logical.img',
            '--format','cpm86-320','--boot',ROOT/'ref/bootsect.bin','--loader',ROOT/'ref/loader.bin')
        run('cpmcp','-f','cpm86-320',work/'logical.img',BIN_DIR/program,'0:')
        run('python3',ROOT/'tools/pack_floppy_order.py','twist',work/'logical.img',work/'disk.img')
    text=(ROOT/(system+'.cfg')).read_text()
    text=re.sub(r'^path = .*',f'path = "{ROOT}/rom"',text,count=1)
    text=re.sub(rf'file\s*=\s*"ref/{re.escape(image)}"','file="boot.img"',text)
    text=text.replace('"cpmtest.img"','"disk.img"').replace('"dostest.img"','"disk.img"')
    text=re.sub(r'speed\s*=\s*\d+','speed=24',text,count=1)
    text=re.sub(r'driver\s*=\s*"sdl[^\"]*"','driver="null"',text)
    if system=='cdos41':text=text.replace('size    = 384K','size    = 640K')
    (work/'pce.cfg').write_text(text)
    machine=Machine(work)
    try:
        machine.until_screen(r'^A>', boot=True)
        machine.command('c 100000')
        machine.type('b:\n')
        machine.until_screen(r'^B>')
        machine.command('c 100000')
        if system == 'cdos41' and program == 'vid2full.exe':
            # Concurrent DOS limits EXE allocations per console. Allow the
            # near data/heap and the separately allocated 64 KiB yank segment.
            machine.type('addmem=128\n')
            machine.until_screen(r'^B>\s*$')
        stem=Path(program).stem
        machine.type(stem+' check.txt\n');machine.command('c 1000000')
        screen=machine.screen()
        if program != 'vicp100.cmd':
            machine.until_screen(r'\[New File\]')
        else:
            machine.command('c 1000000')
        machine.type('i');machine.command('c 100000')
        machine.type('hello');machine.command('key esc');machine.command('c 100000')
        screen=machine.screen()
        if program != 'vicp100.cmd':
            assert 'hello' in screen, ('typing',system,program,screen)
        if program == 'vicp100.cmd':
            machine.type('0') # Native fixture sends VT52 Home, not ANSI Home.
        else:
            machine.command('key home')
        machine.command('c 100000')
        machine.type('xi');machine.command('c 100000');machine.type('j')
        machine.command('key esc');machine.command('c 100000')
        if program != 'vicp100.cmd':
            assert 'jello' in machine.screen(), ('navigation',system,program,machine.screen())
        if program not in ('vicp52.cmd', 'vicp100.cmd'):
            # These builds own the cursor. It must still be on the text after
            # more than a second idle: CP/M-86 redraws its status line every
            # second and then restores the cursor position it knows about.
            machine.type('0lll')              # column 3 of row 0
            for _ in range(10):machine.command('c 1000000')
            assert machine.cursor() == (0, 3), ('idle cursor',system,program,machine.cursor())
        machine.type(':wq\n');machine.command('c 1000000')
        machine.until_screen(r'^B>\s*$')
        machine.type(stem+' check.txt\n');machine.command('c 1000000')
        screen=machine.screen().replace('\n','')
        if program != 'vicp100.cmd':
            screen=machine.until_screen('6 characters')
            assert 'jello' in screen, ('reopen',system,program,screen)
        else:
            machine.command('c 1000000')
        scrolling(machine, program, system)
        machine.type(':q!\n');machine.command('c 1000000')
        machine.until_screen(r'^B>\s*$')
    finally:machine.close()
    if fat:run('mcopy','-o','-i',work/'disk.img','::CHECK.TXT',work/'saved.txt')
    else:
        run('python3',ROOT/'tools/pack_floppy_order.py','untwist',work/'disk.img',work/'logical.img')
        run('cpmcp','-f','cpm86-320',work/'logical.img','0:check.txt',work/'saved.txt')
    assert contents((work/'saved.txt').read_bytes()) == b'jello\n'
    print(program,system,'PASS: startup, typing, navigation, edit, save, reopen, scrolling, exit',flush=True)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('program',choices=PROGRAMS)
    parser.add_argument('--system',help='Run one native OS fixture for diagnosis')
    args=parser.parse_args()
    artifacts=os.environ.get('VI_INTERACTIVE_ARTIFACTS')
    if artifacts:Path(artifacts).mkdir(parents=True,exist_ok=True)
    work=Path(tempfile.mkdtemp(prefix='vi-interactive-',dir=artifacts))
    print('Artifacts:',work,flush=True)
    print('Binary SHA256:',hashlib.sha256((BIN_DIR/args.program).read_bytes()).hexdigest(),flush=True)
    systems=(('cpm86','ccpm86','dosplus','cdos41') if args.program.endswith('.cmd') else
             ('dos11',) if args.program.startswith('vid1') else ('dosplus','cdos41'))
    for system in ([args.system] if args.system else systems):pce_case(work,args.program,system)
    shutil.rmtree(work)

if __name__=='__main__':main()
