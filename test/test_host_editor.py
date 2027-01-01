#!/usr/bin/env python3
"""Run the unmodified editor sources on the host against vi semantics.

Only the console, the BIOS key source, external memory and file saving are
replaced (test/hostvi.c, test/yankmock.c). Expected results come from vi's
documented behaviour, never from the editor. Every case also requires the
incrementally updated display to equal a repaint from scratch.
"""
from pathlib import Path
import os
import random
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('main.c', 'edit.c', 'normal.c', 'misccmds.c', 'linefunc.c',
           'cmdline.c', 'hexchars.c', 'help.c', 'keyboard.c', 'yankmem.c',
           'test/yankmock.c')
SMALL = b'alpha beta\nsecond line\nthird\n'
TABS = b'start:\tmov\tax,bx\t; comment\n\tret\n'
LINES = b''.join(b'L%03d %s\n' % (i, bytes([97 + i % 26]) * (5 + i * 7 % 50))
                 for i in range(100))
BIG = b''.join(b'row %04d %s\n' % (i, b'abcdefghijklmnopqrstuvwxyz0123')
               for i in range(1000))                      # 40,000 bytes
NEEDLE = BIG.replace(b'row 0990 abcdefg', b'row 0990 NEEDLEg')
MIXED = (ROOT / 'normal.c').read_bytes()[:6000]           # tabs and long lines


def build(work):
    compiler = os.environ.get('CC_HOST', 'cc')
    flags = ['-std=gnu99', '-g', '-w', '-fsanitize=address,undefined',
             '-fno-sanitize-recover=all', '-I', str(ROOT)]
    (work / 'gitver.h').write_text('#define GIT_VERSION "host"\n')
    # Count the editor's tail moves without touching its sources.
    (work / 'moves.h').write_text(
        '#include <string.h>\n#undef memmove\n'
        'void *host_memmove(void *, const void *, size_t);\n'
        '#define memmove host_memmove\n')
    subprocess.run([compiler, *flags, '-c', str(ROOT / 'test/hostvi.c'),
                    '-o', str(work / 'hostvi.o')], check=True)
    subprocess.run([compiler, *flags, '-I', str(work), '-D__MSDOS__=1',
                    '-Dmain=vi_main', '-include', str(work / 'moves.h'),
                    *[str(ROOT / name) for name in SOURCES],
                    str(work / 'hostvi.o'), '-o', str(work / 'hostvi')],
                   check=True)


class Result(dict):
    def text(self):
        return bytes.fromhex(self['buffer'])

    def number(self, key):
        return int(self[key])


def cells_of(byte, column):
    """Display cells of one byte at a line column, from the README rules."""
    if byte == 9:
        return ' ' * (8 - column % 8)
    if 32 <= byte < 127:
        return chr(byte)
    return '[x%02x]' % byte


def render(text, top, cursor, rows, columns, inserting):
    """Independent model of the document rows and the cursor cell.

    A row holds `columns` cells; a character that follows a full row starts
    the next one, and a newline after a full row does not add an empty row.
    Rows past the end of the file show '~'.
    """
    start = text.rfind(b'\n', 0, top) + 1
    line_column = 0
    for byte in text[start:top]:
        line_column += len(cells_of(byte, line_column))
    grid, row, column, at = [], '', 0, None
    limit = (rows - 1) * columns
    placed = 0
    for offset in range(top, len(text) + 1):
        if offset == cursor:
            if len(row) == columns and not text[offset:offset + 1] == b'\n':
                at = (len(grid) + 1, 0)
            else:
                at = (len(grid), min(len(row), columns - 1))
        if offset == len(text) or placed >= limit:
            break
        byte = text[offset]
        if byte == 10:
            grid.append(row.ljust(columns))
            placed = len(grid) * columns
            row, line_column = '', 0
            continue
        for cell in cells_of(byte, line_column):
            if placed >= limit:
                break
            if len(row) == columns:
                grid.append(row)
                row = ''
            row += cell
            placed += 1
        line_column += len(cells_of(byte, line_column))
    if row:
        grid.append(row.ljust(columns))
    elif not text and inserting:
        grid.append(' ' * columns)
    grid = grid[:rows - 1]
    grid += ['~'.ljust(columns)] * (rows - 1 - len(grid))
    return grid, at


def run(work, content, keys, rows=25, columns=80):
    (work / 'small.txt').write_bytes(content)
    done = subprocess.run([str(work / 'hostvi'), 'small.txt', keys,
                           str(rows), str(columns)], cwd=work,
                          capture_output=True, timeout=60)
    if done.returncode:
        raise AssertionError('crashed on %r: %s' % (keys, done.stderr[-600:]))
    output = done.stdout.decode('latin-1')
    result = Result(line.split('=', 1) for line in output.split('\n')
                    if '=' in line)
    if 'consistent' not in result:
        return result                       # the editor left or never started
    if (result['exposed'], result['strays'], result['shown']) != ('0', '0', '1'):
        raise AssertionError('cursor visible while drawing, or hidden at the '
                             'key wait, after %r:\n%s' % (keys, output))
    if result['consistent'] != '1':
        raise AssertionError('display differs from a repaint after %r:\n%s'
                             % (keys, output))
    expected, at = render(result.text(), result.number('top'),
                          result.number('cursor'), rows, columns,
                          result['state'] == '2')
    shown = [result['row%02d' % row][:columns] for row in range(rows - 1)]
    if shown != expected or result['at'] != '%d,%d' % at:
        raise AssertionError('display differs from the model after %r:\n%s\n%s'
                             % (keys, '\n'.join(expected), output))
    return result


def line1(text):
    """SMALL with its first line replaced."""
    return text + SMALL[SMALL.index(b'\n'):]


def check_semantics(work):
    cases = [
        # (name, file, keys, expected buffer, expected cursor offset or None)
        ('ESC does not alter the next command', SMALL, r'\eAX\e', line1(b'alpha betaX'), None),
        ('ESC ESC then a command', SMALL, r'\e\eAX\e', line1(b'alpha betaX'), None),
        ('Left in insert mode moves', SMALL, r'llliX<L>Y\e', line1(b'alpYXha beta'), None),
        ('Right in insert mode moves', SMALL, r'iX<R>Y\e', line1(b'XaYlpha beta'), None),
        ('Up in insert mode moves', SMALL, r'jiX<U>Y\e',
         b'aYlpha beta\nXsecond line\nthird\n', None),
        ('Home and End in insert mode', SMALL, r'lliX<H>Y<E>Z\e',
         line1(b'YalXpha betaZ'), None),
        ('undo after an insert-mode move', SMALL, r'iX<R>Y\eu', line1(b'Xalpha beta'), None),
        ('arrows in normal mode', SMALL, r'<D><R><R>x', b'alpha beta\nseond line\nthird\n', 13),
        ('count applies to an arrow', SMALL, r'2<D>x', b'alpha beta\nsecond line\nhird\n', 23),
        ('r then ESC cancels', SMALL, r'r\e', SMALL, 0),
        ('r then an arrow cancels', SMALL, r'r<L>', SMALL, 0),
        ('r replaces', SMALL, r'rZ', line1(b'Zlpha beta'), 0),
        ('r Enter splits the line', SMALL, r'lr\r', b'a\npha beta\nsecond line\nthird\n', None),
        ('undo r Enter at the start of the file', SMALL, r'r\ru', SMALL, None),
        ('undo r Enter at the start of a line', SMALL, r'jr\ru', SMALL, None),
        ('R past the end of the line, Backspace', SMALL, r'$hRxyz\b\e', line1(b'alpha bexy'), 9),
        ('undo R past the end of the line', SMALL, r'$hRxyz\b\eu', SMALL, 8),
        ('R at an unterminated end of file', b'ab', r'lRxyz\e', b'axyz', 3),
        ('undo R at an unterminated end of file', b'ab', r'lRxyz\eu', b'ab', 1),
        ('x on an empty buffer keeps the undo', SMALL, r'3ddxu', SMALL, None),
        ('x takes a count', SMALL, r'3x', line1(b'ha beta'), 0),
        ('a counted x stops at the end of the line', SMALL, r'jj9x',
         b'alpha beta\nsecond line\n\n', 23),
        ('undo a counted x', SMALL, r'l3xu', SMALL, None),
        ('repeat a counted x', SMALL, r'2x.', line1(b'a beta'), 0),
        ('j takes a count', SMALL, r'2j', SMALL, 23),
        ('k takes a count', SMALL, r'G2k', SMALL, 0),
        ('l takes a count', SMALL, r'3l', SMALL, 3),
        ('h takes a count', SMALL, r'$2h', SMALL, 7),
        ('w takes a count', SMALL, r'2w', SMALL, 11),
        ('b takes a count', SMALL, r'j2b', SMALL, 0),
        ('undo an insertion containing a new line', SMALL, r'lliX\rY\eu', SMALL, None),
        ('D deletes to the end of the line', SMALL, r'llD', line1(b'al'), 1),
        ('cc replaces the line', SMALL, r'ccnew\e', line1(b'new'), None),
        ('undo an insertion', SMALL, r'Aabc\eu', SMALL, None),
    ]
    failures = []
    for name, content, keys, text, cursor in cases:
        result = run(work, content, keys)
        if result.text() != text:
            failures.append((name, result.text()))
        elif cursor is not None and result.number('cursor') != cursor:
            failures.append((name, 'cursor ' + result['cursor']))
    assert not failures, failures
    assert run(work, SMALL, r'r\e')['changed'] == '0', 'cancelled r marks modified'
    print('PASS: %d command cases against vi semantics' % len(cases), flush=True)


def check_loading(work):
    result = run(work, SMALL, '')
    assert result['row24'].startswith('"small.txt" 29 characters'), result['row24']
    # An oversized file must never become an empty buffer that :wq can save.
    result = run(work, b'x' * 49999 + b'\n', r':wq\r')
    assert result['main'] == '1' and result['saves'] == '0', dict(result)
    print('PASS: load message stays visible; oversized file is refused', flush=True)


def check_tabs(work):
    result = run(work, TABS, '$')
    assert result['row00'].rstrip() == 'start:  mov     ax,bx   ; comment'
    assert result['row01'].rstrip() == '        ret'
    assert result['at'] == '0,32', result['at']
    assert run(work, TABS, 'jl')['at'] == '1,8'
    # The desired column follows displayed cells across a tab.
    assert run(work, b'\tx\n12345678Y\n', 'lj')['cursor'] == str(3 + 8)
    print('PASS: tabs expand to 8-column stops', flush=True)


def check_viewport(work):
    """Up/Down scroll only as far as needed; pages keep the column."""
    lines = b'01234\n' * 20
    for moves in range(1, 20):                       # 5 document rows
        down = run(work, lines, 'j' * moves, 6, 16)
        assert down.number('top') == max(0, moves - 4) * 6, moves
        up = run(work, lines, 'j' * 19 + 'k' * moves, 6, 16)
        assert up.number('top') == min(19 - moves, 15) * 6, moves
    assert run(work, lines, 'lll^F', 6, 16).number('cursor') == 5 * 6 + 3
    assert run(work, lines, 'lll^F^B', 6, 16).number('cursor') == 3
    # A full row: its newline adds no row, and the cursor stays on the row.
    full = b'1234567890123456\nx\n'
    assert run(work, full, 'j', 6, 16)['at'] == '1,0'
    assert run(work, full, '$', 6, 16)['at'] == '0,15'
    wide = b'x' * 200 + b'\nend\n'                   # taller than the screen
    for moves in (15, 16, 17, 79, 80, 81, 199):
        run(work, wide, 'l' * moves, 6, 16)
        run(work, wide, '$' + 'h' * moves, 6, 16)
    run(work, b'123456789012345\x01Z\n', '$', 6, 16)  # expanded byte wraps
    run(work, b'', 'i', 6, 16)
    rng = random.Random(7)
    moves = ['h', 'j', 'k', 'l', 'w', 'b', '0', '$', 'G', '3G', '^F', '^B',
             '^D', '^U', '<U>', '<D>', '<L>', '<R>', '<H>', '<E>', '<P>', '<N>']
    for _ in range(80):
        content = bytes(rng.choice(b'\n\n\t\t\x01\xe9\x7f  abcdefghijklmnop')
                        for _ in range(rng.randrange(1, 3000)))
        keys = ''.join(rng.choice(moves) for _ in range(rng.randrange(40)))
        run(work, content, keys, rng.randrange(3, 26), rng.randrange(16, 81))
    print('PASS: viewport rules and 80 random geometries match the display model',
          flush=True)


def check_typing(work):
    """Typed characters update one row in place; every state must still match
    the model, including at the right edge and next to tabs and wide bytes."""
    for columns in (20, 80):
        for content in (b'0123456789\n\nend\n', b'\tab\x01cd\nxy\n', b''):
            for at in ('', 'l', '$', 'A', 'j'):
                for count in range(0, columns + 4, 3):
                    start = at if at == 'A' else at + 'i'
                    run(work, content, start + 'q' * count, 10, columns)
                    run(work, content, start + 'q' * count + r'\e', 10, columns)
    print('PASS: typed characters keep the display exact up to and past the '
          'right edge', flush=True)


def check_display_cost(work):
    def document_cells(keys, content=LINES):
        result = run(work, content, keys)
        return result.number('cells') - result.number('status_cells'), result
    base, result = document_cells('j' * 23)
    assert result['scrolls'] == '0'
    scrolled, result = document_cells('j' * 24)
    assert result['scrolls'] == '1' and scrolled - base <= 80, scrolled - base
    assert result['row23'].startswith('L024 ')
    back, result = document_cells('j' * 24 + 'k' * 24)
    assert result['scrolls'] == '2' and back - base <= 160, back - base
    base, _ = document_cells('j' * 10)
    for keys in ('dd', r'o\e', 'yyp', 'P', 'J'):
        cost, result = document_cells('j' * 10 + 'yy' + keys)
        assert int(result['scrolls']) >= 1 and cost - base <= 2 * 80, (keys, cost - base)
    result = run(work, SMALL, '')
    assert result.number('status_cells') < 100, result['status_cells']
    assert result.number('line_clears') >= 1
    print('PASS: scrolling and line edits repaint at most the new rows', flush=True)


def check_tail_moves(work):
    base = run(work, BIG, '').number('moved')
    for keys in ('D', r'cc\e', '20x', 'dd'):
        moved = run(work, BIG, keys).number('moved') - base
        assert moved <= len(BIG), (keys, moved)
    typed = 'i' + 'abcdefghij' * 4 + r'\e'
    undone = run(work, BIG, typed + 'u').number('moved') - run(work, BIG, typed).number('moved')
    assert undone <= len(BIG) + 40, undone
    print('PASS: D, cc, counted x and undo move the tail once', flush=True)


def check_far_search(work):
    result = run(work, NEEDLE, r'/NEEDLE\r')
    assert result.number('cursor') == NEEDLE.index(b'NEEDLE')
    assert result['at'] == '23,9', result['at']
    print('PASS: a distant search hit is shown on the last document row', flush=True)


def check_random_sessions(work):
    alphabet = ['h', 'j', 'k', 'l', 'w', 'b', '0', '$', 'x', '3x', 'dd', '2dd',
                'yy', 'p', 'P', 'J', 'u', '.', 'D', '~', '>>', '<<', 'G', '5G',
                '^F', '^B', '^D', '^U', '<U>', '<D>', '<L>', '<R>', '<H>', '<E>',
                '<P>', '<N>', r'ia b\e', r'Ax\ry\e', r'o\tz\e', r'Oq\e',
                r'iab<L>c<U>d\e', r'Rxy\b\e', 'rZ', r'cwnew\e', 'dw', r'/the\r',
                'n', r'?if\r', 'm', "'", r'\e', r'i\b\bzz\r\e',
                r'ihello world\e', r'A more text here\e', r'ix\e', r'$i12\e',
                r'0iabcdefghijklmnopqrstuvwxyz0123456789\e', r'ia\tb\e']
    for seed in range(40):
        rng = random.Random(seed)
        keys = ''.join(rng.choice(alphabet) for _ in range(120))
        run(work, MIXED if seed % 2 else LINES, keys)
    print('PASS: 40 random sessions keep display and memory consistent', flush=True)


def check_capacity_copies():
    """The platform adapters must report the capacities of yankmem.h."""
    tiny, full = re.findall(r'#define VI_YANK_CAPACITY (\d+)U',
                            (ROOT / 'yankmem.h').read_text())
    def reported(name):
        return re.findall(r'mov ax,(\d+)\s*\n(?:endif\s*\n|else\s*\n)?\s*ret|mov ax,(\d+)\s*\nelse',
                          (ROOT / name).read_text())
    for name, expected in (('yankcpm.asm', {full}), ('yankd20.asm', {full}),
                           ('yankd11.asm', {tiny, full})):
        body = (ROOT / name).read_text()
        body = body[body.index('vi_yseg_capacity_ proc'):body.index('vi_yseg_capacity_ endp')]
        assert set(re.findall(r'mov ax,(\d+)', body)) == expected, name
    print('PASS: adapter capacities match yankmem.h', flush=True)


def main():
    with tempfile.TemporaryDirectory(prefix='vi-host-editor-') as directory:
        work = Path(directory)
        build(work)
        checks = {'semantics': check_semantics, 'loading': check_loading,
                  'tabs': check_tabs, 'viewport': check_viewport,
                  'typing': check_typing, 'display': check_display_cost,
                  'moves': check_tail_moves, 'search': check_far_search,
                  'random': check_random_sessions}
        for name in sys.argv[1:] or checks:
            checks[name](work)
    check_capacity_copies()


if __name__ == '__main__':
    main()
