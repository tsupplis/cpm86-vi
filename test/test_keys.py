#!/usr/bin/env python3
"""Test the keyboard module through its public API; mock only hardware calls."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'keyboard.c').read_text()
STUB = r'''
#ifndef TEST_SGTTY_H
#define TEST_SGTTY_H
struct sgttyb { int sg_flags; };
#define CRMOD 16
#define CBREAK 2
#define RAW 32
#define TIOCSETP 1
int ioctl(int, int, struct sgttyb *);
#endif
'''
PROBE = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "keyboard.h"
#include "sgtty.h"
static int version, keys[128], count, offset, reads, bios_reads, waits;
static int expansions, resets, modes, blocks;
/* BIOS keyboard model: polls that found no key, the most allowed in the
 * current wait (-1: any), and reads that had to block. */
static int empty_polls, poll_limit = -1, bios_blocks;
/* Keys come from BDOS 6/FDh, function-key expansion off, on Concurrent
 * systems and on BDOS 4.1 or later (DOS Plus). */
static int bdos_system(void) {
    return ((version & 255) >= 0x30 && ((version >> 8) & 5)) ||
           (version & 255) >= 0x41;
}
static void queue(int key) { assert(count < 128); keys[count++] = key; }
static int take_key(void) {
    int key;
    assert(offset < count); key = keys[offset++];
    if (offset == count) count = offset = 0;
    bios_reads++;
    return key;
}
static void on_wait(void) { waits++; }
unsigned vi_cpm_os_identity(void) { return version; }
int ioctl(int fd, int request, struct sgttyb *s) {
    assert(fd == 0 && request == TIOCSETP);
    assert(s->sg_flags == (CRMOD | (bdos_system() ? CBREAK : RAW)));
    modes++; return 0;
}
int bdos(int fn, int arg) {
    int key;
    if (fn == 2) {
        assert(bdos_system());
        assert(arg == 27 || arg == '6' || arg == '7');
        expansions++; return 0;
    }
    if (fn == 11) { assert(bdos_system()); return count ? 255 : 0; }
    if (fn == 50) {             /* CP/M-86 1.x: BIOS console input */
        assert((version & 255) < 0x30);  /* argument: near pointer, 8086 only */
        arg = 253;
    } else {
        assert(fn == 6);
        assert(arg == 255 || (arg == 253 && (version & 255) >= 0x30));
        assert(!bdos_system() || arg == 253);
    }
    reads++;
    if (arg == 253 && !count) { blocks++; queue('z'); } /* arrives while blocked */
    if (!count) return 0;
    key = keys[offset++];
    if (offset == count) count = offset = 0;
    return key;
}
int vi_bios_key_read(void) {
    if (!count) { bios_blocks++; queue('z'); } /* arrives while blocked */
    return take_key();
}
int vi_bios_key_ready(void) {
    if (!count) {
        empty_polls++;
        assert(poll_limit < 0 || empty_polls <= poll_limit); /* no poll loop */
    }
    return count != 0;
}
#include "keys.c"
static void expect(int value) {
    int before = reads + bios_reads;
    assert(vi_key_peek() == value);
    before = reads + bios_reads;
    assert(vi_key_peek() == value);
    assert(vi_key_read() == value);
    assert(reads + bios_reads == before);
}
static void decode(int input, int expected, int navigation) {
    int direct;
    assert(vi_key_decode_command(input, &direct) == expected);
    assert(direct == navigation);
}
static void check_closed(void) {
    assert(expansions == (bdos_system() ? 4 : 0));
}
int main(void) {
    /* CP/M-86 1.1, CCP/M-86 3.1, CDOS 4.1, DOS Plus 1.2, and a
     * non-Concurrent BDOS 3.1, which keeps the legacy path. */
    int versions[] = {0x1022,0x1431,0x1441,0x1041,0x1031};
    int v, i, before;
    /* Up Down Left Right Home End PgUp PgDn Ins, then Delete. */
    int scans[] = {0x48,0x50,0x4b,0x4d,0x47,0x4f,0x49,0x51,0x52,0x53};
    int bdos_codes[] = {0xc8,0xd0,0xcb,0xcd,0xc7,0xcf,0xc9,0xd1,0xd2,0xd3};
    char finals[] = "ABDCH\032I\nL\177";      /* VT sequence final bytes */
    char commands[] = "kjhl0$\002\006";
    for (v=0; v<5; v++) {
#ifdef __CPM86__
        version = versions[v];
#else
        version = 0;
#endif
        expansions = modes = reads = bios_reads = waits = 0;
        vi_key_init(on_wait);
#ifdef __CPM86__
        assert(modes == 1);
#endif
        assert(expansions == (bdos_system() ? 2 : 0));
        assert(vi_key_peek() == -1 && waits == 0);
#ifdef __VTCMD__
        blocks = 0;             /* an empty blocking read waits in the OS */
        assert(vi_key_read() == 'z' && blocks == 1);
        assert(vi_key_peek() == -1 && blocks == 1);
#endif
        queue('a'); queue('b'); queue(233);
        expect('a'); expect('b'); expect(233);
        assert(vi_key_peek() == -1 && waits == 0);
        /* A lone ESC is the ESC key, also when another key follows later. */
        queue(27); queue(8); queue(0x11);
        expect(27); expect(8); expect(0x11);
        queue(27); expect(27); queue('A'); expect('A');
        for(i=0;i<10;i++) {
            int key = i == 9 ? 127 : VI_KEY_UP + i;
            if (bdos_system()) queue(bdos_codes[i]);
#if defined(__PCBIOS__) || defined(__MSDOS__)
            else queue(scans[i] << 8);
#else
            else {
                /* The legacy console sends End and PgDn as bare bytes. */
                if (i == 5 || i == 7) key = finals[i];
                else if (i < 9) {
                    queue(27);
#ifdef __VT100__
                    queue('[');
#endif
                }
                queue(finals[i]);
            }
#endif
            expect(key);
        }
        assert(vi_key_peek() == -1);
        if (bdos_system()) assert(bios_reads == 0);
#if defined(__VTCMD__)
        if (!bdos_system()) {
            /* An unknown sequence is delivered byte by byte, ESC first. */
            queue(27);
#ifdef __VT100__
            queue('[');
#endif
            queue('Z'); queue(27); queue(27);
            expect(27);
#ifdef __VT100__
            expect('[');
#endif
            expect('Z'); expect(27); expect(27);
        }
#endif
#if defined(__PCBIOS__) || defined(__MSDOS__)
        if(!bdos_system()) {
            queue(0x3b00); assert(vi_key_peek() == -1 && waits == 0);
            /* An empty wait is one check, the display callback once, then
             * one blocking BIOS read: never a polling loop. */
            empty_polls = bios_blocks = 0; poll_limit = 1;
            assert(vi_key_read() == 'z' && waits == 1);
            assert(empty_polls == 1 && bios_blocks == 1);
            poll_limit = -1;
        }
#endif
        decode('x','x',0);
        decode(27,27,0);                 /* ESC never alters the next key */
        decode('A','A',0);
        for(i=0;i<8;i++) decode(VI_KEY_UP + i, commands[i], 1);
        decode(VI_KEY_INS,-1,1);
        decode(26,'$',1); decode(10,6,1);
#ifdef __CPM86__
        decode(0x13,'h',0); decode(0x05,'k',0); decode(0x18,'j',0);
        decode(0x04,0x04,0);             /* Ctrl-D stays half a page down */
        decode(0x11,-1,0); decode('E','0',0);
        decode(0x11,-1,0); decode('X','$',0);
        decode(0x11,-1,0); decode('?',-1,0);
#else
        decode(0x11,0x11,0);
#endif
        /* Closing clears buffered bytes and incomplete decoder prefixes. */
        queue('q'); assert(vi_key_peek() == 'q');
#ifdef __CPM86__
        decode(0x11,-1,0);
#endif
        before = expansions;
        vi_key_close(); vi_key_close();
        assert(expansions == before + (bdos_system() ? 2 : 0));
        vi_key_init(on_wait);
        assert(vi_key_peek() == -1);
        decode('A','A',0);
        vi_key_close();
    }
    /* Application-owned atexit cleanup must also run on error exit paths. */
    expansions = 0;
    assert(atexit(check_closed) == 0);
    assert(atexit(vi_key_close) == 0);
    vi_key_init(on_wait);
    puts("PASS: OS dispatch, read/peek, navigation, literals, decoding, lifecycle");
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='vi-keyboard-') as directory:
    work = Path(directory)
    (work / 'sgtty.h').write_text(STUB)
    (work / 'keys.c').write_text(source)
    (work / 'probe.c').write_text(PROBE)
    profiles = [('cpm52', ['-D__CPM86__', '-D__VTCMD__', '-D__VT52__']),
                ('cpm100', ['-D__CPM86__', '-D__VTCMD__', '-D__VT100__']),
                ('cpmbios', ['-D__CPM86__', '-D__PCBIOS__']),
                ('dos1', ['-D__MSDOS__=1']), ('dos2', ['-D__MSDOS__=2'])]
    for name, flags in profiles:
        subprocess.run([os.environ.get('CC_HOST', 'cc'), '-std=gnu89',
                        '-fsanitize=address,undefined', *flags,
                        '-I'+str(work), '-I'+str(ROOT), str(work/'probe.c'),
                        *([str(ROOT/'keycpm.c')] if name.startswith('cpm') else []),
                        '-o', str(work/'probe')], check=True)
        subprocess.run([str(work/'probe')], check=True, timeout=10)
        print(name, 'PASS', flush=True)
