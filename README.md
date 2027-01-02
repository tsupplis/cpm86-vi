# Vi Editor for CP/M-86 and PC-DOS 1.1/MS-DOS 1.25

A port of **STevie** (ST Editor for VI Enthusiasts, by Tim Thompson) to
**CP/M-86** and **MS-DOS 1.1** on IBM-PC compatible hardware, compiled with
**Aztec C v4.3**.

![vi running under CP/M-86](images/vi.png)

---

## Why vi on CP/M-86 (and PC-DOS 1.1/MS-DOS 1.25)?

CP/M-86 ships with `ed` — a line-oriented editor inherited from DEC OSes.
While powerful for scripting, `ed` is notoriously difficult to use
interactively: you work blind, with no visible context of the file, no
cursor, and a command syntax that takes time to learn. DOS 1.1 doesn't even
have `ed` and predates ANSI.SYS, so it has essentially no interactive
screen editor at all.

There is no lightweight **screen-mode** editor for CP/M-86, and DOS 1.1's
bare BIOS environment makes porting one there even less common.
Most available options are either proprietary, CP/M-80 only, or require
a specific hardware terminal or heavier. This port of STevie fills that gap:
a familiar, full-screen vi experience that runs on standard IBM-PC
hardware, either through a VT-52/VT-100 terminal emulator on CP/M-86, or
directly against the PC BIOS on CP/M-86 or bare PC-DOS 1.1 — no terminal
emulator, no ANSI.SYS required.

---

## Features

- Full vi normal-mode command set (movement, insert, append, delete, yank,
  put, undo, search, `:` command line)
- Two keyboard input paths, selected at compile time:
  - **BDOS function 6** (`__CPM86__` + `__VTCMD__` builds) — a 64-byte ring
    buffer so fast typists don't lose keystrokes
  - **Direct PC BIOS** `INT 16h` (`__PCBIOS__` builds)
  - How each waits: [Keyboard waiting](#keyboard-waiting)
- Composite / extended key support: arrow keys, Home, End, PgUp, PgDn, in
  normal and insert mode
- Console scrolling (BIOS window scroll, VT100 scrolling region, VT52 line
  insert/delete) instead of repainting when the text moves on screen
- Tabs shown at 8-column tab stops
- Six build variants:

| Binary | Screen/keyboard | Build flags |
|--------|-----------------|-------------|
| `vicp52.cmd`    | VT-52 escape sequences (CP/M-86)         | `-target=cpm86 -D__VTCMD__ -D__VT52__` |
| `vicp100.cmd`   | ANSI / VT-100 escape sequences (CP/M-86) | `-target=cpm86 -D__VTCMD__ -D__VT100__` |
| `vicpbios.cmd`  | Direct PC BIOS, CP/M-86 `.cmd` binary    | `-target=cpm86 -D__PCBIOS__` |
| `vid1tiny.com`  | Direct PC BIOS, PC-DOS 1.1 compact `.com` | `-target=dos1 -DVI_TINY` for every C object |
| `vid1full.exe`  | Direct PC BIOS, PC-DOS 1.1 small-model `.exe` | `-target=dos1` |
| `vid2full.exe`  | Direct PC BIOS, PC-DOS 2.0 `.exe` binary | `-target=dos2` |

`-target` defines `__CPM86__`, or `__MSDOS__` as 1 or 2; objects built without
it are shared by all formats.

### Choosing a DOS program

On DOS 2.0 or later, use `vid2full.exe`. On DOS 1.x there are two programs:
`vid1tiny.com` needs less memory, `vid1full.exe` has every command and edits
larger files. They share the same typing, movement, search, undo, yank, save
and display code.

| | `vid1tiny.com` | `vid1full.exe` |
|---|---|---|
| Largest file | 18,432 bytes | 42,112 bytes |
| Help screen: `H`, `:h`, `:help` | no | yes |
| Open or reload a file: `:e <file>`, `:e!` | no | yes |
| Insert a file: `:r <file>` | no | yes |
| Show or change the file name: `:f`, `:f <name>` | no | yes |
| Save under another name: `:w <file>` | no | yes |
| RAM of the PC-DOS 1.1 test machine | 128 KiB | 256 KiB |
| Code and data | one shared 64 KiB segment | separate segments |

In `vid1tiny.com` the help commands answer `Help omitted in tiny build; see
README.` and the other missing commands `Unrecognized command`. It edits and
saves only the file it was started with.

Keep the two names different: PC-DOS 1.1 ignores a typed extension and starts
the `.COM` when both names match.

### Memory for the `.exe` programs on Concurrent systems

Concurrent CP/M-86 and Concurrent DOS give an `.exe` only the memory its file
header asks for. vi also needs a separate 64 KiB segment and otherwise stops
with `Unable to reserve external yank/screen memory!`. Raise the allowance at
the prompt before starting vi:

| System | Command | Applies to | Meaning |
|---|---|---|---|
| Concurrent CP/M-86 3.1 | `DOSMEM=160` | `vid1full.exe` | total memory of the program, in KiB (152 is too small) |
| Concurrent DOS 3.2 | `ADDMEM=128` | `vid1full.exe` | as on 4.1 |
| Concurrent DOS 4.1 | `ADDMEM=128` | `vid1full.exe`, `vid2full.exe` | memory added to what the header asks for, in KiB (64 is too small for `vid1full.exe`) |

DOS Plus 1.2 and PC-DOS need no command, nor does `vid1tiny.com` on any system
it was tested on.

---

## Building

Requires the Aztec C 86 cross-development toolchain
(`aztec43_acc`) on the PATH, available from
[tsupplis/cpm86-crossdev](https://github.com/tsupplis/cpm86-crossdev),
plus `pcdev_cmdmod` for the CP/M EXTRA-group reservation,
and **cpmtools** (`cpmcp`, `cpmrm`, `cpmls`) for CP/M-86 disk image
management (DOS 1.1 images use `mtools`' `mcopy`/`mdir` instead).

```sh
# Build all six variants
make

# Build and package for distribution
make dist          # produces vi.zip and disks.zip

# Copy CP/M-86 binaries to a CP/M-86 test disk image
make cpmtest.img

# Copy the DOS binaries to a PC-DOS 1.1 test disk image
make dostest.img

# Run under the PCE CP/M-86 emulator (or emu2 from cpm86-crossdev)
make cpm86test
```

| Package | Programs |
| ------- | -------- |
| `vi.zip`, `cpmtest.img` | all six |
| `dostest.img` | `vid1tiny.com`, `vid1full.exe`, `vid2full.exe` |

Both disks also hold `test.txt`. Each disk rule prints the directory of the
image it wrote. `cpmtest.img` is stored in physical track order: convert it
with `tools/pack_floppy_order.py untwist` before reading it with cpmtools.

`disks.zip` contains `dos.img` and `cpm86.img`, byte-for-byte copies of
`dostest.img` and `cpmtest.img`.

Each build embeds the current `git describe` output (or `unknown` outside a
git checkout) as the version shown by the `:v` command; see `gitver.h`
(generated, not checked in) and `viversion()` in `window.c`.

## Limits

| | Full builds | DOS 1 `.COM` |
|---|---|---|
| Editing and yank buffer | 42,112 bytes | 18,432 bytes |
| Undo / insert session / replay | 1,024 bytes | same |
| Command line | 99 bytes after `:`, 98 after `/` or `?` | same |
| Counts and `:N` addresses | up to 65,535 | same |
| Screen | up to 80 columns by 25 rows | same |

- A file that does not fit, or cannot be read, is not loaded at startup: vi
  reports it and exits, so a later `:w` cannot replace it with an empty file.
- Commands that would exceed a limit are rejected before they change the
  text or the undo state; they are never applied in part.
- The DOS 1 `.COM` (`VI_TINY`) also omits some commands: see
  [Choosing a DOS program](#choosing-a-dos-program).
- Searches wrap within the file and find overlapping matches.

Memory layout, ownership rules and module boundaries are in
[docs/design.md](docs/design.md).

## Testing

`make test-regression` force-rebuilds the six formats in a private directory
and runs 27 steps in sequence: 21 build/host/native checks and one interactive
PCE session per binary. It needs a host C compiler with sanitizers, the Aztec
toolchain, `emu2`, PCE and the kernel images in `ref/`. It prints a log
directory holding `summary.json`, per-step logs and the rebuilt binaries;
failures do not stop later steps and nothing is retried.

The Aztec tools under `emu2` open the controlling terminal. Without one (CI,
a detached job) the runner stops with a message; wrap it in
`script -q /dev/null ...`. Run Aztec builds serially with a private `TMPDIR`:
compiler intermediates share `TMPDIR/AZTEC/TEMP`.

| Target | Checks |
|---|---|
| `test-host-editor` | Unmodified editor sources with a fake console and keyboard, against an independent display model: command semantics, tabs, viewport, console scrolling, repaint cost, random sessions |
| `test-editor-state` | Buffer limits, rollback of failed reads/imports, undo/repeat, allocation failures, command parser corpus |
| `test-keys` | Key decoding per backend, lone ESC, OS gating |
| `test-save`, `test-save-runtime`, `test-save-pce` | Save/replace/backup with injected failures; under `emu2`; on DOS 1.1, DOS Plus, CCP/M 3.1 and CDOS 4.1 |
| `test-buffer-runtime`, `test-dos1-pce` | Full-buffer load/yank/delete/undo/save in all six formats with 4 KiB of heap held (2 KiB at the CP/M minimum DATA size); DOS 1 on real 128/256 KiB boots |
| `test-capacity-runtime`, `test-io-runtime`, `test-yank-lengths` | Byte counts and copies across the 32 KiB signed boundary |
| `test-navigation-runtime` | Search, line and column arithmetic against frozen references |
| `test-yank-runtime`, `test-yank-pce` | External segment adapters under `emu2` and on each kernel |
| `test-characters` | Display text of all 256 bytes in octal/hex/decimal |
| `test-vt-output`, `test-vt-pce` | VT52/VT100 byte streams and error paths; VT52 cells and cursor on DOS Plus and CDOS 4.1 |
| `test-display-compat`, `test-display-pce` | BIOS output cells, attributes and cursor on each kernel; the second adds standard-speed timing |
| `test-perf-pce`, `test-navigation-perf-pce` | Short 8088 timing samples; see [docs/performance.md](docs/performance.md) |

`make test` runs the CP/M-86 probes under `emu2` only. The interactive sessions
check startup, typing, navigation, editing, save, reopen, console scrolling and
exit; they are bounded acceptance scenarios, not exhaustive UI coverage.

### Display output

Changed cells are written as row-bounded runs: INT 10h/AH=0Ah on BIOS builds
(attributes preserved, no direct video-memory writes), one `write()` per run on
VT builds. Rows that only move are scrolled by the console, see
[Viewport scrolling](#viewport-scrolling).

Bulk output on a standard-speed 8088 (four full repaints, four row-shifted
repaints, sixteen long-row updates; BIOS ticks, measured before console
scrolling was added):

| Kernel/build | Video | Old ticks | New ticks | Speedup |
|---|---|---:|---:|---:|
| DOS 1.1 `.COM` | CGA | 435 | 128 | 3.40x |
| DOS 1.1 `.COM` | MDA | 359 | 111 | 3.23x |
| DOS 1.1 `.EXE` | CGA | 437 | 127 | 3.44x |
| DOS 1.1 `.EXE` | MDA | 359 | 111 | 3.23x |
| DOS Plus CP/M BIOS `.CMD` | CGA | 528 | 138 | 3.83x |
| DOS Plus DOS 2 `.EXE` | CGA | 539 | 141 | 3.82x |

These time the diff/output path only, not the whole editor. VT52 on DOS
Plus/CGA: 253 -> 174 ticks (1.45x) for half that workload; VT100 is unmeasured.

## Command Reference

`vid1tiny.com` omits [some commands](#choosing-a-dos-program).

![vi help running under CP/M-86](images/help.png)

### Movement

| Command | Action |
|---------|--------|
| `h` `j` `k` `l` | Left / down / up / right |
| `b` | Back one word |
| `w` | Forward one word |
| `^` or `0` | Beginning of line |
| `$` | End of line |
| `[#]G` | Go to line `#` (no count = last line) |
| `^F` | Forward one screen |
| `^B` | Back one screen |
| `^D` | Down half a screen |
| `^U` | Up half a screen |
| `^G` | Show file info |
| `^L` | Redraw screen |
| `m` | Set the single buffer-local mark at the cursor |
| `'` | Return to the exact marked character, if defined |

`h` `j` `k` `l` `w` `b` accept a count (`5j`, `3w`). The arrow keys, Home,
End, PgUp and PgDn do the same moves and, in insert mode, move without
leaving it; text typed afterwards is a new insertion for undo and repeat.
A tab advances to the next multiple of 8 columns.

Neither mark command reads a name or changes undo/repeat. The mark follows its
original character through insertions and deletions before it. Deleting that
character invalidates the mark, and undo does not restore an invalidated mark.
Replacing a character in place retains it. Opening another file clears it,
including a failed read after `:e!`; changing only the filename retains it.
Failed imports and pastes leave it unchanged. An undefined mark reports an
error without moving the cursor. There is no jump toggle or mark operator motion.
An off-screen mark is revealed at the top of the viewport rather than scrolling
through every intervening row.

### Insert / Replace

| Command | Action |
|---------|--------|
| `i` | Insert before cursor |
| `a` | Append after cursor |
| `o` | Open new line below, enter insert mode |
| `O` | Open new line above, enter insert mode |
| `r <c>` | Replace single character under cursor with `<c>`; `ESC` cancels |
| `R` | Enter replace mode (overwrite, appending at the end of a line); Backspace restores; `ESC` to exit |
| `^V <c>` | Insert next character literally (e.g. `^V Tab` inserts a real tab) |
| `ESC` | Exit insert or replace mode, return to normal |

### Delete

| Command | Action |
|---------|--------|
| `x` | Delete character under cursor |
| `[#]dd` | Delete `#` lines (default 1) |
| `dw` | Delete word |
| `D` or `d$` | Delete to end of line |

### Change

| Command | Action |
|---------|--------|
| `cc` | Change entire line (delete line, enter insert) |
| `cw` | Change word |
| `C` or `c$` | Change to end of line |

### Yank & Put

| Command | Action |
|---------|--------|
| `[#]yy` | Yank `#` lines into buffer (default 1) |
| `p` | Put yanked/deleted lines after current line |
| `P` | Put yanked/deleted lines before current line |

### Miscellaneous

| Command | Action |
|---------|--------|
| `u` | Undo last change |
| `.` | Redo last insert or delete |
| `J` | Join current line with next |
| `[#]~` | Toggle case of `#` characters from cursor (default 1) |
| `[#]>>` | Indent `#` lines right by one tab (default 1) |
| `[#]<<` | Indent `#` lines left by one tab (default 1) |
| `H` | Show built-in help screen |

### Search

| Command | Action |
|---------|--------|
| `/str` | Search forward for `str` |
| `?str` | Search backward for `str` |
| `n` | Repeat last search |
| `//` or `??` | Repeat last search (command-line form) |

### `:` Command line

| Command | Action |
|---------|--------|
| `:w` | Write file |
| `:w <file>` | Write to `<file>` |
| `:wq` or `:x` | Write and quit |
| `:q` | Quit (refuses if unsaved changes) |
| `:q!` | Quit unconditionally |
| `:e <file>` | Edit `<file>` |
| `:e!` | Re-read current file, discarding changes |
| `:r <file>` | Read `<file>` and insert after current line |
| `:f` | Show current filename and size |
| `:f <name>` | Rename current file (in-editor) |
| `:.=` | Show current line number and character offset |
| `:$=` | Show total number of lines |
| `:set oct` | Display non-printable characters in octal |
| `:set hex` | Display non-printable characters in hex |
| `:set dec` | Display non-printable characters in decimal |
| `:v` | Show the build variant and version (git describe) |
| `:h` or `:help` | Show built-in help screen |
| `:<N>` | Go to line `N` (clamps to last line if `N` exceeds the file) |

---

## Terminal key sequences

The arrow keys, Home, PgUp, PgDn and End send different byte sequences
depending on the terminal type. `keyboard.c` turns each into one key code
(`VI_KEY_UP` ... `VI_KEY_INS`, above 255), so no mode ever sees the bytes of a
sequence as text. On VT consoles a sequence is recognised only when its bytes
are already waiting; an `ESC` typed alone is always Escape.

The sequences and scan codes below apply on CP/M-86 1.x and to the DOS
binaries. On Concurrent systems and on BDOS 4.1 or later (DOS Plus) every
`.cmd` build reads key codes from the BDOS instead, see
[Keyboard waiting](#keyboard-waiting).

### VT-52 (`vicp52.cmd`)

VT-52 cursor keys send a two-byte sequence: `ESC` followed by a single letter.

| Key | Sequence | vi action |
|-----|----------|-----------|
| ↑ Up    | `ESC A` | `k` — move up one line |
| ↓ Down  | `ESC B` | `j` — move down one line |
| → Right | `ESC C` | `l` — move right one char |
| ← Left  | `ESC D` | `h` — move left one char |
| Home    | `ESC H` | `0` — beginning of line |
| PgUp    | `ESC I` | `^B` — back one screen |
| End     | `^Z` (0x1A) | `$` — end of line |
| PgDn    | `^J` (0x0A) | `^F` — forward one screen |

### VT-100 / ANSI (`vicp100.cmd`)

VT-100 cursor keys send a three-byte sequence: `ESC [` followed by a letter.

| Key | Sequence | vi action |
|-----|----------|-----------|
| ↑ Up    | `ESC [ A` | `k` — move up one line |
| ↓ Down  | `ESC [ B` | `j` — move down one line |
| → Right | `ESC [ C` | `l` — move right one char |
| ← Left  | `ESC [ D` | `h` — move left one char |
| Home    | `ESC [ H` | `0` — beginning of line |
| PgUp    | `ESC [ I` | `^B` — back one screen |
| End     | `^Z` (0x1A) | `$` — end of line |
| PgDn    | `^J` (0x0A) | `^F` — forward one screen |

> End and PgDn arrive as bare control codes with no ESC prefix on both
> terminal types, as sent by the IBM-PC CP/M-86 BDOS keyboard handler.

### PC BIOS (`vicpbios.cmd`, `vid1tiny.com`, `vid1full.exe`, `vid2full.exe`)

On CP/M-86 1.x and DOS, the keyboard module reads `INT 16h` scan codes
directly and maps them to key codes.

| Key | BIOS scan code | Key code | vi action |
|-----|-----------------|----------|-----------|
| ↑ Up    | `0x48` | `VI_KEY_UP`    | `k` — move up one line |
| ↓ Down  | `0x50` | `VI_KEY_DOWN`  | `j` — move down one line |
| → Right | `0x4D` | `VI_KEY_RIGHT` | `l` — move right one char |
| ← Left  | `0x4B` | `VI_KEY_LEFT`  | `h` — move left one char |
| Home    | `0x47` | `VI_KEY_HOME`  | `0` — beginning of line |
| PgUp    | `0x49` | `VI_KEY_PGUP`  | `^B` — back one screen |
| PgDn    | `0x51` | `VI_KEY_PGDN`  | `^F` — forward one screen |
| End     | `0x4F` | `VI_KEY_END`   | `$` — end of line |
| Insert  | `0x52` | `VI_KEY_INS`   | (not yet used in vi) |
| Delete  | `0x53` | `\x7F`         | (not yet used in vi) |

---

## Requirements

- **Aztec C 86 v4.3** compiler driver (`aztec43_acc`) —
  from [tsupplis/cpm86-crossdev](https://github.com/tsupplis/cpm86-crossdev)
- **cpmtools** (`cpmcp`, `cpmrm`, `cpmls`) to manage CP/M-86 disk images
- **mtools** (`mformat`, `mcopy`, `mdir`) to manage the DOS 1.1 disk image (`dostest.img`)
- **zip** for `make dist`
- **git** (optional) — used to embed a version string via `:v`; falls back
  to `unknown` if not run from a git checkout
- **CP/M-86 1.1**, from [tsupplis/cpm86-kernel](https://github.com/tsupplis/cpm86-kernel),
  for the `vicp52.cmd`/`vicp100.cmd`/`vicpbios.cmd` binaries
- **PC-DOS 1.1**, from [tsupplis/pcdos11-hacking](https://github.com/tsupplis/pcdos11-hacking),
  for the `vid1tiny.com` and `vid1full.exe` binaries
- An emulator for testing — optional; two suitable options:
  - **PCE** CP/M-86 emulator (`cpm86`), for the CP/M-86 binaries
  - **emu2** — runs both CP/M-86 `.cmd` and DOS `.com` binaries locally,
    bundled with [tsupplis/cpm86-crossdev](https://github.com/tsupplis/cpm86-crossdev)
    (from [johnsonjh/emu2-cpm86](https://github.com/johnsonjh/emu2-cpm86))

---

## OS compatibility matrix

| Binary | CP/M-86 1.1 |  CCP/M-86 3.1 | CDOS 3.2 | CDOS 4.1 | DOS Plus 1.2 | PC-DOS 1.1 | DOS ≥ 2.0 | Emu2 |
|--------|-------------|-----------|-------------|---------------------|--------------|------------|-----------|------|
| `vicpbios.cmd`             | ✅ | ✅ | ✅ | ✅ | ✅ | — | — | ✅ |
| `vicp52.cmd`               | ✅ | ✅ | ✅ | ✅ | ✅ | — | — | ✅(1) |
| `vicp100.cmd`              | ✅ | ✅ | ✅ | ✅ | ✅ | — | — | ✅(1) |
| `vid1tiny.com`             | — | ✅(3) | ✅ | ✅ | ✅ | ✅ | ✅ | ✅(2)|
| `vid1full.exe`             | — | ✅(3)(4) | ✅(4) | ✅(4) | ✅ | ✅ | ✅(5) | ✅(2)|
| `vid2full.exe`             | — | — | — | ✅(4) | ✅ | — | ✅ | ✅(2) |

1. keyboard navigation keys need to be configured
2. 25 lines terminal needed
3. needs [ccpm86-kernel](https://github.com/tsupplis/ccpm86-kernel) `d8c6539` or later:
   earlier kernels lose the navigation keys in INT 16h
4. needs a larger [memory allowance](#memory-for-the-exe-programs-on-concurrent-systems)
5. assumed from the PC-DOS 1.1 result, not run there

The DOS 1 `.COM` is freshly verified on PC-DOS 1.1 with 128 KiB RAM and on
CCP/M-86 3.1; its other kernel entries retain earlier `.COM` compatibility results.
`vid1full.exe` is verified on PC-DOS 1.1 with 256 KiB RAM, CCP/M-86 3.1,
CDOS 3.2, CDOS 4.1, DOS Plus 1.2 and under `emu2`.

## Keyboard waiting

Every build waits for a key in one blocking call. None polls or halts the
processor.

| Build | System | Wait |
|---|---|---|
| DOS `.com`/`.exe` | any | INT 16h AH=00h |
| any `.cmd` | Concurrent CP/M, Concurrent DOS, and BDOS 4.1 or later (DOS Plus) | BDOS 6 with `DL=FDh`, which also delivers the navigation keys as single codes |
| CP/M VT `.cmd` | CP/M-86 1.x | BIOS console input through BDOS 50 (BDOS 2 has no waiting function 6) |
| CP/M BIOS `.cmd` | CP/M-86 1.x | INT 16h AH=00h, after sending the cursor position to the CP/M console (`ESC Y`): CP/M-86 redraws its status line every second and then restores the cursor position its own console last set |

On those systems the CP/M builds switch function-key expansion off while they
run and restore it on exit. Prefer VT52 on native Concurrent CP/M consoles.

`keyboard.c` owns input selection, buffering, key decoding and the CP/M
command-key mappings (`keyboard.h`). Module boundaries are in
[docs/design.md](docs/design.md#modules-and-platform-boundaries).

## Viewport scrolling

Up/Down scroll only as far as needed to keep the cursor visible. Page and
half-page movement use the document area; the last row is for status and
commands.

When the displayed rows only move (viewport scroll, lines inserted or deleted
above them), the console moves them and only the new rows are painted:
INT 10h AH=06h/07h on BIOS builds, a scrolling region on VT100, and
delete-line/insert-line pairs on VT52. On DOS Plus a VT52 line operation costs
as much as about 530 characters, so that console scrolls one line at most and
repaints larger moves. On DOS Plus, CP/M builds reset the text mode on exit to
restore the XIOS scrolling origin and cursor.

## Saving files

An existing file is saved through a temporary file and a backup
(`VI000000.TMP` / `VI000000.BAK` onward, beside the target), on DOS and CP/M.
The original is renamed only after the new file is written, flushed and
closed, so a failure leaves the original intact, removes the partial
temporary file and keeps the buffer marked modified. If restoring the
original name also fails, both recovery files remain and the message names
them. Saving needs free space for the whole new file. Read-only originals are
rejected; CP/M read-only/system/archive attributes are carried over. The
sequence is recoverable but not atomic across a power loss.

DOS text needs no trailing Ctrl-Z, and binary reads preserve embedded 1Ah.
On CP/M the exact length depends on the BDOS identity (function 12, full AX):

| Identity | Length policy |
| --- | --- |
| 8086 Concurrent family 4 or 6, BDOS >= 3.1 | Used-byte LRBC metadata |
| 1041h: DOS Plus | Used-byte LRBC metadata |
| CP/M-86 Plus, classic CP/M-86 and other identities | 128-byte records |

With 128-byte records, text ends with Ctrl-Z and binary padding is zero.
CP/M-86 Plus and network-family selection have mocked coverage only.
Reference: Digital Research's CP/M-86 Plus Programmer's Guide, functions 12,
30 and 99.

---

## Companion projects

| Project | Description |
|---------|-------------|
| [cpm86-kernel](https://github.com/tsupplis/cpm86-kernel)     | CP/M-86 1.1 distribution rebuilt from patched and reconstituted sources |
| [cpm80-kernel](https://github.com/tsupplis/cpm80-kernel)     | CP/M-80 2.2 distribution for v20 rebuilt from patched and reconstituted sources |
| [ccpm86-kernel](https://github.com/tsupplis/ccpm86-kernel)         | CCP/M-86 3.1 distribution rebuilt from patched and reconstituted sources |
| [cdos41-kernel](https://github.com/tsupplis/cdos41-kernel)         | Concurrent DOS 4.1 distribution rebuilt from patched and reconstituted sources |
| [cpm86-speedstart](https://github.com/tsupplis/cpm86-speedstart)     | CP/M-86 speedstart example and reconstituted sources |
| [cpm86-crossdev](https://github.com/tsupplis/cpm86-crossdev) | Unix CP/M-86 cross development project (compilers, emulation and tools) |
| [cpm86-hacking](https://github.com/tsupplis/cpm86-hacking)   | CP/M-86 miscellaneous tools and PCE emulator helpers |
| [cpm86-cmdtools](https://github.com/tsupplis/cpm86-cmdtools) | CP/M-86 `.cmd` file manipulation tools |
| [cpm86-ports](https://github.com/tsupplis/cpm86-ports)       | CP/M-86 application ports in C and assembler |
| [cpm86-vi](https://github.com/tsupplis/cpm86-vi)             | STevie vi port for CP/M-86 and PC-DOS |
| [cpm86-msbasic](https://github.com/tsupplis/cpm86-msbasic)   | A recreaction of msbasic-86 for CP/M-86 and PC-DOS 1.1 from gwbasic sources |
| [cpm86-menu](https://github.com/tsupplis/cpm86-menu)   | A submit replacement and a menu system for submit orchestration for CP/M-86 1.1 |
| [cpm86-make](https://github.com/tsupplis/cpm86-make)   | A simple submit based make tool for CP/M-86 |
| [pcdos11-hacking](https://github.com/tsupplis/pcdos11-hacking) | PC-DOS 1.1 distribution, tools and notes |
| [msdos40-kernel](https://github.com/tsupplis/msdos40-kernel) | MS-DOS 4.0 distribution, tools and notes |

---

## License

The whole repository is as public domain. [License](LICENSE.md) unless specified otherwise in a subdirectory.


