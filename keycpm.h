#ifndef VI_KEYCPM_H
#define VI_KEYCPM_H
/* Private console backend. Init returns nonzero for BDOS key input, used on
 * Concurrent systems and on BDOS 4.1 or later (DOS Plus): it takes precedence
 * over BIOS input and returns VI_KEY_* codes. */
int vi_cpm_key_init(void);
void vi_cpm_key_close(void);
/* wait=0 polls and returns -1 when empty; wait=1 blocks. Consumes a key. */
int vi_cpm_key_read(int wait);
#endif
