#!/usr/bin/env python3
"""Run the complete correctness regression once, with consolidated results."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
PROGRAMS = (
    'vicp52.cmd', 'vicp100.cmd', 'vicpbios.cmd',
    'vid1bios.com', 'vid1bios.exe', 'vid2bios.exe',
)
SUITES = (
    ('keys', 'test_keys.py'),
    ('help', 'test_help.py'),
    ('save-host', 'test_save.py'),
    ('editor-state', 'test_editor_state.py'),
    ('host-editor', 'test_host_editor.py'),
    ('eof-lines', 'test_eof_lines.py'),
    ('vt-output', 'test_vt_output.py'),
    ('characters', 'test_characters.py'),
    ('capacity-runtime', 'test_capacity_runtime.py'),
    ('io-runtime', 'test_io_runtime.py'),
    ('yank-lengths', 'test_yank_lengths.py'),
    ('navigation-runtime', 'test_navigation_runtime.py'),
    ('yank-runtime', 'test_yank_runtime.py'),
    ('buffer-runtime', 'test_buffer_runtime.py'),
    ('save-pce', 'test_save_pce.py'),
    ('yank-pce', 'test_yank_pce.py'),
    ('dos1-pce', 'test_dos1_pce.py'),
    ('display-compat', 'test_display_pce.py', '--compat-only'),
    ('vt-compat', 'test_vt_pce.py', '--compat-only'),
    ('interactive-vicp52.cmd', 'test_interactive.py', 'vicp52.cmd'),
    ('interactive-vicpbios.cmd', 'test_interactive.py', 'vicpbios.cmd'),
    ('interactive-vid1bios.com', 'test_interactive.py', 'vid1bios.com'),
    ('interactive-vid1bios.exe', 'test_interactive.py', 'vid1bios.exe'),
    ('interactive-vid2bios.exe', 'test_interactive.py', 'vid2bios.exe'),
    ('interactive-vicp100.cmd', 'test_interactive.py', 'vicp100.cmd'),

)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path,
                        help='New directory for logs and summary.json (default: temporary directory)')
    args = parser.parse_args()
    # The Aztec tools run under emu2, which opens the controlling terminal.
    try:
        os.close(os.open('/dev/tty', os.O_RDWR))
    except OSError:
        print('The Aztec toolchain needs a controlling terminal; none is '
              'attached.\nRun from a terminal, or under script(1).')
        return 1
    if args.output is None:
        output = Path(tempfile.mkdtemp(prefix='vi-regression-'))
    else:
        output = args.output.resolve()
        output.mkdir(parents=True, exist_ok=False)

    report = {
        'revision': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'worktree': subprocess.check_output(
            ['git', 'status', '--short'], cwd=ROOT, text=True),
        'overall': 'INCOMPLETE',
        'results': [],
    }
    build = output / 'build'
    build.mkdir()
    for pattern in ('*.c', '*.h', '*.asm', 'Makefile'):
        for path in ROOT.glob(pattern):
            shutil.copyfile(path, build / path.name)
    version = subprocess.check_output(
        ['git', 'describe', '--tags', '--always', '--dirty'],
        cwd=ROOT, text=True).strip()
    steps = [('build-six-formats',
              ['make', '-j1', '-B', 'GIT_VERSION=' + version, *PROGRAMS], build)]
    steps.extend((name, [sys.executable, '-B', 'test/' + script, *flags], ROOT)
                 for name, script, *flags in SUITES)
    steps.insert(7, ('save-runtime', ['sh', 'test/saveruntime'], ROOT))
    summary = output / 'summary.json'
    summary.write_text(json.dumps(report, indent=2) + '\n')
    print(f'Regression: {len(steps)} steps, sequential, no retries or benchmarks', flush=True)
    print(f'Logs: {output}', flush=True)

    with tempfile.TemporaryDirectory(prefix='vi-regression-compiler-') as compiler:
        env = os.environ.copy()
        env['TMPDIR'] = compiler
        env['PYTHONUNBUFFERED'] = '1'
        env['VI_INTERACTIVE_BIN_DIR'] = str(build)
        env['VI_INTERACTIVE_ARTIFACTS'] = str(output / 'interactive')
        blocked = []
        for index, (name, command, cwd) in enumerate(steps, 1):
            if name == 'save-pce':  # First suite requiring PCE.
                startup_log = output / 'pce-startup.log'
                with startup_log.open('w') as stream:
                    try:
                        subprocess.run([env.get('PCE', 'pce-ibmpc'), '--version'],
                                       env=env, stdout=stream, stderr=subprocess.STDOUT,
                                       timeout=10, check=True)
                    except (OSError, subprocess.SubprocessError) as error:
                        stream.write(f'PCE startup check failed: {error}\n')
                        blocked = [suite for suite, _, _ in steps[index - 1:]]
                        report['blocked'] = blocked
                        report['pce_startup_log'] = str(startup_log)
                        print(f'PCE startup failed. See {startup_log}', flush=True)
                        break
            log = output / (name + '.log')
            print(f'[{index}/{len(steps)}] {name}', flush=True)
            started = time.monotonic()
            with log.open('w') as stream:
                stream.write('Working directory: ' + str(cwd) + '\n')
                stream.write('$ ' + shlex.join(command) + '\n')
                stream.flush()
                try:
                    result = subprocess.run(
                        command, cwd=cwd, env=env, stdout=stream,
                        stderr=subprocess.STDOUT, check=False)
                    exit_code = result.returncode
                except OSError as error:
                    stream.write(f'Cannot run command: {error}\n')
                    exit_code = 127
            entry = {
                'name': name,
                'command': command,
                'cwd': str(cwd),
                'exit_code': exit_code,
                'status': 'PASS' if exit_code == 0 else 'FAIL',
                'seconds': round(time.monotonic() - started, 1),
                'log': str(log),
            }
            report['results'].append(entry)
            summary.write_text(json.dumps(report, indent=2) + '\n')
            print(f"  {entry['status']} (exit {exit_code}, {entry['seconds']}s)",
                  flush=True)

    failures = [entry for entry in report['results'] if entry['exit_code'] != 0]
    report['overall'] = 'FAIL' if failures or blocked else 'PASS'
    summary.write_text(json.dumps(report, indent=2) + '\n')
    print(f"\n{report['overall']}: {len(report['results']) - len(failures)}/{len(steps)} steps passed")
    if blocked:
        print('Blocked by PCE startup: ' + ', '.join(blocked))
    for entry in failures:
        print(f"FAIL: {entry['name']} -- {entry['log']}")
    print(f'Summary: {summary}')
    return 1 if failures or blocked else 0


if __name__ == '__main__':
    sys.exit(main())
