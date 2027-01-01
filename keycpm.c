/* Private CP/M console backend: setup, raw input and Concurrent key codes. */
#include "keycpm.h"
#include "keyboard.h"
#include "oscpm.h"
#include "sgtty.h"
extern int bdos(int fn, int argument);
extern void vi_key_idle(void);

static int concurrent_keys;
static int classic_idle;

#define GETCH_BUFLEN 64
static char getch_buffer[GETCH_BUFLEN];
static int getch_size, getch_offset;

static int legacy_read(int wait) {
    int c, d;
    if (getch_size > 0) {
        c = (unsigned char)getch_buffer[getch_offset];
        getch_size--;
        getch_offset = (getch_offset + 1) % GETCH_BUFLEN;
        return c;
    }
    while (!(c = bdos(6, 0xFF))) {
        if (!wait)
            return -1;
        vi_cpm_key_idle();
    }
    while (getch_size < GETCH_BUFLEN && (d = bdos(6, 0xFF))) {
        getch_buffer[(getch_offset + getch_size) % GETCH_BUFLEN] = d;
        getch_size++;
    }
    return c;
}

static int concurrent_read(void) {
    static unsigned char codes[] = {0xC8, 0xD0, 0xCB, 0xCD, 0xC7,
                                    0xCF, 0xC9, 0xD1, 0xD2};
    int c, i;
    c = bdos(6, 253) & 255; /* OS wait: suspend until a character arrives. */
    for (i = 0; i < (int)sizeof codes; i++)
        if (c == codes[i])
            return VI_KEY_UP + i;
    return c == 0xD3 ? 127 : c; /* Delete */
}

int vi_cpm_key_init(void) {
    unsigned identity;
    struct sgttyb stty;
    identity = vi_cpm_os_identity();
    classic_idle = (identity & 255) < 0x30;
    concurrent_keys = (identity & 255) >= 0x30 && ((identity >> 8) & 5) != 0;
    /* Classic BDOS 2 buffers typeahead that BDOS 6 cannot retrieve.
     * RAW keeps normal C output on the same direct console interface
     * as our input. CRMOD retains the runtime's LF-to-CRLF mapping. */
    stty.sg_flags = CRMOD | (concurrent_keys ? CBREAK : RAW);
    ioctl(0, TIOCSETP, &stty);
    getch_size = getch_offset = 0;
    if (concurrent_keys) {
        bdos(2, 27);
        bdos(2, '6');
    }
    return concurrent_keys;
}

void vi_cpm_key_close(void) {
    if (concurrent_keys) {
        bdos(2, 27);
        bdos(2, '7');
    }
    concurrent_keys = 0;
    classic_idle = 0;
    getch_size = getch_offset = 0;
}

int vi_cpm_key_read(int wait) {
    if (!concurrent_keys)
        return legacy_read(wait);
    if (!wait && !(bdos(11, 0) & 255))
        return -1;
    return concurrent_read();
}

void vi_cpm_key_idle(void) {
    if (classic_idle)
        vi_key_idle();
}
