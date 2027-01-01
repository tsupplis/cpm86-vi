#ifndef VI_YANKMEM_H
#define VI_YANKMEM_H

#if defined(VI_TINY) && defined(__MSDOS__) && __MSDOS__==1
#define VI_YANK_CAPACITY 18432U
#else
#define VI_YANK_CAPACITY 42112U
#endif
#define VI_SCREEN_MAX_ROWS 25
#define VI_SCREEN_MAX_COLUMNS 80
#define VI_SCREEN_IMAGE_SIZE (VI_SCREEN_MAX_ROWS * VI_SCREEN_MAX_COLUMNS)
#define VI_SCREEN_REAL 0
#define VI_SCREEN_NEXT 1

int vi_yank_init(void);
void vi_yank_close(void);
/* TEST-ONLY: capacity reported by the adapter. No production caller; see
 * yankmem.c. */
unsigned vi_yank_capacity(void);
int vi_yank_store(const char *source, unsigned length);
int vi_yank_load(unsigned offset, char *destination, unsigned length);
int vi_screen_configure(unsigned rows, unsigned columns);
int vi_screen_store(unsigned image, unsigned row, const char *source);
int vi_screen_load(unsigned image, unsigned row, char *destination);

#endif
