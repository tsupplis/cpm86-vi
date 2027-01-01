/* Private CP/M console backend: setup, raw input and Concurrent key codes. */
#include "keycpm.h"
#include "keyboard.h"
#include "oscpm.h"
#include "sgtty.h"
extern int bdos(int fn, int argument);

static int concurrent_keys;
static int bdos_waits; /* BDOS 3+: function 6/FDh blocks */

#define GETCH_BUFLEN 64
static char getch_buffer[GETCH_BUFLEN];
static int getch_size, getch_offset;

/* Wait in the OS for a key, without echo. BDOS 3 and later have a waiting
 * direct console input. BDOS 2 (CP/M-86 1.x) has none: ask the BIOS console
 * input (entry 3) through function 50; its argument is {entry, CX, DX}. */
static int blocking_read(void) {
    static char conin[5] = {3, 0, 0, 0, 0};
    if (bdos_waits)
        return bdos(6, 253) & 255;
    return bdos(50, (int)conin) & 255;
}

static int legacy_read(int wait) {
    int c, d;
    if (getch_size > 0) {
        c = (unsigned char)getch_buffer[getch_offset];
        getch_size--;
        getch_offset = (getch_offset + 1) % GETCH_BUFLEN;
        return c;
    }
    if (!(c = bdos(6, 0xFF))) {
        if (!wait)
            return -1;
        c = blocking_read();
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
    c = blocking_read();
    for (i = 0; i < (int)sizeof codes; i++)
        if (c == codes[i])
            return VI_KEY_UP + i;
    return c == 0xD3 ? 127 : c; /* Delete */
}

int vi_cpm_key_init(void) {
    unsigned identity;
    struct sgttyb stty;
    identity = vi_cpm_os_identity();
    bdos_waits = (identity & 255) >= 0x30;
    /* Key codes from the BDOS: Concurrent systems, and BDOS 4.1 or later
     * (DOS Plus, identity 1041h). */
    concurrent_keys = ((identity & 255) >= 0x30 && ((identity >> 8) & 5) != 0) ||
                      (identity & 255) >= 0x41;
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
    getch_size = getch_offset = 0;
}

int vi_cpm_key_read(int wait) {
    if (!concurrent_keys)
        return legacy_read(wait);
    if (!wait && !(bdos(11, 0) & 255))
        return -1;
    return concurrent_read();
}

