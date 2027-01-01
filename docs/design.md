# STevie/vi for CP/M-86 and PC-DOS - Design Notes

This describes the current implementation, built with Aztec C86 v4.10d.
Open work and acceptance criteria live in [todo.md](../todo.md); supported
kernel combinations and user commands are in [README.md](../README.md).

## Architecture

The editor is single-file and single-buffer. File bytes occupy one contiguous
near-heap block, without a gap buffer or piece table. Navigation operates on
pointers into that block. The renderer builds a desired frame, compares it with
the last displayed frame and emits only changed cells. Yanked bytes and both
screen images occupy a separate segment, accessed through checked copy APIs.

Platform boundaries include console input/output, file saving and exact-length
metadata, OS detection/restoration, and external-memory adapters. Editing,
command parsing, navigation and screen diffing share the same C implementation.

### Component model

Simple component overview; source-file responsibilities are listed below.

```mermaid
graph TD
    Keyboard[Keyboard input] --> Commands[Commands and undo]
    Commands --> Buffer[File buffer]
    Commands --> Files[Read and save]
    Files --> Disk[Disk files]
    Files --> Buffer
    Buffer --> Renderer[Screen renderer]
    Renderer --> Console[BIOS or VT console]
    Commands --> External[External yank and screen storage]
    Renderer --> External
```

## Six build variants

| Binary | Console | Editing/yank capacity | Runtime |
|---|---|---:|---|
| `vicp52.cmd` | CP/M VT52 | 42,112 bytes | `c86` |
| `vicp100.cmd` | CP/M VT100/ANSI | 42,112 bytes | `c86` |
| `vicpbios.cmd` | CP/M PC BIOS | 42,112 bytes | `c86` |
| `vid1bios.com` | DOS 1 PC BIOS | 18,432 bytes | `d11` |
| `vid1bios.exe` | DOS 1 PC BIOS | 42,112 bytes | `d11` |
| `vid2bios.exe` | DOS 2 PC BIOS | 42,112 bytes | `c` |

DOS 1 COM compiles dedicated C objects with `VI_TINY`.
`VI_TINY` guards optional feature sections. Full-screen help, edit/import/rename
commands and save-as are omitted, with diagnostics retained for unavailable
commands. Saving/quitting the startup file remains supported. Other formats do not
define `VI_TINY` and retain their existing feature set.

`edit.c` and `window.c` have terminal/OS-specific objects; the DOS 1 formats
share their BIOS objects. `cmdline.c`, `save.c` and `keyboard.c` have CP/M/DOS
objects. Other C objects are shared. `VI_YANK_CAPACITY` (`yankmem.h`) is the one
definition of the editing and yank limit; `main.c` sizes `FILELENG` from it
and the external adapter reports the same capacity at runtime.

`-target=cpm86` defines `__CPM86__`; `-target=dos1`/`dos2` define `__MSDOS__`
as 1/2.
`__VTCMD__` selects escape-code output with `__VT52__` or `__VT100__`;
`__PCBIOS__` selects BIOS output and legacy BIOS keyboard input.
Concurrent systems, and BDOS 4.1 or later (DOS Plus), override that legacy
input choice with BDOS key input.

Use serial Aztec compilations (`make -j1`): compiler intermediates share
`TMPDIR/AZTEC/TEMP`. Use a private `TMPDIR` when other builds may be active.
Native probes build in private directories; never run two Aztec builds sharing
the same temporary directory concurrently.

## Memory layout

All builds use small code/data compilation. DOS EXEs have separate code/data
segments; DOS 1 COM shares a 64 KiB window for code, data, heap and stack.
The reduced COM capacity (18,432 bytes, a multiple of the 128-byte record)
is what leaves the tested 4 KiB of spare heap beside code, data and stack.

| Platform | External memory | Source/reservation |
|---|---:|---|
| CP/M | 64 KiB | Zero-image EXTRA group; no 64 KiB payload in the CMD |
| DOS 1 COM | 32 KiB | Process-owned memory above the near window |
| DOS 1 EXE | 64 KiB | Process-owned memory above the near-data window |
| DOS 2 EXE | 64 KiB | INT 21h/AH=48h, released with AH=49h |

DOS 1 adapters check the PSP memory ceiling and never use DOS 2 allocation
services. CP/M DATA requests 61,440 bytes minimum, up to 65,536 bytes.
Real DOS 1 tests use 128 KiB RAM for COM and 256 KiB for EXE.

The yank region occupies the beginning of the external segment, followed by two
fixed 2,000-byte screen slots. Only configured rows/columns are transferred.
Maximum dimensions are 25x80; CP/M uses 24 rows, DOS 25. The final logical row
belongs to status/commands, not document rendering. Two 80-byte near buffers
replace near-heap screen images.

Core globals are defined in `main.c` and declared in `stevie.h`, using `vi_`
names. `vi_char_width[]` and the private escape cache live in `hexchars.c`.
Search history, yank metadata, console
state and literal-undo metadata are private to their modules.

## Editing and ownership invariants

- `vi_file_mem <= vi_file_end <= vi_file_max`; `vi_file_end` is one past the
  logical bytes, not a string terminator. Binary data can contain any byte.
  Cursor and viewport pointers refer to this allocation; empty-file cursor is
  `vi_file_mem`. File replacement resets undo before reading another file.
- Large lengths use unsigned byte counts. `vi_byte_span()` subtracts converted
  near addresses rather than a signed 16-bit pointer difference. Counts use
  `unsigned long`: `VI_COUNT_MAX + 1` is an overflow sentinel rejected before
  narrowing or executing a command.
- Aztec's native `strlen()` does not cover the whole unsigned 16-bit range.
  Large insertion lengths are counted explicitly. Small command/filename
  strings may use the runtime string functions.
- Single-character insertion reserves one spare byte. Bulk paste can fill the
  editing allocation exactly. Preflight capacity and undo/replay bounds before
  changing text; do not turn rejected operations into partial edits.
- `strsave()` diagnoses allocation failure and returns NULL. Callers must
  retain their previous state on failure. Optional message caching must not
  recurse into allocation-error reporting.
- The current filename is NULL or owned heap storage. `vi_set_filename()`
  copies before freeing, including interior aliases; an unchanged pointer needs
  no allocation. Failed replacement preserves filename, buffer and undo.
- A new search copies the pattern before releasing the old one; failed
  allocation preserves both pattern and direction. Repeat search allocates
  nothing.
- A single near pointer stores the buffer-local mark. `m` sets it at the
  current character; `'` returns to that exact character without toggling or
  reading a name. Insertions before or at the mark move it with its character.
  Deleting the character clears the mark permanently, including across undo;
  in-place replacement retains it. Buffer replacement clears it, filename-only
  changes retain it, and failed imports/pastes leave it unchanged. An undefined
  mark reports an error without moving the cursor. Mark commands do not change
  text, undo or repeat, and are not operator motions.
  An off-screen jump anchors the viewport at the marked character, avoiding
  repeated row-by-row rescanning of intervening text.

### Undo and replay

Undo is single-level, usually replaying inverse commands through the real
interpreter. The four fixed 1,024-byte buffers hold undo, repeat, insertion and
replacement bytes. `stuffin()` checks pending-plus-new replay length before
changing the queue. `addtobuff()` takes six integer character slots, padded or
terminated with zero.

`D`/`d$`, `dw`, `C`/`c$` and `cw` reject deletions exceeding 1,021 bytes.
Insert sessions reserve replay terminators and a possible EOF newline, normally
accepting at most 1,020 bytes (less for some command prefixes).
Replay must not invent an additional EOF newline.

Indent/outdent and join use literal single-byte undo rather than inverse
commands. The existing undo buffer becomes a bitmap selecting changed lines;
at most 8,192 visited lines are representable. Preflight rejects larger changes
or insufficient capacity before mutation. No-op outdents and EOF joins retain
the previous undo record. Undo can restore an originally full buffer without
the spare-byte restriction used by interactive insertion. These literal edits
swap the modified-state snapshot on undo; no extra file snapshot is allocated.
`resetundo()` invalidates replay/literal records and stale Replace metadata.

## Data movement and file I/O

`inschar()`/`appchar()`/`delchar()` shift the tail once per byte.
`insstr()` moves the tail once per string; `delline()` once per deleted range.
`putline()` moves the tail once, loads external yank bytes, and rolls the tail
back if loading fails. Paste separates terminated/unterminated lines as needed.

`readfile()` stages up to 128 filtered bytes in its existing status buffer,
then moves the existing tail once and copies the chunk into the gap.
Middle `:r` costs O(import bytes + ceil(import bytes / 128) x existing tail
bytes). Loading an empty buffer has no existing tail to move. No extra heap
or scratch buffer is allocated.
Read/close/capacity errors remove all bytes inserted by that read and restore
the original tail and logical end. Text reads discard CR and stop at Ctrl-Z;
binary reads use exact length metadata where supported.

`:e!` deliberately clears the old text after filename allocation succeeds.
A subsequent read failure does not restore that old file. This differs from
`:r`'s all-or-nothing insertion contract.

`vi_save_file()` returns an error string or NULL. Existing files are replaced
through an exclusively created temporary file and a backup on every OS.
DOS flushes and uses the runtime's `ftruncate()`, counting physical CRLF
expansion. CP/M pads records, carries file attributes, and applies identity-gated
LRBC metadata to the replacement before renaming the original. Failed installs
restore the original name, or retain both recovery files if restoration fails.
Errors retain the modified flag and report retained recovery filenames.
See the [save policy](../README.md#saving-files) for exact identities.

## Rendering and console rules

`filetonext()` reads the 256-byte `vi_char_width[]` array. Expanded bytes use
`vi_char_text()` to index a private 161-by-6 cache: C0 plus DEL/high bytes,
including two unused LF/CR slots to keep indexing cheap. Octal/hex/decimal
mode selection fills the cache before rendering; redraws do not format numbers.
Returned strings remain valid until a mode change. No string literal is mutated.
This changes display text, not the underlying file.
Tabs and other expanded bytes can cross display rows. Delayed wrapping avoids
consuming an extra row for a newline immediately after a full row.
A tab advances to the next multiple of `VI_TAB` (8) columns of its line:
`VI_WIDTH(c, column)` is the one width rule, used by the frame builder, the
cursor calculation, `coladvance()` and `vi_line_column()`. A scan that starts
inside a line asks `vi_line_column()` for its column only when it meets a tab.
Runs of plain one-cell characters are found by `vi_plain_run()` and copied or
counted as a whole by the frame builder and the cursor calculation.
Printable characters typed into a line that stays on one row skip the frame:
`updateinserted()` rewrites the row tail in the displayed image and on the
console, and declines (full redraw) in every other case.
The cursor is visible only where the next key is awaited. Anything that draws
more than the one cell at the cursor hides it first; `message()` returns it to
the text position before showing it; `screenclear()` leaves it hidden for the
`updatescreen()` that follows. The BIOS cursor is an underline at the bottom of
the cell: scan lines 6-7, or 11-12 in monochrome mode 7. `test/hostvi.c` counts
cells drawn with the cursor visible and cursors shown on the wrong screen area.
`cursupdate()` scrolls only far enough to reveal the final cursor position:
it advances the top by the whole excess in one pass, then measures again.
No column cache needs invalidation.

Search still visits candidate starts in the original wrapped forward/backward
order. It checks the first pattern byte and the first different pattern byte
before calling `memcmp()` for the complete match. Uniform patterns reuse byte
zero as the probe. Candidate-end bounds also bound the probe access; the full
comparison preserves overlapping matches and binary-file search behavior.

`nexttoscreen()` loads external rows and groups adjacent changed printable
cells into runs. Runs are positive-length, stay within one row and exclude
C0 controls. Control bytes and leading colored `~` use the legacy single-byte
path. Desired/real screen rows are updated consistently; the status row is
never part of the document diff.

Before the cell diff, `scrollrows()` checks whether the changed rows are the
displayed rows moved up or down by k (also trying the region one row below
the first change, for an edited line followed by moved text). If so it calls
`windscroll()`, moves the rows in the real image and leaves only the vacated
rows to the diff. `windscroll()` may decline (returns 0, screen untouched)
when repainting is cheaper on that console; the diff then repaints.
Backends: INT 10h AH=06h/07h (BIOS), DECSTBM plus index/reverse index (VT100),
delete-line/insert-line pairs (VT52; one line at most on DOS Plus).
`windclreol()` clears the command line instead of writing a row of blanks.

BIOS runs use INT 10h/AH=0Ah, coalescing repeated characters with CX and preserving
cell attributes. Set the page-zero BIOS cursor word at `0040:0050` before
every BIOS write; background console activity can otherwise redirect output.
The hardware cursor is updated once per run. No direct video-memory writes are
used; the BIOS retains CGA synchronization. UI/single-byte output and idle
cursor recovery retain explicit cursor positioning.

VT runs and cursor sequences use descriptor-level writes, bypassing
per-character stdio overhead but not the CP/M console driver. Flush pending
stdio bytes first to preserve ordering. Do not substitute dollar-terminated
BDOS string output: dollar signs/high-bit bytes must survive unchanged.
Flush/short-write/write errors diagnose failure and restore keyboard state.
Only native tests wait for asynchronous XIOS hardware-cursor updates;
production adds no delay.

BIOS assembly is separately assembled and linked. `keybios.asm` and
`vidbios.asm` establish their own stack frames, preserve the C calling
convention and accept explicit arguments. C code includes declaration headers,
not assembly fragments; no dummy locals or access to C-private globals are used.

## Modules and platform boundaries

| Module | Responsibility |
|---|---|
| `main.c` | Startup/globals, file allocation/read, screen construction/diff, replay queue |
| `edit.c` | Generic editing state machine, insertion/replacement, cursor/viewport movement |
| `normal.c` | Normal commands, indentation/join literal undo, undo reset |
| `cmdline.c` | `:`/search line parsing, bounded command input, optional message cache |
| `linefunc.c` | Line/column helpers, checked string ownership, search history/scan |
| `misccmds.c` | Editing primitives, line yank/paste, file information |
| `hexchars.c` / `help.c` | Character representations and built-in help |
| `save.c` / `save.h` | OS-specific save, truncation/replacement, exact-length query |
| `window.c` | VT/BIOS display policy and display lifecycle |
| `vidbios.asm` / `vidbios.h` | PC BIOS display operations |
| `vidcpm.asm` / `vidcpm.h` | OS-gated DOS Plus display restoration |
| `keyboard.c` / `keyboard.h` | Public input API, backend selection, command decoding and lookahead |
| `keybios.asm` / `keybios.h` | PC BIOS keyboard operations |
| `keycpm.c` / `keycpm.h` | CP/M console setup, input buffering and BDOS key-code mapping |
| `oscpm.asm` / `oscpm.h` | Shared CP/M BDOS identity query; no keyboard/display operations |
| `yankmem.c` / `yankmem.h` | Checked external yank/screen APIs |
| `yankcopy.asm` / `yankcpm.asm` / `yankd*.asm` | Segment copies and platform reservation/release |
| `stevie.h` | Shared editor types, state and prototypes |

All editor input goes through `vi_key_read()`/`vi_key_peek()`. Read returns a
byte or a `VI_KEY_*` code above 255 for arrows, Home, End, PgUp, PgDn and
Insert: backends map scan codes or complete escape sequences to these codes,
so no editor mode parses sequence bytes. VT decoding consumes a sequence only
when its bytes are already waiting; a lone ESC stays Escape. The keyboard
module selects the appropriate backend internally. On Concurrent systems and
on BDOS 4.1 or later (DOS Plus) every CP/M build reads function 6 with
`DL=FDh`: the backend switches function-key expansion off at initialization,
which makes navigation keys arrive as single codes, and restores it on exit.
Every backend waits in one blocking call; none polls or halts the processor.
BIOS input blocks in INT 16h AH=00h: the DOS builds everywhere, and the CP/M
BIOS build on CP/M-86 1.x. BDOS key input blocks in function 6/FDh. The VT
builds elsewhere block in function 6/FDh on BDOS 3 and later, and in the BIOS
console input through BDOS function 50 on CP/M-86 1.x, whose function 6 cannot
wait. The display callback runs once before a BIOS wait. In the CP/M BIOS build
it also sends the cursor address (`ESC Y`) to the CP/M console: the CP/M-86 1.x
timer handler redraws the status line every second and then restores the
cursor position its own console last set, which is stale because this build
draws through INT 10h. `main.c` owns keyboard initialization
and registers cleanup with `atexit`, injecting display maintenance as a callback.
`window.c` calls only the display backends and OS query; DOS Plus restoration
is gated inside `vidcpm.asm` and never invoked on concurrent systems.

## Verification and remaining costs

Host sanitizer tests exercise production functions and the real command parser.
`test/test_host_editor.py` links the unmodified editor sources with a fake
console and keyboard and checks them against an independent display model;
the older harnesses still extract function bodies (M2). Standard string functions
come from `<string.h>`; no local `strchr()` override remains.

Native tests cover all six variants, full-capacity text/newline/binary files,
byte-exact save/reopen, external storage bounds and held-spare heap budgets.
The current verified budgets are 4 KiB in normal profiles and 2 KiB at CP/M's
minimum DATA allocation; these are guaranteed test allocations, not measured
maximum free heap. Real DOS 1 boots additionally exercise COM/EXE on 128/256 KiB.

Display tests compare frozen/current renderers, physical cells/attributes and
cursor behavior, including simulated BIOS cursor disturbances and VT byte
streams. Existing display timing results are in the
[README](../README.md#display-output); do not rerun all display profiles merely
to measure unrelated CPU work.

P4 removes redundant logical-column scanning and rejects obvious search misses
without a full comparison. It adds no persistent state or search table. Cursor
work remains linear in the scanned prefixes, and search still has
O(n x pattern length) worst-case behavior; neither is a cache or algorithm rewrite.
Disk buffering (P5) remains to be measured separately.
Character-table compaction (S1) is complete. String insertion, line deletion and paste
use bulk tail moves, as do counted `x`, `D`, `cc` and undo of an insertion
(`delchars()`); file imports use bounded chunks. None requires committing to
a gap-buffer rewrite. Measure separately before trading memory for speed.
