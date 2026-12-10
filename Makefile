# --------------------------------------------------------------------
# Toolchain & Configuration
# --------------------------------------------------------------------
CC            = aztec43_acc
LD            = aztec43_acc
CMDMOD        = pcdev_cmdmod
RM            = rm -f

CFLAGS        = -I. -squeeze
CPM86_LDFLAGS = -target=cpm86
DOS11_LDFLAGS = -target=dos1
DOS20_LDFLAGS = -target=dos2

GIT_VERSION  := $(shell git describe --tags --always --dirty 2>/dev/null || echo unknown)

# --------------------------------------------------------------------
# Object Lists
# --------------------------------------------------------------------
SHARED_OBJS = \
	help.o     \
	hexchars.o \
	linefunc.o \
	main.o     \
	misccmds.o \
	normal.o   \
	yankmem.o  \
	yankcopy.o

TINY_OBJS = \
	helpd1.o   \
	hexd1.o    \
	lined1.o   \
	maind1.o   \
	miscd1.o   \
	normd1.o   \
	yankmd1.o  \
	cmdd1.o    \
	saved1.o   \
	edttiny.o  \
	wintiny.o  \
	keytiny.o

# --------------------------------------------------------------------
# Top-level Targets
# --------------------------------------------------------------------
.PHONY: all dist clean test dos11test cpm86test ccpm86test cdos41test dosplustest FORCE

all: vicp52.cmd vicp100.cmd vicpbios.cmd \
     vid1bios.com vid1bios.exe vid2bios.exe \
     cpmtest.img

# --------------------------------------------------------------------
# Binary Link Targets
# --------------------------------------------------------------------
vicp52.cmd: $(SHARED_OBJS) yankcpm.o cmdline.o savecp.o edit.o wincp52.o keycp52.o keycpm.o keywait.o vidcpm.o oscpm.o
	$(LD) $(CPM86_LDFLAGS) -o $@ $(filter %.o,$^)
	$(CMDMOD) -t DATA -n f000 -m 10000 $@ 1
	$(CMDMOD) -t EXTRA -n 10000 -m 10000 $@ 2

vicp100.cmd: $(SHARED_OBJS) yankcpm.o cmdline.o savecp.o edit.o wincp100.o keycp100.o keycpm.o keywait.o vidcpm.o oscpm.o
	$(LD) $(CPM86_LDFLAGS) -o $@ $(filter %.o,$^)
	$(CMDMOD) -t DATA -n f000 -m 10000 $@ 1
	$(CMDMOD) -t EXTRA -n 10000 -m 10000 $@ 2

# CP/M-86 binary using the PC BIOS window/keyboard implementation
vicpbios.cmd: $(SHARED_OBJS) yankcpm.o cmdline.o savecp.o edit.o wincpbio.o keycpbio.o keybios.o vidbios.o keycpm.o keywait.o vidcpm.o oscpm.o
	$(LD) $(CPM86_LDFLAGS) -o $@ $(filter %.o,$^)
	$(CMDMOD) -t DATA -n f000 -m 10000 $@ 1
	$(CMDMOD) -t EXTRA -n 10000 -m 10000 $@ 2

vicp52.cmd vicp100.cmd vicpbios.cmd: Makefile

vid1bios.com: $(TINY_OBJS) keybios.o vidbios.o yankcopy.o yankd1c.o
	$(LD) $(DOS11_LDFLAGS) -o $@ $^

vid1bios.exe: $(SHARED_OBJS) yankd11.o cmddos.o savedos.o edit.o wind1bio.o keydos.o keybios.o vidbios.o
	$(LD) $(DOS11_LDFLAGS) -o $@ $^

vid2bios.exe: $(SHARED_OBJS) yankd20.o cmddos.o savedos.o edit.o wind2bio.o keydos.o keybios.o vidbios.o
	$(LD) $(DOS20_LDFLAGS) -o $@ $^

# Scratch diagnostics for BIOS cursor positioning
curstest.cmd: curstest.o wincpbio.o keycpbio.o keybios.o vidbios.o keycpm.o keywait.o vidcpm.o oscpm.o
	$(LD) $(CPM86_LDFLAGS) -o $@ $(filter %.o,$^)

curstest.com: curstestdos.o wind1bio.o keydos.o keybios.o vidbios.o
	$(LD) $(DOS11_LDFLAGS) -o $@ $^

# --------------------------------------------------------------------
# Disk Images & Distribution
# --------------------------------------------------------------------
CPM_DISK_FILES = vicp52.cmd vicp100.cmd vicpbios.cmd vid1bios.com vid2bios.exe test.txt
cpmtest.img: $(CPM_DISK_FILES) diskdefs tools/pack_floppy_320.py tools/pack_floppy_order.py ref/bootsect.bin ref/loader.bin
	@set -e; work=$$(mktemp -d ./.media.XXXXXXXX); trap 'rm -rf "$$work"' EXIT; \
	python3 tools/pack_floppy_320.py "$$work/logical.img" --format cpm86-320 --boot ref/bootsect.bin --loader ref/loader.bin; \
	cpmcp -f cpm86-320 "$$work/logical.img" $(CPM_DISK_FILES) 0:; \
	python3 tools/pack_floppy_order.py twist "$$work/logical.img" "$$work/physical.img"; \
	mv "$$work/physical.img" $@

dostest.img: vid1bios.com vid1bios.exe vid2bios.exe ref/pcdos-1.1.img test.txt
	cp ref/pcdos-1.1.img dostest.img
	mcopy -i dostest.img vid1bios.com  ::VID1BIOS.COM
	mcopy -i dostest.img vid1bios.com  ::VI.COM
	mcopy -i dostest.img vid1bios.exe  ::VID1BIOS.EXE
	mcopy -i dostest.img vid1bios.exe  ::VI.EXE
	mcopy -i dostest.img vid2bios.exe  ::VID2BIOS.EXE
	mcopy -i dostest.img test.txt  ::TEST.TXT
	mdir -i dostest.img ::

dist: vi.zip disks.zip

disks.zip: dostest.img cpmtest.img
	@set -e; stage=$$(mktemp -d); \
	trap 'rm -rf "$$stage"' EXIT HUP INT TERM; \
	cp dostest.img "$$stage/dos.img"; \
	cp cpmtest.img "$$stage/cpm86.img"; \
	zip -j "$$stage/disks.zip" "$$stage/dos.img" "$$stage/cpm86.img"; \
	mv "$$stage/disks.zip" $@

vi.zip: vicp52.cmd vicp100.cmd vicpbios.cmd vid1bios.com vid1bios.exe vid2bios.exe
	rm -f vi.zip
	zip vi.zip vicp52.cmd vicp100.cmd vicpbios.cmd vid1bios.com vid1bios.exe vid2bios.exe

cpmtest.img dostest.img vi.zip disks.zip: Makefile

# --------------------------------------------------------------------
# Git Version Header
# --------------------------------------------------------------------
gitver.h: FORCE
	@echo '#define GIT_VERSION "$(GIT_VERSION)"' > gitver.h.$$$$.tmp && \
	(cmp -s gitver.h.$$$$.tmp gitver.h 2>/dev/null && $(RM) gitver.h.$$$$.tmp || mv gitver.h.$$$$.tmp gitver.h)

FORCE:

# --------------------------------------------------------------------
# Compilation Rules: Shared C Objects
# --------------------------------------------------------------------
help.o: help.c
	$(CC) $(CFLAGS) -c -o $@ help.c

hexchars.o: hexchars.c
	$(CC) $(CFLAGS) -c -o $@ hexchars.c

linefunc.o: linefunc.c
	$(CC) $(CFLAGS) -c -o $@ linefunc.c

main.o: main.c
	$(CC) $(CFLAGS) -c -o $@ main.c

misccmds.o: misccmds.c
	$(CC) $(CFLAGS) -c -o $@ misccmds.c

normal.o: normal.c
	$(CC) $(CFLAGS) -c -o $@ normal.c

# --------------------------------------------------------------------
# Compilation Rules: Generic Editor and Display Variants
# --------------------------------------------------------------------
edit.o: edit.c keyboard.h stevie.h
	$(CC) $(CFLAGS) -c -o $@ $<

wincp52.o: window.c gitver.h
	$(CC) $(CFLAGS) -target=cpm86 -D__VTCMD__ -D__VT52__ -c -o $@ $<

wincp100.o: window.c gitver.h
	$(CC) $(CFLAGS) -target=cpm86 -D__VTCMD__ -D__VT100__ -c -o $@ $<

wincpbio.o: window.c gitver.h
	$(CC) $(CFLAGS) -target=cpm86 -D__PCBIOS__ -c -o $@ $<

wind1bio.o: window.c gitver.h
	$(CC) $(CFLAGS) -target=dos1 -c -o $@ $<

wind2bio.o: window.c gitver.h
	$(CC) $(CFLAGS) -target=dos2 -c -o $@ $<

# --------------------------------------------------------------------
# Compilation Rules: Keyboard, OS & I/O Adapters
# --------------------------------------------------------------------
keycp52.o: keyboard.c keyboard.h keycpm.h
	$(CC) $(CFLAGS) -target=cpm86 -D__VTCMD__ -D__VT52__ -c -o $@ keyboard.c

keycp100.o: keyboard.c keyboard.h keycpm.h
	$(CC) $(CFLAGS) -target=cpm86 -D__VTCMD__ -D__VT100__ -c -o $@ keyboard.c

keycpbio.o: keyboard.c keyboard.h keycpm.h keybios.h
	$(CC) $(CFLAGS) -target=cpm86 -D__PCBIOS__ -c -o $@ keyboard.c

keydos.o: keyboard.c keyboard.h keybios.h
	$(CC) $(CFLAGS) -target=dos2 -c -o $@ keyboard.c

keywait.o: keywait.asm
	$(CC) -c -o $@ $<

keycpm.o: keycpm.c keycpm.h oscpm.h
	$(CC) $(CFLAGS) -target=cpm86 -c -o $@ keycpm.c

keybios.o: keybios.asm
	$(CC) $(CFLAGS) -c -o $@ $<

vidbios.o: vidbios.asm
	$(CC) $(CFLAGS) -c -o $@ $<

oscpm.o: oscpm.asm
	$(CC) $(CFLAGS) -c -o $@ $<

vidcpm.o: vidcpm.asm
	$(CC) $(CFLAGS) -c -o $@ $<

# Save policy must match the linked runtime; never share the CP/M command object.
cmdline.o: cmdline.c save.h
	$(CC) $(CFLAGS) -target=cpm86 -c -o $@ cmdline.c

cmddos.o: cmdline.c save.h
	$(CC) $(CFLAGS) -c -o $@ cmdline.c

savecp.o: save.c save.h oscpm.h
	$(CC) $(CFLAGS) -target=cpm86 -c -o $@ save.c

savedos.o: save.c save.h
	$(CC) $(CFLAGS) -c -o $@ save.c

# --------------------------------------------------------------------
# Compilation Rules: Yank Memory & Buffer Routines
# --------------------------------------------------------------------
yankmem.o: yankmem.c yankmem.h
	$(CC) $(CFLAGS) -c -o $@ yankmem.c

yankcopy.o yankcpm.o yankd11.o yankd20.o: %.o: %.asm
	$(CC) $(CFLAGS) -c -o $@ $<

yankd1c.o: yankd1c.asm yankd11.asm
	$(CC) $(CFLAGS) -c -o $@ yankd1c.asm

# --------------------------------------------------------------------
# Compilation Rules: Diagnostic Objects
# --------------------------------------------------------------------
curstest.o: curstest.c
	$(CC) $(CFLAGS) -c -o $@ curstest.c

curstestdos.o: curstest.c
	$(CC) $(CFLAGS) -target=dos1 -c -o $@ $^

# --------------------------------------------------------------------
# Compilation Rules: Tiny DOS 1 COM Objects
# --------------------------------------------------------------------
helpd1.o: help.c
hexd1.o: hexchars.c
lined1.o: linefunc.c
maind1.o: main.c
miscd1.o: misccmds.c
normd1.o: normal.c
yankmd1.o: yankmem.c
cmdd1.o: cmdline.c
saved1.o: save.c
edttiny.o: edit.c
wintiny.o: window.c
keytiny.o: keyboard.c keybios.h

# Tiny C objects never share compilation with the full-featured formats.
$(TINY_OBJS): stevie.h keyboard.h yankmem.h save.h Makefile
	$(CC) $(CFLAGS) -DVI_TINY -target=dos1 -c -o $@ $(filter %.c,$^)

wintiny.o: gitver.h vidbios.h

# --------------------------------------------------------------------
# Header Dependencies
# --------------------------------------------------------------------
main.o edit.o: keyboard.h

main.o: save.h

$(SHARED_OBJS) cmdline.o cmddos.o edit.o \
wincp52.o wincp100.o wincpbio.o wind1bio.o wind2bio.o: stevie.h

wincp52.o wincp100.o wincpbio.o: vidcpm.h oscpm.h
wincpbio.o wind1bio.o wind2bio.o: vidbios.h
main.o misccmds.o: yankmem.h

# --------------------------------------------------------------------
# Utility & Cleaning
# --------------------------------------------------------------------
clean:
	$(RM) cpmtest.img dostest.img *.o gitver.h \
	vicp52.cmd vicp100.cmd vicpbios.cmd \
	vid1bios.com vid1bios.exe vid2bios.exe \
	curstest.cmd curstest.com \
	vi.zip disks.zip

# --------------------------------------------------------------------
# Emulator Execution Targets
# --------------------------------------------------------------------
.PHONY: test
test:
	VI_CPM86_ONLY=1 $(MAKE) test-save-runtime test-yank-runtime test-characters test-capacity-runtime test-io-runtime test-yank-lengths test-navigation-runtime
	python3 -B test/test_buffer_runtime.py vicp52.cmd vicp100.cmd vicpbios.cmd

dos11test: dostest.img
	./dos11

cpm86test: cpmtest.img
	./cpm86

ccpm86test: cpmtest.img
	./ccpm86

cdos41test: cpmtest.img
	./cdos41

dosplustest: cpmtest.img
	./dosplus

# --------------------------------------------------------------------
# Test Suite Targets
# --------------------------------------------------------------------
.PHONY: test-keys test-regression test-scroll test-save test-save-runtime \
        test-save-pce test-editor-state test-buffer-runtime test-dos1-pce \
        test-display-pce test-display-compat test-vt-output test-vt-pce \
        test-perf-pce test-characters test-capacity-runtime test-io-runtime \
        test-yank-lengths test-navigation-runtime test-navigation-perf-pce \
        test-yank-runtime test-yank-pce

test-keys:
	python3 -B test/test_keys.py

test-regression:
	python3 -B test/regression.py

test-scroll:
	python3 test/test_scroll.py

test-save:
	python3 test/test_save.py

test-save-runtime:
	sh test/saveruntime

test-save-pce:
	python3 test/test_save_pce.py

test-editor-state:
	python3 test/test_editor_state.py

test-buffer-runtime:
	python3 test/test_buffer_runtime.py

test-dos1-pce:
	python3 -B test/test_dos1_pce.py

test-display-pce:
	python3 -B test/test_display_pce.py

test-display-compat:
	python3 -B test/test_display_pce.py --compat-only

test-vt-output:
	python3 -B test/test_vt_output.py

test-vt-pce:
	python3 -B test/test_vt_pce.py

test-perf-pce:
	python3 -B test/test_perf_pce.py

test-characters:
	python3 -B test/test_characters.py

test-capacity-runtime:
	python3 -B test/test_capacity_runtime.py

test-io-runtime:
	python3 -B test/test_io_runtime.py

test-yank-lengths:
	python3 -B test/test_yank_lengths.py

test-navigation-runtime:
	python3 -B test/test_navigation_runtime.py

test-navigation-perf-pce:
	python3 -B test/test_navigation_perf.py

test-yank-runtime:
	python3 test/test_yank_runtime.py

test-yank-pce:
	python3 test/test_yank_pce.py
