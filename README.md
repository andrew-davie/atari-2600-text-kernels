# textDraw

Text screens for the Atari 2600, for ARM cartridges that run ELF programs
through vcsLib (PlusCart, UnoCart, Duo). They show a scrolling text in the
PlusCart menu's font, 13 rows down plus a header row, drawn with the two
player sprites. Two kernels, chosen at build time:

- **32 columns** (the default): the PlusCart menu kernel, 128 pixels across,
  with missile 0 drawing the three pixel columns the original cannot.
  Text can be **fixed-width or proportional**, switchable paragraph by
  paragraph.
- **40 columns**: generated scanline templates covering all 160 pixels.
  Text is **fixed-width only**.

![Desiderata, proportional, 32-column kernel](doc/screenshot.png)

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

### Switching between 32 and 40 columns

Set `TEXT_COLUMNS` at the top of `source/text.h` to `32` or `40` and rebuild.
Any other value is a compile error.

| | 32 columns | 40 columns |
|---|---|---|
| kernel | PlusCart menu kernel + missile 0 | generated templates (`text40.inc`) |
| pixels | 128 (screen 16-143) | 160 |
| fixed-width | yes | yes |
| proportional | yes, if `TEXT_LAYOUT_PROPORTIONAL` is 1 | no (always fixed-width) |

### Fixed-width and proportional text

- **Fixed-width**: 4-pixel cells as the PlusCart menu uses (a gap column then
  3 glyph columns), 32 or 40 to a line, from the font's own `fixed` glyphs.
- **Proportional**: each glyph has its own width (1 to 8 pixels) plus a
  1-pixel spacer unless the font flags it `nospace`. 32-column kernel only.

Which one is used:

- `TEXT_LAYOUT_PROPORTIONAL` in `source/text.h` (32 columns only): `1` allows
  proportional text, `0` forces fixed-width throughout, whatever the text
  asks for. The 40-column kernel ignores it and is always fixed-width.
- The `mode` argument to `textSet` (in `textdraw.cpp`), `TEXT_PROPORTIONAL`
  or `TEXT_FIXED`, is the text's default layout.
- The markers `TEXT_MARK_PROPORTIONAL` and `TEXT_MARK_FIXED`, placed in the
  body, switch the layout for the paragraphs that follow them, e.g.

      TEXT_MARK_FIXED "A table\n" TEXT_MARK_PROPORTIONAL "Back to prose\n"

## The files

| File | What it is |
|---|---|
| `source/textdraw.cpp`, `textdraw.h` | the entry point and the frame loop |
| `source/text.cpp`, `text.h` | the text screen: layout, packing and the kernel |
| `source/text40.inc`, `text40cols.h` | generated: the two scanline templates and the width they give |
| `source/font.txt` | the font as editable pixel art: each glyph's width is its art's width, followed by a 1-pixel spacer unless flagged `nospace`; every character also has a `fixed` block, its 3-pixel fixed-width version (`tools/make_font.py import-fixed` takes them from PlusCart's `font.c`) |
| `source/font.h` | generated from font.txt by `tools/make_font.py` |
| `source/desiderata.h` | the text shown |
| `source/joystick.h` | macros that decode the joystick and console switches |
| `source/vcsLib/` | Zack Scolaro's vcsLib: the cartridge's interface to the 6507 |
| `source/tools/gen40.py` | generates the templates from a plan of strobes |
| `source/tools/search40.py` | searches for plans (how the templates were found) |
| `source/tools/fill40.py`, `searchfill40.py` | experiments: searches for missile/ball placements to light the 40-column kernel's undrawn pixels |
| `source/tools/make_font.py` | builds font.h from font.txt; `import` starts font.txt afresh from the PlusCart firmware's font.c |

## How it works

The 6507 has no program of its own: the ARM feeds it an instruction stream
through vcsLib, one bus cycle at a time, so every TIA write and strobe lands
at a chosen cycle. The kernels are such streams, cycle-exact from the first
visible line to the last. Text is laid out in pixels into a bitmap per glyph
line, and each sprite copy is given the 8 pixels from its own position.

**32 columns.** The PlusCart menu draws 32 columns with the players set to
three close copies and re-strobed mid-line, alternating two complementary
scanline patterns down each row and swapping them every frame. Three of its
late copies land a pixel right, so it can never draw screen pixels 104, 120
and 136. Those are exactly 16 apart, as missile 0's three copies are with the
same NUSIZ, so the missile is parked at 104 and switched on before each copy
on the lines that need it. The scanline patterns use bus-stuffed stores at
the original's cycles, which frees the cycles for the missile's writes; its
motion register follows player 1's so the late HMOVE leaves it in place.

**40 columns.** This kernel covers all 160 pixels, 20 sprite copies a line,
with a fixed template per frame: even frames draw one half of the character
pairs, odd frames the other, so each character is drawn whole on every second
frame. It never draws 9 of the 160 pixels, and keeps them on fixed-width
text's blank gap columns; that is why this kernel is fixed-width only. It depends on three things:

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

## Status

Verified in Gopher2600 (NTSC). Not yet run on hardware: the kernel needs the
cartridge's bus stuffing (`vcsWrite3`), and the copy rules and the two timing
hazards noted in `text.cpp` are as the emulator behaves. PAL has the colours
but is untested.

One quirk of the emulator is worked around in `text.cpp`: its ELF loader
silently drops a relocation whose address falls outside the memory it has
mapped, which the compiler's one-past-the-end loop pointers can do. The
sprite-byte buffers carry a row of slack for that reason.

In 40-column mode the last glyph sits flush against the right edge of the
picture at pixel 159. An emulator's CRT effects (Gopher2600's blur and curvature, unless
pixel-perfect mode is on) or a television's overscan can hide that pixel;
the TIA output is complete.

## Credits

The font and the kernel's lineage are from the PlusCart firmware
(https://github.com/Al-Nafuur/United-Carts-of-Atari). vcsLib is by Zack
Scolaro. Desiderata is by Max Ehrmann, 1927.
