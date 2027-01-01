/* Keyboard boundary: platform input, key decoding and command-key mapping. */
#include "keyboard.h"
#ifdef __MSDOS__
#define __PCBIOS__
#endif
#ifdef __CPM86__
#include "keycpm.h"
#endif

static int concurrent_keys;
static int peeked = -1;
static int cpm_prefix;
static void (*wait_hook)(void);

#if defined(__PCBIOS__)

#include "keybios.h"

static int source(int wait) {
    static char scans[] = "\110\120\113\115\107\117\111\121\122";
    int c, al, ah;

    for (;;) {
#ifdef __CPM86__
        /* Not reached on Concurrent systems or BDOS 4.1 and later, which
         * read keys from the BDOS. CP/M-86 1.x moves the BIOS cursor behind
         * a program blocked in INT 16h (seen: left at row 3, column 0), so
         * poll and re-assert it on every pass. */
        while (!vi_bios_key_ready()) {
            if (!wait)
                return -1;
            if (wait_hook)
                (*wait_hook)();
        }
#else
        /* DOS: block in INT 16h, which a multitasking kernel turns into a
         * real wait for this task. */
        if (!vi_bios_key_ready()) {
            if (!wait)
                return -1;
            if (wait_hook)
                (*wait_hook)();
        }
#endif
        c = vi_bios_key_read();
        al = c & 0xff;
        ah = (c >> 8) & 0xff;
        if (al != 0)
            return al;
        /* Extended key: no ASCII, decode the BIOS scan code in AH. */
        if (ah == 0x53)
            return 127; /* Delete */
        for (al = 0; al < 9; al++)
            if (ah == (unsigned char)scans[al])
                return VI_KEY_UP + al;
    }
}

#elif defined(__VTCMD__)

static int source(int wait) { return vi_cpm_key_read(wait); }

#endif /* __PCBIOS__ / __VTCMD__ */

#if defined(__VTCMD__)
/* Bytes read ahead while testing for an escape sequence, oldest first. */
static int ahead[3], ahead_count;

static int take(int wait) {
    int c;
    if (!ahead_count)
        return source(wait);
    c = ahead[0];
    ahead[0] = ahead[1];
    ahead[1] = ahead[2];
    ahead_count--;
    return c;
}

static void unread(int c) {
    ahead[2] = ahead[1];
    ahead[1] = ahead[0];
    ahead[0] = c;
    ahead_count++;
}

static int sequence_key(int c) {
    static char finals[] = "ABDCH\0I\0L"; /* VI_KEY_UP order; no End/PgDn */
    int i;
    for (i = 0; i < 9; i++)
        if (c > 0 && c == finals[i])
            return VI_KEY_UP + i;
    return 0;
}

/* The console delivers a key's whole sequence at once, so an ESC with
 * nothing already waiting behind it is the ESC key. */
static int next_key(int wait) {
    int c, d, e = -1, key;

    c = take(wait);
    if (c != 27 || concurrent_keys)
        return c;
    if ((d = take(0)) < 0)
        return c;
#if defined(__VT100__)
    if (d == '[' && (e = take(0)) >= 0 && (key = sequence_key(e)) != 0)
        return key;
    if (e >= 0)
        unread(e);
#else
    if ((key = sequence_key(d)) != 0)
        return key;
#endif
    unread(d);
    return c;
}
#else
#define next_key source
#endif

void vi_key_init(void (*on_wait)(void)) {
#ifdef __CPM86__
    concurrent_keys = vi_cpm_key_init();
#endif
    wait_hook = on_wait;
    peeked = -1;
    cpm_prefix = 0;
#if defined(__VTCMD__)
    ahead_count = 0;
#endif
}

void vi_key_close(void) {
#ifdef __CPM86__
    vi_cpm_key_close();
#endif
    concurrent_keys = 0;
    cpm_prefix = 0;
    peeked = -1;
    wait_hook = 0;
}

int vi_key_read(void) {
    int c;
    if (peeked >= 0) {
        c = peeked;
        peeked = -1;
        return c;
    }
#if defined(__CPM86__) && defined(__PCBIOS__)
    if (concurrent_keys)
        return vi_cpm_key_read(1);
#endif
    return next_key(1);
}

int vi_key_peek(void) {
    if (peeked >= 0)
        return peeked;
#if defined(__CPM86__) && defined(__PCBIOS__)
    if (concurrent_keys)
        peeked = vi_cpm_key_read(0);
    else
#endif
        peeked = next_key(0);
    return peeked;
}

/* Normal-mode mapping also sees replayed command bytes. Insert/literal
 * input receives vi_key_read() results unmapped. */
int vi_key_decode_command(int c, int *navigation) {
    static char commands[] = "kjhl0$\002\006";
    int prefix = cpm_prefix;

    cpm_prefix = 0;
    *navigation = 1;
    if (c >= VI_KEY_UP)
        return c <= VI_KEY_PGDN ? commands[c - VI_KEY_UP] : -1;
    if (c == 26 || c == 10) /* IBM CP/M-86 console End and PgDn */
        return c == 26 ? '$' : 06;
    *navigation = 0;
#ifdef __CPM86__
    if (prefix) { /* CP/M Ctrl-Q prefix */
        if (c == 'E')
            return '0';
        if (c == 'X')
            return '$';
        return -1;
    }
    if (c == 0x11) {
        cpm_prefix = 1;
        return -1;
    }
    switch (c) {
    case 0x13:
        return 'h';
    case 0x05:
        return 'k';
    case 0x18:
        return 'j';
    case 0x03:
        return 06;
    case 0x12:
        return 02;
    }
#endif
    return c;
}
