/*
 * STevie - ST editor for VI enthusiasts.    ...Tim Thompson...twitch!tjt...
 */

#include "stevie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "yankmem.h"
#ifdef __CPM86__
#include "oscpm.h"
#include "vidcpm.h"
extern int bdos(int fn, int argument);
#endif
#include "gitver.h"

#ifdef __MSDOS__
#define __PCBIOS__
#endif

/* Build-variant version string for the ":v" command; lives here since
 * window.c is already compiled once per variant with the right macros.
 * Hierarchical: OS first (__CPM86__ / __MSDOS__=1 / __MSDOS__=2), then
 * screen/keyboard technique within it. */
char *viversion(void) {
    static char buf[80];

#if defined(__CPM86__)
#if defined(__PCBIOS__)
    sprintf(buf, "VI for CP/M-86 %s (bios mode)", GIT_VERSION);
#elif defined(__VTCMD__) && defined(__VT52__)
    sprintf(buf, "VI for CP/M-86 %s (vt52 mode)", GIT_VERSION);
#elif defined(__VTCMD__) && defined(__VT100__)
    sprintf(buf, "VI for CP/M-86 %s (vt100 mode)", GIT_VERSION);
#else
    sprintf(buf, "VI for CP/M-86 %s (unknown mode)", GIT_VERSION);
#endif
#elif defined(__MSDOS__) && __MSDOS__ == 1
#if defined(__PCBIOS__)
    sprintf(buf, "VI for PC-DOS 1.1 %s (bios mode)", GIT_VERSION);
#else
    sprintf(buf, "VI for PC-DOS 1.1 %s (unknown mode)", GIT_VERSION);
#endif
#elif defined(__MSDOS__) && __MSDOS__ == 2
#if defined(__PCBIOS__)
    sprintf(buf, "VI for PC-DOS 2.0 %s (bios mode)", GIT_VERSION);
#else
    sprintf(buf, "VI for PC-DOS 2.0 %s (unknown mode)", GIT_VERSION);
#endif
#else
    sprintf(buf, "VI version %s (unknown mode)", GIT_VERSION);
#endif
    return buf;
}

/* Usage message shown when no filename was given; wording depends on the
 * OS's path/drive syntax. Lives here (not main.c) to keep main.c OS-agnostic.
 */
void windusage(void) {
#if defined(__CPM86__)
    fprintf(stderr, "Usage: vi [-xodb] [user/][drive:]file\n");
#else
    fprintf(stderr, "Usage: vi [-xodb] [drive:]file\n");
#endif
}

#if defined(__CPM86__)
/* BDOS function 12 (Get System Version Number): AL holds the version
 * packed as (major<<4)|minor in hex (e.g. 0x31 = 3.1); AH identifies the
 * BDOS variant (CP/M-86, Concurrent CP/M-86, ...) and is ignored here. */
int cpm_version_below(int major, int minor) {
    int ver = vi_cpm_os_identity() & 0xff;
    int vmajor = (ver >> 4) & 0xf;
    int vminor = ver & 0xf;
    return (vmajor < major) || (vmajor == major && vminor < minor);
}
#endif

/* ------------------------------------------------------------------ */
/* VT52/VT100 terminal escape-code implementation                      */
/* ------------------------------------------------------------------ */
#if defined(__VTCMD__)

#include <unistd.h>

static void winderror(void) {
    fputs("Unable to write terminal output!\n", stderr);
    exit(1);
}

static void windout(const char *text, unsigned length) {
    /* Keep legacy stdio output ordered before the descriptor-level write. */
    if (fflush(stdout) == EOF ||
        write(fileno(stdout), text, length) != (int)length)
        winderror();
}

void windinit(void) {
    vi_columns = 80;
    vi_rows = 24;
}

void windrefreshcursor(void) {
    /* Terminal consoles retain their own cursor position while waiting. */
}

void windgoto(int r, int c) {
#if defined(__VT52__)
    char position[4];
    position[0] = '\033';
    position[1] = 'Y';
    position[2] = r + 0x20;
    position[3] = c + 0x20;
    windout(position, sizeof position);
#elif defined(__VT100__)
    char position[24];
    unsigned length;
    length = (unsigned)sprintf(position, "\033[%d;%dH", r + 1, c + 1);
    windout(position, length);
#endif
}

void windclose(void) {
    windclear();
    windgoto(0, 0);
    windcursor(1);
    windrefresh();
#ifdef __CPM86__
    vi_cpm_video_close();
#endif
}

void windclreol(void) {
#if defined(__VT52__)
    printf("\033K");
#elif defined(__VT100__)
    printf("\033[K");
#endif
}

/* VT52 has no scrolling region: delete a line at one end of the range and
 * insert one at the other, which also puts the rows below back in place.
 * DOS Plus (identity 1041h) takes as long for one such line as for about
 * 530 characters (measured under PCE), so only one-line moves pay there. */
int windscroll(int top, int bottom, int lines) {
    int n = lines > 0 ? lines : -lines;
#if defined(__VT52__)
#if defined(__CPM86__)
    if (n > 1 && vi_cpm_os_identity() == 0x1041)
        return 0;
#endif
    while (n-- > 0) {
        windgoto(lines > 0 ? top : bottom, 0);
        printf("\033M");
        windgoto(lines > 0 ? bottom : top, 0);
        printf("\033L");
    }
#elif defined(__VT100__)
    printf("\033[%d;%dr", top + 1, bottom + 1);
    windgoto(lines > 0 ? bottom : top, 0);
    while (n-- > 0)
        printf(lines > 0 ? "\033D" : "\033M");
    printf("\033[r");
#endif
    return 1;
}

void windcursor(int on) {
#if defined(__VT52__)
    /* CP/M-86 1.x reports BDOS 2.2 and uses ESC m/n.
     * Later consoles use ESC e/f. */
    if (cpm_version_below(3, 0))
        printf(on ? "\033m" : "\033n");
    else
        printf(on ? "\033e" : "\033f");
#elif defined(__VT100__)
    printf(on ? "\033[?25h" : "\033[?25l");
#endif
}

void windcolor(int fg) {
#if defined(__VT52__)
    /* ESC b <c> sets foreground colour (CGA: 2=green) */
    printf("\033b%c", (char)fg);
#elif defined(__VT100__)
    /* ANSI SGR: 30+fg for foreground (0=black,1=red,2=green,...) */
    printf("\033[3%dm", fg);
#endif
}

void windcolorreset(void) {
#if defined(__VT52__)
    /* Restore default foreground colour (white=7) */
    printf("\033b\007");
#elif defined(__VT100__)
    printf("\033[0m");
#endif
}

void windclear(void) {
#if defined(__VT52__)
    printf("\033E");
#elif defined(__VT100__)
    printf("\033[2J\033[H");
#endif
}

void windstr(char *s) { printf("%s", s); }

void windputc(int c) { putchar(c); }

void windputrun(const char *text, unsigned length) { windout(text, length); }

void windrefresh(void) {
    if (fflush(stdout) == EOF)
        winderror();
}

void beep(void) { putchar('\007'); }

#endif /* __VTCMD__ */

/* ------------------------------------------------------------------ */
/* MS-DOS implementation (PC BIOS INT 10h, no ANSI.SYS required)       */
/* ------------------------------------------------------------------ */
#if defined(__PCBIOS__)

#include "vidbios.h"

static int curattr = 7;    /* current text attribute (white on black) */
static int cur_row, cur_col; /* our own idea of where the cursor is */

void windinit(void) {
    /* No video mode or page select here: querying/forcing the mode
     * (AH=0Fh/AH=0) hung or exited immediately on CGA/MDA adapters.
     * CP/M-86 and DOS both already leave the display in a valid 80x25
     * text mode (mono on MDA, colour on CGA/EGA/VGA) before we start. */
    vi_columns = 80;
    /* Match the 24-line convention of the vivt52/vivt100 CP/M-86 builds;
     * plain DOS gets the full 25-line BIOS text mode. */
#if defined(__CPM86__)
    vi_rows = 24;
#else
    vi_rows = 25;
#endif
    /* Force a known cursor position right away; don't rely on CP/M-86's
     * console (or the display page it may have left active) to have
     * left the BIOS cursor anywhere sane for us. */
    windgoto(0, 0);
}

void windgoto(int r, int c) {
    cur_row = r;
    cur_col = c;
    /* AH=2: set cursor position, BH=page, DH=row, DL=column */
    vi_bios_goto(r, c);
}

/* Runs once before a key wait that blocks in the BIOS: re-issue our cursor
 * position without changing it, and on CP/M give it to the CP/M console too.
 * CP/M-86 1.x redraws its status line every second (TIMERINT in its BIOS,
 * on INT 1Ch) and then restores the cursor position its own console last
 * set. We draw through INT 10h behind that console, so without this the
 * cursor jumps to where CP/M's last output ended. The sequence is the
 * console's cursor address, ESC Y row+32 column+32, sent by direct console
 * output (BDOS 6). */
void windrefreshcursor(void) {
#ifdef __CPM86__
    bdos(6, 27);
    bdos(6, 'Y');
    bdos(6, cur_row + ' ');
    bdos(6, cur_col + ' ');
#endif
    windgoto(cur_row, cur_col);
}

void windclose(void) {
    windclear();
    windgoto(0, 0);
    windcursor(1);
    windrefresh();
#ifdef __CPM86__
    vi_cpm_video_close();
    /* Leave the CP/M console's own cursor state at home as well. */
    printf("\033E\033Y%c%c", 0x20, 0x20);
#endif
}

/* One repeated-character BIOS write; the cursor stays where it was. */
void windclreol(void) {
    static char blanks[VI_SCREEN_MAX_COLUMNS];

    if (blanks[0] == 0)
        memset(blanks, ' ', sizeof blanks);
    vi_bios_run(blanks, (unsigned)(vi_columns - cur_col), cur_row, cur_col,
                vi_columns);
    vi_bios_goto(cur_row, cur_col);
}

int windscroll(int top, int bottom, int lines) {
    vi_bios_scroll(top, bottom, vi_columns - 1, lines);
    return 1;
}

void windcursor(int on) {
    /* AH=1: set cursor shape; a start-scanline past the end hides it */
    vi_bios_cursor(on);
}

void windcolor(int fg) { curattr = fg & 0x0f; }

void windcolorreset(void) { curattr = 7; }

void windclear(void) { vi_bios_clear(vi_rows - 1); }

void windputc(int c) {
    /* Re-assert our own tracked position before writing: CP/M-86 runs a
     * background clock/status update on its own that can silently move
     * the BIOS cursor while we're blocked waiting for a keystroke, so we
     * can't trust "wherever the cursor already is" to still be ours.
     * AH=2 sets it, then AH=0eh writes the char and auto-advances. */
    vi_bios_putc(cur_row, cur_col, c);
    cur_col++;
    if (cur_col >= vi_columns) {
        cur_col = 0;
        cur_row++;
    }
}

void windstr(char *s) {
    while (*s)
        windputc(*s++);
}

/* Runs stay within one row. Position through the BIOS API before each run
 * so virtualized consoles also receive the cursor coordinates.
 * AH=0Ah preserves cell attributes; windgoto leaves the cursor after the text
 * when the complete row span has been written. */
void windputrun(const char *text, unsigned length) {
    vi_bios_run(text, length, cur_row, cur_col, vi_columns);
    cur_col += length;
    if (cur_col >= vi_columns) {
        cur_col -= vi_columns;
        cur_row++;
    }
    windgoto(cur_row, cur_col);
}

void windrefresh(void) { /* Need a redraw here? */ }

void beep(void) { putchar('\007'); }

#endif /* __PCBIOS__ */

void windexit(int r) {
    windclose();
    printf("Bye ...\n");
    exit(r);
}
