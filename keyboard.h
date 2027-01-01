#ifndef VI_KEYBOARD_H
#define VI_KEYBOARD_H
/* Navigation keys are decoded once, here, into codes above the byte range.
 * A lone ESC stays byte 27 in every mode. */
#define VI_KEY_UP 0x100
#define VI_KEY_DOWN 0x101
#define VI_KEY_LEFT 0x102
#define VI_KEY_RIGHT 0x103
#define VI_KEY_HOME 0x104
#define VI_KEY_END 0x105
#define VI_KEY_PGUP 0x106
#define VI_KEY_PGDN 0x107
#define VI_KEY_INS 0x108
/* Application owns init/close. on_wait is an optional display-maintenance
 * callback used only while BIOS input waits; it must not consume input. */
void vi_key_init(void (*on_wait)(void));
void vi_key_close(void);
int vi_key_read(void); /* Blocking: a byte (0-255) or a VI_KEY_* code. */
int vi_key_peek(void); /* Nonblocking, non-consuming; -1 when empty. */
/* Map a key to its normal-mode command; -1 means an incomplete/ignored key.
 * navigation is set when the result must not be read as a count digit. */
int vi_key_decode_command(int c, int *navigation);
#endif
