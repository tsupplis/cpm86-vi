/*
 * STEVIE - ST Editor for VI Enthusiasts   ...Tim Thompson...twitch!tjt...
 */

#include "keyboard.h"
#include "save.h"
#include "stevie.h"
#include "yankmem.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void filetonext(void);
static void nexttoscreen(void);
static int rowsequal(int next_row, int real_row);
static int rowsmoved(int top, int bottom, int k, int up);
static void scrollrows(void);
static void filealloc(void);
static void screenalloc(void);
static void screenerror(void);

/* The editing buffer matches the external yank region. */
#define FILELENG VI_YANK_CAPACITY

int vi_rows;    /* Number of Rows and Columns */
int vi_columns; /* in the current window. */

static char screen_line[VI_SCREEN_MAX_COLUMNS];
static char screen_previous[VI_SCREEN_MAX_COLUMNS];
static char row_changed[VI_SCREEN_MAX_ROWS]; /* desired row != displayed */

char *vi_file_name = NULL; /* Current file name */

char *vi_file_mem; /* The contents of the file, as a single array. */

char *vi_file_max; /* Pointer to the end of allocated space for */
                   /* Filemem. (It points to the first byte AFTER */
                   /* the allocated space.) */

char *vi_file_end; /* Pointer to the end of the file in Filemem. */
                   /* (It points to the byte AFTER the last byte.) */

char *vi_top_char; /* Pointer to the byte in Filemem which is */
                   /* in the upper left corner of the screen. */

char *vi_bot_char; /* Pointer to the byte in Filemem which is */
                   /* just off the bottom of the screen. */

char *vi_curs_char; /* Pointer to byte in Filemem at which the */
                    /* cursor is currently placed. */

unsigned long vi_curs_row;
int vi_curs_col; /* Current position of cursor */

unsigned long vi_curs_vcol; /* Current virtual column, the column number of */
                            /* the file's actual line, as opposed to the */
                            /* column number we're at on the screen.  This */
                            /* makes a difference on lines that span more */
                            /* than one screen line. */

int vi_state = NORMAL; /* This is the current state of the command */
                       /* interpreter. */

unsigned long vi_renum = 0; /* VI_COUNT_MAX + 1 marks an overflowing prefix. */

char *vi_ins_start; /* This is where the latest insert/append */
                    /* mode started. */

int vi_changed = 0; /* Set to 1 if something in the file has been */
                    /* changed and not written out. */

int vi_undo_changed =
    0; /* Modified state before the current undoable change. */

int vi_debug = 0;

int vi_binary = 0; /* Set to 1 if the file should be read and written */
                   /* in binary mode (no cr-lf translation). */

char vi_redo_buff[CMDSIZE]; /* Each command should stuff characters into this */
                            /* buffer that will re-execute itself. */

char vi_undo_buff[CMDSIZE]; /* Each command should stuff characters into this */
                            /* buffer that will undo its effects. */

char vi_ins_buff[CMDSIZE]; /* Each insertion gets stuffed into this buffer. */

char *vi_uncurs_char = NULL; /* Curschar is restored to this before undoing. */

int vi_ninsert = 0;     /* Number of characters in the current insertion. */
int vi_undel_chars = 0; /* Number of characters to delete, when undoing. */
char *vi_ins_ptr = NULL;

char vi_repl_buf[CMDSIZE]; /* Original chars saved during Replace mode. */
int vi_unrpl_chars = 0;    /* Number of chars to restore on undo. */
int vi_unrpl_added = 0;    /* Number of chars Replace mode inserted. */

int main(int argc, char **argv) {
    int mode = 16, status;

    while (argc > 1 && argv[1][0] == '-') {
        switch (argv[1][1]) {
        case 'x':
            mode = 16;
            break;
        case 'o':
            mode = 8;
            break;
        case 'd':
            vi_debug = 1;
            break;
        case 'b':
            vi_binary = 1;
            break;
        }
        argc--;
        argv++;
    }

    if (argc <= 1) {
        windusage();
        exit(1);
    }

    if (!vi_yank_init()) {
        fputs("Unable to reserve external yank/screen memory!\n", stderr);
        return 1;
    }
    if (atexit(vi_yank_close) != 0) {
        vi_yank_close();
        fputs("Unable to register external memory cleanup!\n", stderr);
        return 1;
    }

    if (atexit(vi_key_close) != 0) {
        fputs("Unable to register keyboard cleanup!\n", stderr);
        return 1;
    }
    vi_key_init(windrefreshcursor);
    windinit();

    /* Make sure Rows/Columns are big enough */
    if (vi_rows < 3 || vi_columns < 16) {
        fprintf(stderr, "Rows=%d Columns=%d not big enough!\n", vi_rows,
                vi_columns);
        windexit(0);
    }

    if (!vi_set_filename(argv[1])) {
        fputs("Unable to allocate initial filename!\n", stderr);
        return 1;
    }

    switch (mode) {
    case 8:
        octchars();
        break;
    case 16:
        hexchars();
        break;
    }

    screenalloc();
    filealloc();

    screenclear();

    vi_file_end = vi_file_mem;
    status = readfile(vi_file_name, vi_file_end, 0);
    if (status < 0) {
        /* Never present an unloaded file as an empty buffer to save. */
        windclose();
        fputs("File too long or unreadable; nothing loaded.\n", stderr);
        return 1;
    }
    if (status == 1)
        filemess("[New File]");
    vi_top_char = vi_curs_char = vi_file_mem;

    updatescreen();
    edit();
    windexit(0);
    return 0;
}

/*
 * filetonext()
 *
 * Based on the current value of Topchar, transfer a screenfull of
 * stuff from Filemem to Nextscreen, and update Botchar.
 */

/* Blank screen_line from col to the right edge and store it as desired row. */
static void padrow(int row, int col) {
    memset(screen_line + col, ' ', (unsigned)(vi_columns - col));
    if (!vi_screen_store(VI_SCREEN_NEXT, row, screen_line))
        screenerror();
}

/* The frame on screen: its top and the end of file when it was built. */
static char *drawn_top, *drawn_end;

int updateinserted(unsigned n) {
    char *p = vi_curs_char;          /* first character after the new ones */
    unsigned tail, i;
    unsigned col = (unsigned)vi_curs_col; /* the cursor was here before */
    int c;

    if (drawn_top != vi_top_char || drawn_end + n != vi_file_end ||
        vi_curs_vcol != (unsigned long)col)
        return 0;
    for (tail = 0; p + tail < vi_file_end && p[tail] != '\n'; tail++)
        if (col + n + tail + 1 >= (unsigned)vi_columns)
            return 0;
    if (col + n + tail + 1 >= (unsigned)vi_columns)
        return 0;
    for (i = 0; i < n + tail; i++) {
        c = (unsigned char)p[(int)i - (int)n];
        if (c < ' ' || vi_char_width[c] != 1)
            return 0;
    }
    if (!vi_screen_load(VI_SCREEN_REAL, (int)vi_curs_row, screen_line))
        screenerror();
    memcpy(screen_line + col, p - n, n + tail);
    if (!vi_screen_store(VI_SCREEN_REAL, (int)vi_curs_row, screen_line))
        screenerror();
    /* One cell at the cursor is an echo; more would show the cursor running
     * along the row tail. */
    if (n + tail > 1)
        windcursor(0);
    windgoto((int)vi_curs_row, (int)col);
    windputrun(screen_line + col, n + tail);
    if (n + tail > 1) {
        windgoto((int)vi_curs_row, (int)(col + n));
        windcursor(1);
    }
    drawn_end = vi_file_end;
    vi_bot_char += n;
    vi_curs_col += n;
    vi_curs_vcol += n;
    return 1;
}

static void filetonext(void) {
    int row, col;
    unsigned position = 0, endscreen, run;
    char *memp = vi_top_char;
    char *lastmemp = vi_top_char;
    char extra[16];
    int nextra = 0;
    int c;
    int n;
    /* lcol is the line column of colp, the last point where it was needed;
     * NULL until a tab asks, when the top row starts inside a line. */
    unsigned lcol = 0;
    char *colp = vi_top_char == vi_file_mem || vi_top_char[-1] == '\n'
                     ? vi_top_char : NULL;

    /* The number of rows shown is Rows-1. */
    /* The last line is the status/command line. */
    endscreen = (vi_rows - 1) * vi_columns;
    drawn_top = vi_top_char;
    drawn_end = vi_file_end;

    row = col = 0;
    while (position < endscreen && (memp < vi_file_end || nextra > 0)) {

        /* Get the next character to put on the screen. */

        /* The 'extra' array contains the extra stuff that is */
        /* inserted to represent special characters (tabs, and */
        /* other non-printable stuff.  The order in the 'extra' */
        /* array is reversed. */

        if (nextra > 0)
            c = extra[--nextra];
        else {
            if (col < vi_columns) {
                /* Plain characters: copy the run up to the row end at once. */
                run = (unsigned)(vi_columns - col);
                if (run > (unsigned)(vi_file_end - memp))
                    run = (unsigned)(vi_file_end - memp);
                run = (unsigned)(vi_plain_run(memp, memp + run) - memp);
                if (run) {
                    memcpy(screen_line + col, memp, run);
                    memp += run;
                    col += (int)run;
                    position += run;
                    if (col == vi_columns)
                        padrow(row, col);
                    continue;
                }
            }
            lastmemp = memp;
            c = (unsigned)(0xff & (*memp++));
            /* when getting a character from the file, we */
            /* may have to turn it into something else on */
            /* the way to putting it into 'Nextscreen'. */
            if ((n = vi_char_width[c]) <= 1)
                ; /* ordinary character: nothing to do per keystroke */
            else if (c == '\t') {
                /* Blanks up to the next tab stop. The column is summed
                 * only here, from the last point where it was known. */
                lcol = (unsigned)(colp ? vi_column_from(colp, (unsigned long)lcol, lastmemp)
                                       : vi_line_column(lastmemp));
                n = VI_WIDTH(c, lcol);
                lcol += n;
                colp = memp;
                for (nextra = 0; nextra < n - 1; nextra++)
                    extra[nextra] = ' ';
                c = ' ';
            } else {
                const char *p;
                nextra = 0;
                p = vi_char_text((unsigned char)c);
                /* copy 'ch-str'ing into 'extra' in reverse */
                while (n > 1)
                    extra[nextra++] = p[--n];
                c = p[0];
            }
        }

        if (c == '\n') {
            colp = memp;
            lcol = 0;
            if (col < vi_columns)
                padrow(row, col);
            row++;
            position = row * vi_columns;
            col = 0;
            continue;
        }
        /* store the character in Nextscreen */
        if (col >= vi_columns) {
            row++;
            col = 0;
        }
        screen_line[col] = c;
        position++;
        col++;
        if (col == vi_columns)
            padrow(row, col);
    }
    /* If we stopped before finishing the current file character,
     * Botchar is where that character began, else memp. */
    if (position >= endscreen && nextra > 0)
        vi_bot_char = lastmemp;
    else
        vi_bot_char = memp;

    if (col != 0) {
        if (col < vi_columns)
            padrow(row, col);
        row++;
    } else if (vi_file_end == vi_file_mem && vi_state == INSERT) {
        padrow(0, 0);
        row = 1;
    }
    screen_line[0] = '~';
    for (; row < vi_rows - 1; row++)
        padrow(row, 1);
}

/*
 * nexttoscreen
 *
 * Transfer the contents of Nextscreen to the screen, using Realscreen
 * to avoid unnecessary output.
 */

static int rowsequal(int next_row, int real_row) {
    if (!vi_screen_load(VI_SCREEN_NEXT, next_row, screen_line) ||
        !vi_screen_load(VI_SCREEN_REAL, real_row, screen_previous))
        screenerror();
    return memcmp(screen_line, screen_previous, (unsigned)vi_columns) == 0;
}

/* Do desired rows top..bottom equal the displayed ones moved by k rows? */
static int rowsmoved(int top, int bottom, int k, int up) {
    int row;

    for (row = top; row + k <= bottom; row++)
        if (!(up ? rowsequal(row, row + k) : rowsequal(row + k, row)))
            return 0;
    return 1;
}

/* When the changed rows are the displayed ones moved up or down (a viewport
 * scroll, or lines inserted/deleted above them), move them on the console
 * and in the real image, leaving only the new rows to the cell diff. */
static void scrollrows(void) {
    int top, bottom, first, k, row, from, up = 0;

    for (top = 0; top < vi_rows - 1 && !row_changed[top]; top++)
        ;
    for (bottom = vi_rows - 2; bottom > top && !row_changed[bottom]; bottom--)
        ;
    /* The first changed row may be the edited line itself: also try below
     * it. Keep at least two displayed rows, or repainting is as cheap. */
    for (first = top; first <= top + 1; first++)
        for (k = 1; k < bottom - first; k++)
            for (up = 1; up >= 0; up--)
                if (rowsmoved(first, bottom, k, up))
                    goto found;
    return;
found:
    if (!windscroll(first, bottom, up ? k : -k))
        return; /* not worth it on this console: repaint */
    for (row = up ? first : bottom; row >= first && row <= bottom;
         row += up ? 1 : -1) {
        from = up ? row + k : row - k;
        if (from < first || from > bottom)
            memset(screen_previous, ' ', (unsigned)vi_columns);
        else if (!vi_screen_load(VI_SCREEN_REAL, from, screen_previous))
            screenerror();
        if (!vi_screen_store(VI_SCREEN_REAL, row, screen_previous))
            screenerror();
        row_changed[row] = 1;
    }
}

static void nexttoscreen(void) {
    char nc;
    int row, col, first, changed;
    int gorow = -1, gocol = -1;

    for (row = 0; row < vi_rows - 1; row++)
        row_changed[row] = !rowsequal(row, row);
    scrollrows();
    for (row = 0; row < vi_rows - 1; row++) {
        if (!row_changed[row])
            continue;
        if (!vi_screen_load(VI_SCREEN_NEXT, row, screen_line) ||
            !vi_screen_load(VI_SCREEN_REAL, row, screen_previous))
            screenerror();
        changed = 0;
        for (col = 0; col < vi_columns;) {
            if ((nc = screen_line[col]) != screen_previous[col]) {
                changed = 1;
                if (!(gorow == row && gocol == col))
                    windgoto(gorow = row, gocol = col);
                if (nc == '~' && col == 0) {
                    windcolor(2);
                    windputc(nc);
                    windcolorreset();
                    col++;
                } else if ((unsigned char)nc < ' ') {
                    windputc(nc);
                    col++;
                } else {
                    first = col;
                    do {
                        col++;
                    } while (col < vi_columns &&
                             screen_line[col] != screen_previous[col] &&
                             (unsigned char)screen_line[col] >= ' ');
                    windputrun(screen_line + first, (unsigned)(col - first));
                }
                gocol = col;
            } else
                col++;
        }
        if (changed && !vi_screen_store(VI_SCREEN_REAL, row, screen_line))
            screenerror();
    }
    windrefresh();
}

void updatescreen(void) {
    filetonext();
    windcursor(0);
    nexttoscreen();
    windgoto((int)vi_curs_row, vi_curs_col);
    windcursor(1);
    windrefresh();
}

void screenclear(void) {
    int row;

    windcursor(0);
    windclear();
    memset(screen_line, ' ', (unsigned)vi_columns);
    for (row = 0; row < vi_rows; row++) {
        if (!vi_screen_store(VI_SCREEN_REAL, row, screen_line) ||
            !vi_screen_store(VI_SCREEN_NEXT, row, screen_line))
            screenerror();
    }
    windrefresh();
}

static void filealloc(void) {
    vi_mark = NULL;
    if ((vi_file_mem = malloc((unsigned)FILELENG)) == NULL) {
        fprintf(stderr, "Unable to allocate %u bytes for file memory!\n",
                (unsigned)FILELENG);
        exit(1);
    }
    vi_file_max = vi_file_mem + FILELENG;
}

static void screenalloc(void) {
    if (!vi_screen_configure((unsigned)vi_rows, (unsigned)vi_columns))
        screenerror();
}

static void screenerror(void) {
    fputs("Unable to access external screen memory!\n", stderr);
    exit(1);
}

/* Return 1 for an open failure, -1 for a rolled-back read, or 0 on success. */
int readfile(char *fname, char *fromp,
             int nochangename) /* if 1, don't change the Filename */
{
    FILE *f;
    char buff[128];
    char *p, *insertp = fromp;
    const char *error = NULL;
    int c;
    unsigned n, used, space, unprint = 0;
    long remaining;

    snprintf(buff, sizeof buff, "Reading %s...", fname);
    message(buff);

    if (!nochangename) {
        if (!vi_set_filename(fname))
            return -1;
        fname = vi_file_name;
    }

    remaining = vi_binary ? vi_file_length(fname) : -1L;
    if ((f = fopen(fname, "r")) == NULL) {
        if (nochangename)
            message("Unable to open file for reading!");
        return (1);
    }

    /* Read file into buffer until EOF or CP/M SUB char */
    n = 0;
    do {
        used = 0;
        space = vi_byte_span(vi_file_end, vi_file_max);
        while (used < sizeof buff && remaining != 0L && (c = getc(f)) != EOF &&
               (vi_binary || c != 0x1A)) {
            if (remaining > 0L)
                remaining--;
            /* Skip CR; lines are terminated by LF alone internally. */
            if (!vi_binary && c == '\r')
                continue;
            if (used >= space) {
                error = "File too long; read cancelled!";
                break;
            }
            if (!(isprint(c) || isspace(c)))
                unprint++;
            buff[used++] = c;
        }
        if (error)
            break;
        if (used != 0) {
            /* Reuse the status buffer; move the tail once per filtered chunk.
             */
            memmove(fromp + used, fromp, vi_byte_span(fromp, vi_file_end));
            memcpy(fromp, buff, used);
            fromp += used;
            vi_file_end += used;
            n += used;
        }
    } while (used == sizeof buff);
    if (ferror(f))
        error = "Read/close failed; read cancelled!";
    if (fclose(f) == EOF)
        error = "Read/close failed; read cancelled!";
    if (error) {
        memmove(insertp, fromp, vi_byte_span(fromp, vi_file_end));
        vi_file_end -= n;
        message((char *)error);
        return -1;
    }
    vi_mark_adjust(insertp, n, 0);
    if (!vi_binary && unprint > 0) {
        sprintf(
            buff,
            "%u unprintable chars!  Perhaps binary mode (-b) should be used?",
            unprint);
        message(buff);
        /* sleep(2); */
    }
#ifdef VI_TINY
    if (unprint > 0)
        p = "\"%s\" %u characters (%u un-printable)";
    else
        p = "\"%s\" %u characters";
#else
    if (unprint > 0)
        p = "\"%s\" %u characters (%u un-printable)  (Press 'H' for help)";
    else
        p = "\"%s\" %u characters  (Press 'H' for help)";
#endif
    snprintf(buff, sizeof buff, p, fname, n, unprint);
    message(buff);
    return (0);
}

static char getcbuff[CMDSIZE];
static char *getcnext = NULL;
static int getc_stuffed;

int stuffin(char *s) {
    unsigned pending = getcnext == NULL ? 0 : strlen(getcnext);
    unsigned length = strlen(s);

    if (length == 0)
        return 1;
    if (length > sizeof getcbuff - 1 - pending) {
        message("Replay buffer full; command rejected!");
        return 0;
    }
    if (pending)
        memmove(getcbuff, getcnext, pending);
    memcpy(getcbuff + pending, s, length + 1);
    getcnext = getcbuff;
    return 1;
}

void addtobuff(char *s, int c1, int c2, int c3, int c4, int c5, int c6) {
    char *p = s;
    if ((*p++ = c1) == '\0')
        return;
    if ((*p++ = c2) == '\0')
        return;
    if ((*p++ = c3) == '\0')
        return;
    if ((*p++ = c4) == '\0')
        return;
    if ((*p++ = c5) == '\0')
        return;
    if ((*p++ = c6) == '\0')
        return;
}

int vgetc(void) {
    if (getcnext != NULL) {
        int nextc = (unsigned char)*getcnext++;
        getc_stuffed = 1;
        if (*getcnext == '\0') {
            *getcbuff = '\0';
            getcnext = NULL;
        }
        return (nextc);
    }
    getc_stuffed = 0;
    return (vi_key_read());
}

int vstuffed(void) { return getc_stuffed; }

int vpeekc(void) {
    if (getcnext != NULL)
        return (*getcnext);
    return (-1);
}

/*
 * anyinput -- TEST-ONLY INTERFACE. No production code calls it.
 *
 * Returns non-zero while stuffed input is still queued, that is the command
 * text that stuffin()/addtobuff() queued for vgetc() (undo, redo and counted
 * replays). Keys waiting at the keyboard are not counted.
 *
 * Callers, both outside the shipped editor:
 *  - test/test_buffer_runtime.py, native probe: drains a replay with
 *    `while (anyinput()) vi_test_donormal(vgetc());` and checks that nothing
 *    is left queued afterwards.
 *  - test/test_editor_state.py, host harness: asserts the queue is empty or
 *    not after stuffin() and after a replay was read back.
 *
 * It is still linked into all six binaries, because the linker takes whole
 * objects: about 20 bytes each. Production code must use vpeekc() instead.
 * Delete this function and its stevie.h declaration when those two tests no
 * longer call it.
 */

int anyinput(void) {
    if (getcnext != NULL)
        return (1);
    return (0);
}
