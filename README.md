# textDraw

A 40-column text screen for the Atari 2600, for ARM cartridges that run ELF
programs through vcsLib (PlusCart, UnoCart, Duo). It shows a scrolling text
in the PlusCart menu's font, 40 characters across and 13 rows down plus a
header row, drawn with the two player sprites.

![Desiderata, 40 columns](doc/screenshot.png)

## Building

Needs the GNU Arm Embedded toolchain (`arm-none-eabi-g++`, GCC 14 was used)
and Python 3 for the generators.

    cd source
    make textdraw.bin

The makefile uses `arm-none-eabi-g++` from the PATH; if it is installed
elsewhere, pass its directory: `make TOOLCHAIN=/path/to/bin/ textdraw.bin`.

`textdraw.bin` is the ELF the cartridge loads. `make` with no target also
starts it in Gopher2600 if the emulator is found (see the makefile).

Controls: up and down scroll a line, left and right a page, with auto-repeat.

## The files

| File | What it is |
|---|---|
| `source/textdraw.cpp`, `textdraw.h` | the entry point and the frame loop |
| `source/text.cpp`, `text.h` | the text screen: layout, packing and the kernel |
| `source/text40.inc`, `text40cols.h` | generated: the two scanline templates and the width they give |
| `source/font.h` | generated: the font, Glacier Belle from the PlusCart menu |
| `source/desiderata.h` | the text shown |
| `source/joystick.h` | macros that decode the joystick and console switches |
| `source/vcsLib/` | Zack Scolaro's vcsLib: the cartridge's interface to the 6507 |
| `source/tools/gen40.py` | generates the templates from a plan of strobes |
| `source/tools/search40.py` | searches for plans (how the templates were found) |
| `source/tools/make_font.py` | extracts the font from the PlusCart firmware's font.c |

## How it works

The 6507 has no program of its own: the ARM feeds it an instruction stream
through vcsLib, one bus cycle at a time, so every TIA write and strobe lands
at a chosen cycle. The kernel is such a stream, cycle-exact from the first
visible line to the last.

The PlusCart menu draws 32 columns with the players set to three close copies
and re-strobed mid-line, alternating two complementary scanline patterns down
each row. This kernel covers all 160 pixels, 20 sprite copies a line, with a
fixed template per frame: even frames draw one half of the character pairs,
odd frames the other, so each character is drawn whole on every second frame.
It depends on three things, explained at the top of `source/text.cpp`:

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

The last glyph sits flush against the right edge of the picture at pixel
159. An emulator's CRT effects (Gopher2600's blur and curvature, unless
pixel-perfect mode is on) or a television's overscan can hide that pixel;
the TIA output is complete.

## Credits

The font and the kernel's lineage are from the PlusCart firmware
(https://github.com/Al-Nafuur/United-Carts-of-Atari). vcsLib is by Zack
Scolaro. Desiderata is by Max Ehrmann, 1927.
