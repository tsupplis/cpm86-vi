/*
 * STevie - ST editor for VI enthusiasts.     ...Tim Thompson...twitch!tjt...
 */

#include <ctype.h>
#include <stdio.h>
#include "stevie.h"
#include "keyboard.h"

static void donormal(int c);
static void insertchar(int c);
static int insertroom(int n, int reserve_eof);
static int insertbyte(int c, int reserve_eof);
static int gethexchar(void);
static void endinsert(void);
static void insertmove(int key);

void edit(void) {
    int c, c1, c2;
    char *p;
    /* Buffer to save original chars overwritten in Replace mode,
     * so backspace can restore them. */
    static char replbuf[CMDSIZE];
    static char *replptr = NULL;
    static int repladded; /* Typed past the end of the line: inserted. */

    vi_renum = 0;

    /* position the display and the cursor at the top of the file. */
    vi_top_char = vi_file_mem;
    vi_curs_char = vi_file_mem;
    vi_curs_row = vi_curs_col = 0;

    {
        int laststate = vi_state; /* keep the file message until a change */
        for (;;) {
            /* Figure out where the cursor is based on Curschar. */
            cursupdate();
            /* Only (re)announce the mode when it actually changes, so a
             * command's own message (e.g. "File not written out...") isn't
             * immediately clobbered on the very next loop iteration. */
            if (vi_state != laststate) {
                if (vi_state == INSERT)
                    message("Insert Mode");
                else if (vi_state == REPLACE)
                    message("Replace Mode");
                else if (vi_state == NORMAL)
                    message("Normal Mode");
                laststate = vi_state;
            }
            /* printf("Curschar=(%d,%d) row/col=(%d,%d)",
                Curschar,*Curschar,Cursrow,Curscol); */
            windgoto((int)vi_curs_row, vi_curs_col);
            windrefresh();
            c = vgetc();
            switch (vi_state) {
            case NORMAL: {
                int navigation;
                c = vi_key_decode_command(c, &navigation);
                if (c < 0)
                    break;
                if (navigation) {
                    normal(c);
                    vi_renum = 0;
                } else
                    donormal(c);
            } break;
            case INSERT:
                /* We're in insert mode. */
                if (c > 255) {
                    insertmove(c);
                    break;
                }
                switch (c) {
                case '\033': /* an ESCape ends input mode */
                    c1 = 1;
                    /* If we're past the end of the file, (which should */
                    /* only happen when we're editing a new file or a */
                    /* file that doesn't have a newline at the end of */
                    /* the line), add a newline automatically. */
                    if (vi_curs_char >= vi_file_end) {
                        if (!vstuffed() &&
                            (vi_file_end == vi_file_mem || vi_file_end[-1] != '\n'))
                            c1 = insertbyte('\n', 0);
                        if (vi_curs_char > vi_file_mem)
                            vi_curs_char--;
                    }

                    /* Don't end up on a '\n' if you can help it. */
                    if (vi_curs_char > vi_file_mem && *vi_curs_char == '\n' &&
                        *(vi_curs_char - 1) != '\n') {
                        vi_curs_char--;
                    }
                    vi_state = NORMAL;
                    if (c1)
                        message("");
                    endinsert();
                    cursupdate();
                    updatescreen();
                    break;
                case '\b':
                    if (vi_curs_char <= vi_ins_start)
                        beep();
                    else {
                        char *target;
                        vi_curs_char--;
                        target = vi_curs_char;
                        delchar();
                        /* delchar() may back Curschar up further to avoid */
                        /* landing on a trailing newline (for Normal mode); */
                        /* Insert mode always wants it exactly at 'target'. */
                        vi_curs_char = target;
                        vi_ins_ptr--;
                        vi_ninsert--;
                        cursupdate();
                        updatescreen();
                    }
                    break;
                case '\030': /* control-x */
                {
                    message("Hex byte: enter two hexadecimal digits");
                    c1 = gethexchar();
                    c2 = gethexchar();
                    c = 16 * hextoint(c1) + hextoint(c2);
                    if (vi_debug)
                        printf("(c=%d)", c);
                    if (insertbyte(c, !vstuffed()))
                        message("Insert Mode");
                    cursupdate();
                    updatescreen();
                    break;
                }
                case 0x16: /* ^V — insert next character literally */
                    c = vgetc();
                    if (c <= 255)
                        insertbyte(c, !vstuffed());
                    cursupdate();
                    updatescreen();
                    break;
                case 0x09: /* Tab — expand to spaces unless preceded by ^V */
                    if (!insertroom(4, !vstuffed()))
                        break;
                    if (vi_byte_span(vi_file_end, vi_file_max) <= 5U) {
                        message("Can't add anything, file is too big!");
                        break;
                    }
                    for (c1 = 0; c1 < 4; c1++)
                        insertbyte(' ', !vstuffed());
                    cursupdate();
                    updatescreen();
                    break;
                case 0x0F:
                    break;
                case 0x0D: /* <CR> */
                case 0x0A: /* <CR> */
                    insertchar(0x0A);
                    c = 0x0D;
                    /* This is SUPPOSED to fall down into 'default' */
                    break;
                default:
                    insertchar(c);
                    break;
                }
                break;
            case REPLACE:
                /* Initialise save buffer on first entry */
                if (replptr == NULL) {
                    replptr = replbuf;
                    repladded = 0;
                }
                if (c > 255) {
                    beep();
                    break;
                }
                switch (c) {
                case '\033': /* ESC exits replace mode */
                    /* Don't end up on a '\n' or past the end of the file. */
                    if (vi_curs_char > vi_file_mem &&
                        *(vi_curs_char - 1) != '\n' &&
                        (vi_curs_char >= vi_file_end || *vi_curs_char == '\n'))
                        vi_curs_char--;
                    vi_state = NORMAL;
                    /* Save originals for undo */
                    vi_unrpl_chars = (int)(replptr - replbuf);
                    vi_unrpl_added = repladded;
                    if (vi_unrpl_chars > 0 || repladded > 0) {
                        char *s = replbuf, *d = vi_repl_buf;
                        int k = vi_unrpl_chars;
                        while (k-- > 0)
                            *d++ = *s++;
                        vi_undo_changed = vi_changed;
                    }
                    replptr = NULL;
                    cursupdate();
                    updatescreen();
                    break;
                case '\b': /* backspace: newest typed character first */
                    if (repladded > 0) {
                        repladded--;
                        p = --vi_curs_char;
                        delchar();
                        vi_curs_char = p;
                        cursupdate();
                        updatescreen();
                    } else if (replptr > replbuf) {
                        replptr--;
                        vi_curs_char--;
                        *vi_curs_char = *replptr;
                        CHANGED;
                        cursupdate();
                        updatescreen();
                    } else {
                        beep();
                    }
                    break;
                default:
                    if (isprint(c) || c == '\t') {
                        /* Save original char before overwriting */
                        if (replptr < replbuf + sizeof(replbuf) - 1) {
                            /* If at end of file or newline, insert instead */
                            if (vi_curs_char >= vi_file_end || *vi_curs_char == '\n') {
                                p = vi_file_end;
                                inschar(c);
                                if (vi_file_end != p)
                                    repladded++;
                            } else {
                                *replptr++ = *vi_curs_char;
                                *vi_curs_char++ = c;
                                CHANGED;
                            }
                            cursupdate();
                            updatescreen();
                        } else {
                            message("Replace buffer full; use Backspace or Escape.");
                        }
                    }
                    break;
                }
                break;
            }
        }
    }
}

/*
 * donormal(c)
 *
 * Feed a character to the Normal-mode command interpreter, first
 * collecting any leading digits into 'Prenum'.
 */
static void donormal(int c)
{
    if ((vi_renum > 0 && isdigit(c)) || (isdigit(c) && c != '0')) {
        vi_renum = vi_count_digit(vi_renum, c - '0');
        return;
    }
    /* Forget the last message: a command that repeats the same warning
     * (e.g. "Pattern not found" on two failed searches in a row) must
     * still show it, not have it silently suppressed as unchanged. */
    clearlastmess();
    normal(c);
    vi_renum = 0;
}

/* Close the current insertion: record its undo extent and repeat text. */
static void endinsert(void)
{
    char *p = vi_redo_buff, *q = vi_ins_buff;

    vi_uncurs_char = vi_ins_start;
    vi_undel_chars = vi_ninsert;
    while (q < vi_ins_ptr)
        *p++ = *q++;
    *p++ = '\033';
    *p = '\0';
}

/* A navigation key ends the insertion, moves, and starts a new one there.
 * Unlike normal mode, the cursor may rest just past the end of a line. */
static void insertmove(int key)
{
    char *p = vi_curs_char;

    endinsert();
    switch (key) {
    case VI_KEY_LEFT:
        if (p > vi_file_mem && p[-1] != '\n')
            p--;
        break;
    case VI_KEY_RIGHT:
        if (p < vi_file_end && *p != '\n')
            p++;
        break;
    case VI_KEY_HOME:
        while (p > vi_file_mem && p[-1] != '\n')
            p--;
        break;
    case VI_KEY_END:
        while (p < vi_file_end && *p != '\n')
            p++;
        break;
    case VI_KEY_INS:
        break;
    default:
        /* Line moves need a cursor on a character. */
        if (p >= vi_file_end && p > vi_file_mem)
            vi_curs_char = p - 1;
        if (key == VI_KEY_UP || key == VI_KEY_PGUP)
            oneup(key == VI_KEY_UP ? 1U : (unsigned)(vi_rows - 1));
        else
            onedown(key == VI_KEY_DOWN ? 1U : (unsigned)(vi_rows - 1));
        p = vi_curs_char;
    }
    vi_curs_char = p;
    resetundo();
    vi_ins_start = p;
    vi_ninsert = 0;
    vi_ins_ptr = vi_ins_buff;
    *vi_ins_ptr++ = 'i';
}

static int insertroom(int n, int reserve_eof)
{
    int reserve = reserve_eof ? 3 : 2;

    /* Reserve the replay terminator and a possible automatic EOF newline. */
    if (vi_ins_ptr - vi_ins_buff > CMDSIZE - reserve - n ||
        vi_ninsert > UNDO_LIMIT - (reserve_eof ? 1 : 0) - n) {
        message("Insert buffer full; use Backspace or Escape.");
        return 0;
    }
    return 1;
}

static int insertbyte(int c, int reserve_eof)
{
    if (!insertroom(1, reserve_eof))
        return 0;
    if (vi_byte_span(vi_file_end, vi_file_max) <= (reserve_eof ? 2U : 1U)) {
        message("Can't add anything, file is too big!");
        return 0;
    }
    inschar(c);
    *vi_ins_ptr++ = c;
    vi_ninsert++;
    return 1;
}

static void insertchar(int c)
{
    char *p;
    int n = 0, physical = !vstuffed();

    if (physical && (c < ' ' || c >= 127)) {
        insertbyte(c, 1);
    } else {
        p = vi_ins_ptr;
        for (;;) {
            if (insertroom(n + 1, physical)) {
                if (vi_byte_span(vi_file_end, vi_file_max) > (unsigned)n + 1U + physical)
                    p[n++] = c;
                else
                    message("Can't add anything, file is too big!");
            }
            if (physical) {
                if (n == 2)
                    break;
                c = vi_key_peek();
                if (c < ' ' || c >= 127)
                    break;
            } else {
                c = vpeekc();
                if (c == '\033' || c == -1)
                    break;
            }
            c = vgetc();
        }
        if (n) {
            p[n] = '\0';
            insstr(p);
            vi_ins_ptr += n;
            vi_ninsert += n;
            if (physical && updateinserted((unsigned)n))
                return; /* shown in place: no frame rebuild */
        }
    }
    cursupdate();
    updatescreen();
}

static int gethexchar(void) {
    int c;

    for (;;) {
        windgoto((int)vi_curs_row, vi_curs_col);
        windrefresh();
        c = vgetc();
        if (hextoint(c) >= 0)
            break;
        clearlastmess();
        message("Expecting a hexidecimal character (0-9 or a-f)");
        beep();
        /* sleep(1); */
    }
    return (c);
}

void getout(void) {
    windgoto(vi_rows - 1, 0);
    windrefresh();
    putchar('\r');
    putchar('\n');
    windexit(0);
}

/* Advance the cursor by n display cells. */
static void cursor_cells(unsigned n)
{
    unsigned room = (unsigned)(vi_columns - vi_curs_col);

    if (n <= room) {
        vi_curs_col += (int)n;
        return;
    }
    n -= room + 1; /* cells after the first one of the next row */
    vi_curs_row += 1 + n / (unsigned)vi_columns;
    vi_curs_col = (int)(n % (unsigned)vi_columns) + 1;
}

/* Use the renderer's delayed wrap: a full row does not consume another
 * row until the next display cell, and its newline must not wrap twice. */
static void cursor_position(void)
{
    char *p, *q;
    int c, n;
    /* lcol is the line column of colp, summed only when a tab needs it;
     * NULL until then when the top row starts inside a line. */
    unsigned lcol = 0;
    char *colp = vi_top_char == vi_file_mem || vi_top_char[-1] == '\n'
                     ? vi_top_char : NULL;

    vi_curs_row = vi_curs_col = vi_curs_vcol = 0;
    for (p = vi_top_char; p < vi_curs_char; p++) {
        q = vi_plain_run(p, vi_curs_char);
        if (q != p) {
            cursor_cells((unsigned)(q - p));
            if ((p = q) == vi_curs_char)
                break;
        }
        c = (unsigned char)*p;
        if (c == '\n') {
            vi_curs_row++;
            vi_curs_col = 0;
            colp = p + 1;
            lcol = 0;
        } else {
            n = vi_char_width[c];
            if (c == '\t') {
                lcol = (unsigned)(colp ? vi_column_from(colp, (unsigned long)lcol, p)
                                       : vi_line_column(p));
                n = VI_WIDTH(c, lcol);
                lcol += n;
                colp = p + 1;
            }
            cursor_cells((unsigned)n);
        }
    }
    if (vi_curs_col == vi_columns) {
        if (vi_curs_char < vi_file_end && *vi_curs_char == '\n')
            vi_curs_col--;      /* EOL after an exactly full row */
        else {
            vi_curs_row++;
            vi_curs_col = 0;
        }
    }
    /* The desired column belongs to the logical line, even when its first
     * screen row has scrolled off the top. Match the displayed char widths. */
    p = vi_curs_char;
    while (p > vi_file_mem && p[-1] != '\n')
        p--;
    q = vi_plain_run(p, vi_curs_char);
    vi_curs_vcol = vi_column_from(q, (unsigned long)(q - p), vi_curs_char);
}

/* Advance one visible text row, keeping expanded characters intact when
 * one straddles the boundary. This also works for lines taller than a screen. */
static char *next_screen_row(char *p)
{
    char *start = p;
    int col = 0;
    int n;
    unsigned base = 0; /* column of start; only its tab-stop phase matters */
    int known = p == vi_file_mem || p[-1] == '\n';

    while (p < vi_file_end) {
        if (*p == '\n') return p + 1;
        n = vi_char_width[(unsigned char)*p];
        if (*p == '\t') {
            if (!known) {
                base = (unsigned)vi_line_column(start);
                known = 1;
            }
            n = VI_WIDTH('\t', base + col);
        }
        if (col + n > vi_columns && p > start) return p;
        col += n;
        p++;
        if (col >= vi_columns) {
            if (p < vi_file_end && *p == '\n') p++;
            return p;
        }
    }
    return p;
}

void cursupdate(void)
{
    char *p;
    char *oldtop = vi_top_char;

    if (vi_file_end == vi_file_mem)
        vi_top_char = vi_curs_char = vi_file_mem;
    else if (vi_curs_char < vi_top_char) {
        /* Reveal the row containing the cursor at the top, just as moving
         * down reveals it at the bottom. Never recenter by half a screen. */
        p = vi_curs_char;
        while (p > vi_file_mem && p[-1] != '\n') p--;
        vi_top_char = p;
        while ((p = next_screen_row(vi_top_char)) > vi_top_char &&
               p <= vi_curs_char)
            vi_top_char = p;
    }
    cursor_position();
    if (vi_curs_row >= vi_rows - 1) {
        /* Advance by the whole excess before measuring again, so a distant
         * cursor costs one pass and not one pass per row. */
        unsigned long excess = vi_curs_row - (unsigned long)(vi_rows - 2);
        while (excess-- > 0) {
            p = next_screen_row(vi_top_char);
            if (p <= vi_top_char || p > vi_curs_char) break;
            vi_top_char = p;
        }
        cursor_position();
    }
    while (vi_curs_row >= vi_rows - 1) {
        p = next_screen_row(vi_top_char);
        if (p <= vi_top_char || p > vi_curs_char) break;
        vi_top_char = p;
        cursor_position();
    }
    if (vi_top_char != oldtop) updatescreen();
}

/*
 * oneright
 * oneleft
 * onedown
 * oneup
 *
 * Move one char {right,left,down,up}.  Return 1 when
 * sucessful, 0 when we hit a boundary (of a line, or the file).
 */

int oneright(void) {
    char *p;

    p = vi_curs_char;
    if ((*p++) == '\n' || p >= vi_file_end || *p == '\n')
        return (0);
    vi_curs_char++;
    return (1);
}

int oneleft(void) {
    char *p;

    p = vi_curs_char;
    if (*p == '\n' || p == vi_file_mem || *(p - 1) == '\n')
        return (0);
    vi_curs_char--;
    return (1);
}

void beginline(void) {
    while (oneleft())
        ;
}

int oneup(unsigned n) {
    char *p, *np;
    unsigned long savevcol;
    unsigned k;

    savevcol = vi_curs_vcol;
    p = vi_curs_char;
    for (k = 0; k < n; k++) {
        /* Look for the previous line */
        if ((np = prevline(p)) == NULL) {
            /* If we've at least backed up a little .. */
            if (k > 0)
                break; /* to update the cursor, etc. */
            else
                return (0);
        }
        p = np;
    }
    /* Both directions leave viewport adjustment to the common cursupdate
     * call, after the final desired column has been selected. */
    /* try to advance to the same (virtual) column */
    /* that we were at before. */
    vi_curs_char = coladvance(p, savevcol);
    return (1);
}

int onedown(unsigned n) {
    char *p, *np;
    unsigned k;

    p = vi_curs_char;
    for (k = 0; k < n; k++) {
        /* Look for the next line */
        if ((np = nextline(p)) == NULL) {
            if (k > 0)
                break;
            else
                return (0);
        }
        p = np;
    }
    /* try to advance to the same (virtual) column */
    /* that we were at before. */
    vi_curs_char = coladvance(p, vi_curs_vcol);
    return (1);
}
