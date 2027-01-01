/* Host console and BIOS key source for the unmodified editor sources.
 * Usage: hostvi FILE KEYS [ROWS COLUMNS]. Prints the final state as
 * key=value lines. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "stevie.h"

#define MAX_ROWS 25
#define MAX_COLUMNS 80
static int ROWS = MAX_ROWS, COLUMNS = MAX_COLUMNS;
static char grid[MAX_ROWS][MAX_COLUMNS], repaint[MAX_ROWS][MAX_COLUMNS];
static int row, column;
static unsigned long cells, status_cells, scrolls, line_clears;
static int keys[8192], key_count, key_next;

/* Cursor visibility, as the user sees it. exposed counts screen changes made
 * with the cursor visible, other than one echoed cell at the key-wait
 * position. strays counts key waits before which the cursor was visible in
 * the other screen area (document rows / status row) than the wait itself. */
static int shown = 1, echoed, wait_row, wait_column, seen_document, seen_status;
static unsigned long exposed, strays;

static void cursor_seen(void) {
    if (shown && row == ROWS - 1)
        seen_status = 1;
    else if (shown)
        seen_document = 1;
}
static void drawing(int echo) {
    if (!shown)
        return;
    if (echo && !echoed && row == wait_row && column == wait_column)
        echoed = 1;
    else
        exposed++;
}
static void key_wait(void) {
    if (row == ROWS - 1 ? seen_document : seen_status)
        strays++;
    seen_document = seen_status = echoed = 0;
    wait_row = row;
    wait_column = column;
}
static jmp_buf finished;
static int exit_code = -1, saves;
unsigned long host_moved_bytes;

int vi_main(int argc, char **argv);

void *host_memmove(void *to, const void *from, size_t length) {
    host_moved_bytes += length;
    return memmove(to, from, length);
}

char *viversion(void) { return "host"; }
void windusage(void) {}
void windinit(void) { vi_columns = COLUMNS; vi_rows = ROWS; }
void windgoto(int r, int c) { row = r; column = c; cursor_seen(); }
void windcursor(int on) { shown = on; cursor_seen(); }
void windcolor(int fg) { (void)fg; }
void windcolorreset(void) {}
void windrefresh(void) {}
void beep(void) {}
void windclear(void) { drawing(0); memset(grid, ' ', sizeof grid); }
void windclose(void) {}
void windexit(int r) { exit_code = r; longjmp(finished, 1); }
void windputc(int c) {
    drawing(1);
    if (row < ROWS && column < COLUMNS)
        grid[row][column] = (char)c;
    cells++;
    if (row == ROWS - 1)
        status_cells++;
    if (++column >= COLUMNS) {
        column = 0;
        row++;
    }
}
void windstr(char *s) { while (*s) windputc(*s++); }
void windputrun(const char *text, unsigned length) {
    while (length--)
        windputc((unsigned char)*text++);
}
void windclreol(void) {
    line_clears++;
    drawing(0);
    memset(grid[row] + column, ' ', (size_t)(COLUMNS - column));
}
int windscroll(int top, int bottom, int lines) {
    int n = lines > 0 ? lines : -lines, r;
    scrolls++;
    drawing(0);
    if (top < 0 || bottom >= ROWS - 1 || top > bottom || n > bottom - top) {
        puts("error=scroll outside the document rows");
        exit(1);
    }
    for (r = 0; r + n <= bottom - top; r++) {
        if (lines > 0)
            memcpy(grid[top + r], grid[top + r + n], (size_t)COLUMNS);
        else
            memcpy(grid[bottom - r], grid[bottom - r - n], (size_t)COLUMNS);
    }
    for (r = 0; r < n; r++)
        memset(grid[lines > 0 ? bottom - r : top + r], ' ', (size_t)COLUMNS);
    return 1;
}

/* Input ends the run from the keyboard wait, as a user walking away would. */
void windrefreshcursor(void) {
    if (key_next >= key_count) {
        key_wait();
        longjmp(finished, 1);
    }
}
int vi_bios_key_ready(void) { return key_next < key_count; }
int vi_bios_key_read(void) { key_wait(); return keys[key_next++]; }

const char *vi_save_file(const char *name, const char *start, const char *end,
                         int binary) {
    (void)name; (void)start; (void)end; (void)binary;
    saves++;
    return NULL;
}
long vi_file_length(const char *name) { (void)name; return -1L; }

/* \e ESC, \r Enter, \b Backspace, ^x control; <U><D><L><R><H><E><P><N>
 * are the BIOS scan codes of the navigation keys. */
static void parse(const char *s) {
    static const char names[] = "UDLRHEPN";
    static const int scans[] = {0x48, 0x50, 0x4b, 0x4d, 0x47, 0x4f, 0x49, 0x51};
    for (; *s; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            keys[key_count++] = *s == 'e' ? 27 : *s == 'r' ? 13 : *s == 'b' ? 8 : *s;
        } else if (*s == '<' && s[1] && s[2] == '>' && strchr(names, s[1])) {
            keys[key_count++] = scans[strchr(names, s[1]) - names] << 8;
            s += 2;
        } else if (*s == '^' && s[1]) {
            keys[key_count++] = *++s & 31;
        } else
            keys[key_count++] = (unsigned char)*s;
    }
}

int main(int argc, char **argv) {
    char *arguments[3];
    char *p;
    int r, result = -1, consistent;
    int cursor_row, cursor_column;

    if (argc != 3 && argc != 5)
        return 2;
    if (argc == 5) {
        ROWS = atoi(argv[3]);
        COLUMNS = atoi(argv[4]);
    }
    memset(grid, ' ', sizeof grid);
    parse(argv[2]);
    arguments[0] = "vi";
    arguments[1] = argv[1];
    arguments[2] = NULL;
    if (!setjmp(finished))
        result = vi_main(2, arguments);
    printf("main=%d\nexit=%d\nsaves=%d\n", result, exit_code, saves);
    if (result >= 0 || exit_code >= 0)
        return 0; /* no editor state to report */
    cursor_row = row;
    cursor_column = column;
    printf("state=%d\nchanged=%d\n", vi_state, vi_changed);
    printf("cursor=%u\ntop=%u\n", (unsigned)(vi_curs_char - vi_file_mem),
           (unsigned)(vi_top_char - vi_file_mem));
    printf("at=%d,%d\n", cursor_row, cursor_column);
    printf("cells=%lu\nstatus_cells=%lu\nscrolls=%lu\nline_clears=%lu\n",
           cells, status_cells, scrolls, line_clears);
    printf("moved=%lu\n", host_moved_bytes);
    printf("exposed=%lu\nstrays=%lu\nshown=%d\n", exposed, strays, shown);
    printf("buffer=");
    for (p = vi_file_mem; p < vi_file_end; p++)
        printf("%02x", (unsigned char)*p);
    putchar('\n');
    for (r = 0; r < ROWS; r++)
        printf("row%02d=%.*s\n", r, COLUMNS, grid[r]);
    /* The incremental display must equal a repaint from scratch. */
    memcpy(repaint, grid, sizeof repaint);
    screenclear();
    cursupdate();
    updatescreen();
    consistent = row == cursor_row && column == cursor_column;
    for (r = 0; r < ROWS - 1; r++)
        if (memcmp(repaint[r], grid[r], (size_t)COLUMNS))
            consistent = 0;
    printf("consistent=%d\n", consistent);
    if (!consistent)
        for (r = 0; r < ROWS - 1; r++)
            if (memcmp(repaint[r], grid[r], (size_t)COLUMNS))
                printf("differs%02d=%.*s\n", r, COLUMNS, grid[r]);
    return 0;
}
