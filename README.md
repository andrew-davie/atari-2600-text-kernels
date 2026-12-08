# textDraw

Text screens for the Atari 2600, for ARM cartridges that run ELF programs
through vcsLib (PlusCart, UnoCart, Duo). They show a scrolling text in the
PlusCart menu's font, 13 rows down plus a header row, drawn with the two
player sprites (and, with 32 or 36 columns, the missiles). Three kernels, chosen at build time:

- **32 columns** (the default, with proportional text): the PlusCart menu
  kernel, 128 pixels across, with missile 0 drawing the three pixel columns
  the original cannot. Text can be **fixed-width or proportional**, switchable
  paragraph by paragraph. Every pixel is drawn, so proportional text needs no
  dodging and its spacing is even: the recommended choice for proportional text.
- **36 columns**: Omegamatrix's 36-character kernel (February
  2021), 144 pixels across, with the ball lighting a pixel per row the
  sprites cannot. Text can be **fixed-width or proportional**, but
  proportional on 36 columns is **deprecated**: it works, with uneven gaps
  from dodging (below). For proportional text use 32 columns.
- **40 columns**: generated scanline templates covering all 160 pixels.
  Text is **fixed-width only**.

32 columns, proportional:

![Franklin's letter, proportional, 32-column kernel](doc/screenshot-32-proportional.png)

32 columns, fixed-width:

![Franklin's letter, fixed-width, 32-column kernel](doc/screenshot-32-fixed.png)

36 columns, proportional (deprecated: note the uneven word gaps):

![Ten modern quotations, proportional, 36-column kernel](doc/screenshot-36-proportional.png)

36 columns, fixed-width:

![Ten modern quotations, fixed-width, 36-column kernel](doc/screenshot-36-fixed.png)

40 columns (always fixed-width):

![Franklin's letter, fixed-width, 40-column kernel](doc/screenshot-40-fixed.png)

(Each kernel draws half the pixels on alternate frames; these screenshots
combine two consecutive frames, as the eye does.)

## CDFJ+ version (32 columns)

[cdfj/](cdfj/README.md) has the 32-column kernel as a 64K CDFJ+ ROM, for
Harmony, Melody and the UnoCart/PlusCart family's CDFJ+ support. It is built
with DASM on Craig Daniels' CDFJ+ template. Here the 6507 runs PlusCart's
original A and B lines from ROM, each patched immediate replaced by a fast
fetch from a data stream that the ARM prepares. Text is fixed-width
(default) or proportional (`make LAYOUT=proportional`).

CDFJ+ has no bus stuffing, so the missile that fills the PlusCart menu's
three undrawn columns does not fit. Fixed-width text keeps those columns on
its gap columns and loses nothing. Proportional glyphs step off them, which
leaves uneven gaps, as on the 36-column ELF kernel.

CDFJ+, 32 columns, fixed-width (the default):

![Franklin's letter, fixed-width, CDFJ+ 32-column kernel](doc/screenshot-cdfj-32-fixed.png)

CDFJ+, 32 columns, proportional:

![Franklin's letter, proportional, CDFJ+ 32-column kernel](doc/screenshot-cdfj-32-proportional.png)

## Building

Needs the GNU Arm Embedded toolchain (`arm-none-eabi-g++`, GCC 14 was used)
and Python 3 for the generators.

    make textdraw.bin

(from the top directory, which forwards to `source/`, or in `source/` itself.)

The makefile uses `arm-none-eabi-g++` from the PATH; if it is installed
elsewhere, pass its directory: `make TOOLCHAIN=/path/to/bin/ textdraw.bin`.

`textdraw.bin` is the ELF the cartridge loads. `make` with no target also
starts it in Gopher2600 if the emulator is found (see the makefile).

Controls: up and down scroll a line, left and right a page, with auto-repeat.

### Switching between 32, 36 and 40 columns

Set `TEXT_COLUMNS` at the top of `textkernel/text.h` to `32`, `36` or `40` and rebuild,
or pass it to make: `make -B TEXT_COLUMNS=36`. Any other value is a compile error.

| | 32 columns | 36 columns | 40 columns |
|---|---|---|---|
| kernel | PlusCart menu kernel + missile 0 | Omegamatrix's 36-character kernel | generated templates (`text40.inc`) |
| pixels | 128 (screen 16-143) | 144 (screen 8-151) | 160 |
| fixed-width | yes | yes | yes |
| proportional | yes, if `TEXT_LAYOUT_PROPORTIONAL` is 1 | deprecated: works if `TEXT_LAYOUT_PROPORTIONAL` is 1, with uneven gaps from dodging (below) | no (always fixed-width) |

The 36-column kernel is Omegamatrix's
[36 Character Kernel (redux)](https://forums.atariage.com/topic/317204-36-character-kernel-redux/),
the February 2021 version, with its cycle schedule taken from DChristianson's ELF port in
[tiamat](https://github.com/DChristianson/tiamat) (MIT). It strobes RESP0 four times a line,
writes one GRP0 value while the previous copy is still being drawn (the "morph"), and draws
the one pixel that P0 cannot reach with a missile. Here every store is bus-stuffed
(`vcsWrite3`) and completes on the original's cycle, so the original's loads are no longer
needed. That frees cycles for the ball (below), and the original's PHP/PHA trick for turning
the missile off becomes a plain store of 0. The original spends two scanlines between text
rows; this version spends one, so 14 rows fit in 192 lines. The black 8-pixel border at each side (PF0) hides the HMOVE combs.

The 36-column kernel never draws six of its 144 layout pixels: 0, 16, 32, 48, 112 and 128,
measured in Gopher2600 by lighting every pixel the kernel can reach. Four others (24, 40, 120
and 136) are reached by two character pairs, and only one of them draws each, so they are not
brighter than the rest. Fixed-width text keeps all ten of these pixels on its blank gap columns.
Proportional text cannot, so a glyph whose ink would land on a dark pixel moves right until it
clears, and the layout then spreads that move over the gaps before it: over the word spaces
where there are any, otherwise between the letters.

The ball lights one of the dark pixels 16, 32 and 48 in each row: the first one the row's
text needs, which is then not dodged. The ball takes the playfield's colour, which is black
for the border, so the ball is shown only on KERNEL_1 lines. Those lines set COLUPF to the
text colour at their start, where their HMOVE comb blacks out the left border anyway, and set
it back to black at cycle 63, before the right border. Lit on one line type, the ball is
drawn as often as the sprites' pixels. The line before each row places the ball with a RESBL
strobe and a fine move:

- after a type A row, that line's own late HMOVE moves it, with a temporary HMBL that the
  next line restores;
- after a type B row, the next row's first early HMOVE moves it, and HMBL is restored at
  cycle 22 while that HMOVE is still moving things. Only moves of up to 4 left are used,
  which finish before then.

The missiles can't light the other dark pixels. They have three copies each (NUSIZ is shared
with the players), and would need an enable write between copies in the busiest part of the
line. So lines still have some uneven spacing, mostly between words.

### Fixed-width and proportional text

- **Fixed-width**: 4-pixel cells as the PlusCart menu uses (a gap column then
  3 glyph columns), 32, 36 or 40 to a line, from the font's own `fixed` glyphs.
- **Proportional**: each glyph has its own width (1 to 8 pixels) plus a
  1-pixel spacer unless the font flags it `nospace`. 32- and 36-column kernels only.

Which one is used:

- `TEXT_LAYOUT_PROPORTIONAL` in `textkernel/text.h` (or on the make line) (32 and 36 columns): `1` allows
  proportional text, `0` forces fixed-width throughout, whatever the text
  asks for. The 40-column kernel ignores it and is always fixed-width.
- The `mode` argument to `textSet` (in `textdraw.cpp`), `TEXT_PROPORTIONAL`
  or `TEXT_FIXED`, is the text's default layout.
- The markers `TEXT_MARK_PROPORTIONAL` and `TEXT_MARK_FIXED`, placed in the
  body, switch the layout for the paragraphs that follow them, e.g.

      TEXT_MARK_FIXED "A table\n" TEXT_MARK_PROPORTIONAL "Back to prose\n"

The header row follows the `mode` given to `textSet` (markers in the body do
not change it).

### Colours: styles per line

Every row has a background and a text colour, picked from a table of
**styles**. Each style gives both colours for NTSC and for PAL (PAL60 uses
the PAL ones), so text never names raw colour values:

    struct TextStyle { uint8_t ntscBack, ntscText, palBack, palText; };

The built-in table has 0 body (blue), 1 header (darker blue), 2 white on red,
3 black on yellow and 4 white on green. A program can supply its own with
`textSetStyles(table, count)` before `textSet`. The header row uses style 1,
or `textSetHeaderStyle(n)`. The body starts in style 0.

A marker in the body changes the style from the next line on, the same way
the layout markers work. Put it at the start of a paragraph:

    TEXT_STYLE(2) "Careful: this paragraph is white on red.\n"
    TEXT_STYLE(0) "Back to normal.\n"

The number is one digit. Wrapping records each line's style, so a styled
paragraph keeps its colours however it wraps and wherever it scrolls. The
blank line after a paragraph takes that paragraph's style.

Colours change between rows, never within one: a row's glyph lines have no
spare cycles, so the colours are written in the blank line above each row.
A row's colours therefore cover its 12 glyph lines and the line above it.
All three ELF kernels and the CDFJ+ version support styles (the CDFJ+
built-in table has a brown body and grey header). The quotations demo sets a
few quotations in styles 2, 3 and 4.

### Undrawn pixels, and which modes lose ink to them

Two of the kernels have pixel columns they cannot light (details in the kernel
sections below):

| | undrawn columns | fixed-width | proportional |
|---|---|---|---|
| 32 columns | none (missile 0 covers the PlusCart menu's three) | nothing lost | nothing lost |
| 36 columns | layout pixels 0, 16, 32, 48, 112 and 128 | nothing lost: they fall on the blank gap columns | glyphs are moved off them (dodging, below) |
| 40 columns | 7 of the 160 | nothing lost: they fall on the blank gap columns | not available |

A fixed-width cell is 4 pixels, a blank gap column then 3 glyph columns, and every
undrawn pixel of the 36- and 40-column kernels sits where a cell's gap column is.
So fixed-width text never needs to avoid them.

**Dodging** (36 columns, proportional only). Proportional glyphs can land anywhere,
so as a line is laid out, a glyph whose ink would fall on an undrawn pixel moves right
until it clears. The move is then spread over the gaps before it: over the word spaces
where there are any, otherwise a pixel here and there between letters
(`dodgeDark36` and `spread36` in `text.cpp`). The ball lights one of pixels 16, 32
and 48 in each row: the first of them the row's text needs, which is then not dodged.
What dodging costs is spacing, not ink: some word spaces
and letter gaps in proportional text are a pixel or two wider than others, and a
glyph that has to move at the very start of a line, with no gap before it to take up
the move, leaves a small gap after the glyph before it. The 32-column kernel has no
undrawn pixels, so it never dodges.

**36-column proportional is deprecated.** It is functional (no ink is lost in the
body text), but the gaps dodging leaves are visible: words a pixel or two further
apart here and there, and small breaks inside words at the start of a line. The
marquee header is drawn fixed-width (below). Use 32 columns for proportional
text, or 36 columns fixed-width. It stays in the build for now; new work should not
rely on it.

### The marquee

A header wider than the line can scroll: call `textKernel(true)` (the demo does).
It scrolls left and wraps round, with a 16-pixel gap between its end and its start.
A header that fits stays still, even with the marquee on, and is laid out as any
line (a tab right-aligns what follows it). In the marquee a tab is just a space.
A header can be up to 160 characters; one longer than a line's 80 that is shown
without the marquee is cut short.

| header | step | ink lost |
|---|---|---|
| fixed-width | 4 pixels every 8 frames | none |
| proportional, 32 columns | 1 pixel every 2 frames | none |

- **Fixed-width** moves a whole cell at a time, and the loop's length is a whole
  number of cells, so the gap columns stay on the undrawn pixels at every position.
- **Proportional** moves a pixel at a time, which is smooth on 32 columns, where every
  pixel is drawn.
- **Proportional on 36 columns** cannot be scrolled without losing ink on the six
  undrawn columns, and dodging at each step (wide glyphs jumping 3 to 5 pixels)
  made word spaces open and close. So there a header that scrolls is drawn
  fixed-width, and steps as fixed-width does. A header that fits, or one too wide
  with the marquee off (cut short), stays proportional.

A marquee step repacks only the header row, which keeps each overblank's work small.
Each position is shown for a whole frame pair, since each kernel draws half the pixels
on alternate frames.

## The files

| File | What it is |
|---|---|
| `source/textdraw.cpp`, `textdraw.h` | the demo: entry point and frame loop |
| `textkernel/text.cpp`, `text.h` | the text screen: layout, packing and the kernel |
| `textkernel/textkernel.h` | what the kernel needs from the cartridge: vcsLib, the console, the input it reads |
| `textkernel/textkernel.mk` | the makefile fragment a program includes to build the kernel in |
| `textkernel/text40.inc`, `text40cols.h` | generated: the two scanline templates and the width they give |
| `textkernel/font.txt` | the font as editable pixel art: each glyph's width is its art's width, followed by a 1-pixel spacer unless flagged `nospace`; every character also has a `fixed` block, its 3-pixel fixed-width version (`tools/make_font.py import-fixed` takes them from PlusCart's `font.c`) |
| `textkernel/font.h` | generated from font.txt by `tools/make_font.py` |
| `source/franklin.h`, `threemen.h`, `peronella.h`, `abbess.h`, `twain1601.h`, `guess.h`, `spellpy.h`, `kiplingif.h`, `arena.h`, `quotes.h` | the sample texts; `SAMPLE_TEXT` in `textdraw.cpp` picks one |
| `textkernel/joystick.h` | macros that decode the joystick and console switches |
| `source/vcsLib/` | Zack Scolaro's vcsLib: the cartridge's interface to the 6507 |
| `textkernel/tools/gen40.py` | generates the templates from a plan of strobes |
| `textkernel/tools/search40.py` | searches for plans (how the templates were found) |
| `textkernel/tools/fill40.py`, `searchfill40.py` | experiments: searches for missile/ball placements to light the 40-column kernel's undrawn pixels |
| `textkernel/tools/make_font.py` | builds font.h from font.txt; `import` starts font.txt afresh from the PlusCart firmware's font.c |

## Using it in another program

`textkernel/` is self-contained: copy it in, or add this repository as a git
submodule, and include its makefile fragment:

    include path/to/textkernel/textkernel.mk

    TEXT_COLUMNS = 32                      # optional: 32, 36 or 40
    SOURCES += $(TEXTKERNEL_SOURCES)
    HEADERS += $(TEXTKERNEL_HEADERS)
    CFLAGS  += $(TEXTKERNEL_CFLAGS) -Ipath/to/vcsLib/inc

(`source/makefile` builds the demo this way.) Compile with the same flags as
the demo: `-mcpu=cortex-m3 -mthumb -mfloat-abi=soft -mlong-calls -O3`. In the
program:

    #include "text.h"

    activeSystem = ...;          // SYSTEM_NTSC or SYSTEM_PAL, from the firmware's args
    textSet(header, body, TEXT_PROPORTIONAL);
    while (true) {
        textKernel();            // draws the frame, then restarts the overblank
        textUpdate();            // scrolling and repacking, during the overblank
    }

The frame after `textSet` is blank: laying out a whole text and packing a screen in
the same overblank can run past Gopher2600's limit on one ARM run (about 1.4 million
cycles at 70 MHz), which drops it into the debugger. So `textKernel` shows a blank
frame and `textUpdate` packs the screen in the next overblank.

The kernel defines `swcha`, `inpt4`, `swchb` (and their `_prev`s) and
`activeSystem` (see `textkernel.h`). A program reads them, and must not
define its own - unless it sets `TEXTKERNEL_HOST = its-header.h` in its
makefile: the kernel then uses the program's variables, `activeSystem` (any
type with a `SYSTEM_NTSC`), `SCREEN_Y` and `NO_INIT`, declared in that header,
and defines none of them. That header may also define
`TEXTKERNEL_FRAME_HOOK` as a function to call at the end of each frame, before
the overblank restarts (for instance to hand a byte to an AtariVox).

## How it works

The 6507 has no program of its own: the ARM feeds it an instruction stream
through vcsLib, one bus cycle at a time, so every TIA write and strobe lands
at a chosen cycle. The kernels are such streams, cycle-exact from the first
visible line to the last. Text is laid out in pixels into a bitmap per glyph
line, and each sprite copy is given the 8 pixels from its own position.

### 32 columns: the PlusCart menu's missing columns, and the fix

The PlusCart menu draws 32 columns with the players set to three close copies
and re-strobed mid-line, alternating two complementary scanline patterns down
each row and swapping them every frame, so each pixel is drawn on alternate
frames.

**The flaw in the original.** In one of the two patterns the last three
player 0 copies land a pixel to the right of where they should. Their bytes
are shifted to compensate, but that leaves the first pixel of each of those
three character pairs with no copy over it: screen pixels **104, 120 and
136** can never be drawn. In the PlusCart menu those columns are always
blank, so any glyph pixel falling on them goes missing.

**The fix here.** The three pixels are exactly 16 apart, which is the spacing
of missile 0's three copies with the same three-close-copies NUSIZ. So
missile 0 is parked at screen 104, and on the scanlines that need it, its
enable (ENAM0) is set or cleared just before each of its copies is drawn,
from three extra bytes packed after each line's sprite bytes. To find the
cycles for those writes, the scanline patterns use bus-stuffed stores
(`vcsWrite3`, 3 cycles with no load) at the original's cycles, which frees
time for the missile's writes. The missile's motion register follows player
1's so the late HMOVE leaves it in place. The result covers all 128 pixels,
so the 32-column kernel can draw proportional text, which puts glyph pixels
anywhere on the line. See the 32-column packer and `lineA` in `textkernel/text.cpp`.

### 40 columns, and why it is fixed-width only

This kernel covers the full 160 pixels with 20 sprite copies a line, with a
fixed template per frame: even frames draw one half of the character pairs,
odd frames the other, so each character is drawn whole on every second
frame.

**The 7 undrawn pixels.** Between them the two templates still never draw 7
of the 160 pixels, at points where neighbouring copies do not quite meet.
The search could not find templates without such gaps in the cycles a line
has.

**Why proportional text is not available.** Fixed-width text uses 4-pixel
cells whose first column is always blank, and the templates are placed so
every undrawn pixel falls on one of those blank gap columns, so nothing is
lost. Proportional text puts glyph pixels at any x, so some would land on the
undrawn pixels and disappear, breaking letters. 40 columns is therefore
hardwired to fixed-width: `TEXT_LAYOUT_PROPORTIONAL`, the `mode` passed to
`textSet` and the markers are all ignored. An experiment to light the gaps
with the ball (`BALL_FILL40` in `text.cpp`, and the missile/ball searches in
`tools/fill40.py` and `searchfill40.py`) can cover all but pixel 152, so it
is not built. Dodging the undrawn pixels, as on 36 columns, was also tried:
it works, with somewhat uneven spacing, but is not enabled.

The 40-column kernel depends on three things:

- **bus stuffing**, which lets a byte be written in 3 cycles with no load,
  so a line has room for 10 copies and the strobes between them;
- the TIA's **copy rules** as measured in Gopher2600: where a strobe parks a
  player, which copies a parked player draws, how copies wrap into the next
  line (the only way to reach the left edge), and what kills a copy;
- **windowed packing**: each copy shows the 8 pixels of the row bitmap from
  its own position, so copies may sit anywhere and overlap.

The templates were found by `tools/search40.py` and are emitted by
`tools/gen40.py`, which also holds the rules and the alternatives that were
tried and rejected.

Each template draws about half the columns, so on its own a frame lights
half of every row and leaves the other half dark. With every row on the same
template, whole vertical bands of columns flash at 30 Hz. So the rows
alternate templates instead, and a frame lights a checkerboard of column
groups, which flickers far less noticeably. Two frames still light every
pixel exactly once, and the combined picture is pixel-for-pixel the same as
before.

The template follows the line of text, not the screen row: body row r uses
template `parity ^ (r & 1) ^ (scroll & 1)`, and the header (which does not
scroll) uses `parity`. Without the scroll's bit, scrolling a line would move
each line of text onto a row with the same template it had on the frame
before, showing the same half of every letter twice and the other half not
at all. With it, every line of text alternates halves on consecutive frames,
so letters stay whole as they scroll.

Between rows, a **switch line** takes the place of the hand-over line. It is
blank, and re-parks the players where the next row's template expects them,
with strobes at fixed cycles (a strobe completing at cycle c parks a player
at 3c - 63). Template 1's P0 at 73 is not a strobe position: it is strobed to
75 and moved 2 pixels left by an HMOVE late in the line (HMP0 `$D0`, cycle 69,
measured in Gopher2600). `ALTERNATE40` in `text.cpp` turns this off. The ball
fill experiment uses the same lines for its ball, so the two cannot be built
together.

## Status

Verified in Gopher2600, NTSC and PAL, for every kernel and layout (32 and 36
columns proportional and fixed-width, 40 columns). Not yet run on hardware:
the kernel needs the cartridge's bus stuffing (`vcsWrite3`), and the copy
rules and the two timing hazards noted in `text.cpp` are as the emulator
behaves.

One binary serves every console: the firmware reports it (`MP_SYSTEM_TYPE`)
and `activeSystem` follows. NTSC runs a 262-line frame with NTSC colours.
PAL runs a 312-line frame (the kernel adds 25 blank lines above the picture
and 25 below) with PAL colours. PAL60 runs the 262-line frame with PAL
colours.

One quirk of the emulator is worked around in `text.cpp`: its ELF loader
silently drops a relocation whose address falls outside the memory it has
mapped, which the compiler's one-past-the-end loop pointers can do. The
sprite-byte buffers carry a row of slack for that reason.

In 40-column mode the last glyph sits flush against the right edge of the
picture at pixel 159. An emulator's CRT effects (Gopher2600's blur and curvature, unless
pixel-perfect mode is on) or a television's overscan can hide that pixel;
the TIA output is complete.

The CDFJ+ version is verified in Gopher2600, NTSC, PAL and PAL60. It needs a
ROM per TV type (`make variants` in `cdfj/` builds all six).

## Credits

The font and the kernel's lineage are from the PlusCart firmware
(https://github.com/Al-Nafuur/United-Carts-of-Atari). vcsLib is by Zack
Scolaro. The CDFJ+ version is built on Craig Daniels' CDFJ+ template
(https://github.com/Aganarr/CDFJplus-template), with the CDFJ+ driver by
Chris Walton, Fred Quimby, Darrell Spice Jr and John Champeau. The sample texts are Benjamin Franklin's letter on the choice of a mistress (as printed in W. J. Robinson, Sexual Truths, 1919, via Wikisource), an extract from Three Men in a Boat by Jerome K. Jerome, 1889 (Project Gutenberg #308), and two tales from Boccaccio's Decameron in John Payne's translation (Project Gutenberg #23700), Mark Twain's 1601 (1880, Project Gutenberg #3200), and the GUESS listing from David H. Ahl's BASIC Computer Games (1978), via github.com/coding-horror/basic-computer-games, and Peter Norvig's spelling corrector spell.py (MIT licence), via github.com/norvig/pytudes, Kipling's If-- (Rewards and Fairies, 1910, via Wikisource), the man in the arena from Theodore Roosevelt's Citizenship in a Republic (1910, via Wikisource), and ten 20th-century quotations as given by Wikiquote.
