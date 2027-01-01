#ifndef VI_KEYCPM_H
#define VI_KEYCPM_H
/* Private console backend. Init returns nonzero for Concurrent BDOS input,
 * which takes precedence over BIOS input and returns VI_KEY_* codes. */
int vi_cpm_key_init(void);
void vi_cpm_key_close(void);
/* wait=0 polls and returns -1 when empty; wait=1 blocks. Consumes a key. */
int vi_cpm_key_read(int wait);
/* Idle after an empty blocking poll; a no-op outside classic CP/M-86. */
void vi_cpm_key_idle(void);
#endif
